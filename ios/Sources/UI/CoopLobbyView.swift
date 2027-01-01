import SwiftUI

struct CoopLobbyView: View {
    @EnvironmentObject var appState: LegendAppState
    @Environment(\.dismiss) private var dismiss

    @State private var selectedTab: Int = 0
    @State private var roomCode: String = CoopLobbyView.generateRoomCode()
    @State private var enableLevelSync: Bool = true
    @State private var enableWildSync: Bool = true
    @State private var difficultyTier: UInt8 = 1 // 0=ROM gốc, 1=Co-op Chuẩn 2P, 2=Legend Hard 2P
    @State private var manualHostIp: String = ""
    @State private var udpPort: UInt16 = 39452
    @State private var discoveredRooms: [LegendDiscoveredRoomObjC] = []
    @State private var localIps: [String] = []
    @State private var isScanning: Bool = false
    @State private var feedbackMessage: String = ""

    var body: some View {
        NavigationStack {
            VStack(spacing: 14) {
                Picker("Chế độ", selection: $selectedTab) {
                    Text("Tạo phòng (Host)").tag(0)
                    Text("Vào phòng (Join)").tag(1)
                }
                .pickerStyle(.segmented)
                .padding(.horizontal)

                if selectedTab == 0 {
                    hostSection
                } else {
                    joinSection
                }

                if !feedbackMessage.isEmpty {
                    Text(feedbackMessage)
                        .font(.caption)
                        .foregroundStyle(.mint)
                        .padding(.horizontal)
                }

                Spacer()
            }
            .padding(.top)
            .navigationTitle("Phòng Co-op iOS ↔ Android")
            .onAppear {
                localIps = appState.bridge.localIPv4Addresses()
            }
            .toolbar {
                ToolbarItem(placement: .navigationBarTrailing) {
                    Button("Đóng") { dismiss() }
                }
            }
        }
    }

    private var hostSection: some View {
        Form {
            Section("Cấu hình thế giới Host") {
                HStack {
                    Text("Mã phòng (6 ký tự)")
                    Spacer()
                    Text(roomCode)
                        .font(.headline.monospaced())
                        .foregroundStyle(.cyan)
                }
                HStack {
                    Text("IP Wi-Fi / Hotspot máy này")
                    Spacer()
                    Text(localIps.isEmpty ? "Chưa có Wi-Fi/Hotspot" : localIps.joined(separator: ", "))
                        .font(.caption.monospaced())
                        .foregroundStyle(.mint)
                }
                Picker("Độ khó Co-op 2 người", selection: $difficultyTier) {
                    Text("ROM Gốc").tag(UInt8(0))
                    Text("Cân bằng 2P").tag(UInt8(1))
                    Text("Legend Khó 2P").tag(UInt8(2))
                }
                .pickerStyle(.segmented)
                Toggle("Co-op Battle Level Sync (cân bằng LvCap)", isOn: $enableLevelSync)
                Toggle("Đồng bộ Pokémon hoang dã & Cỏ rung", isOn: $enableWildSync)
            }

            Section("Luật chơi Co-op 2 người (3+3 & Chống treo trận)") {
                Text("• Đội hình Gym/Boss/Trainer: mỗi người chỉ mang tối đa 3 Pokémon (3 + 3 = 6) đánh 2v2.\n• Nhân vật hiển thị đồng bộ theo đúng Nam (Nate) / Nữ (Rosa) & mã đồ họa MMdl gốc từ RAM.\n• Nếu 1 máy thoát/rớt mạng giữa trận, Partner AI lập tức tiếp quản 3 Pokémon của đồng đội cho đến hết trận (không kẹt màn hình, cho phép kết nối lại trong 30 giây).")
                    .font(.caption)
                    .foregroundStyle(.secondary)
            }

            Section {
                Button {
                    appState.bridge.setLocalTrainerName(appState.trainerName)
                    appState.syncLocalCharacterToBridge()
                    let ok = appState.bridge.startHost(
                        onPort: udpPort,
                        roomCode: roomCode,
                        enableLevelSync: enableLevelSync,
                        enableWildSync: enableWildSync,
                        difficultyTier: difficultyTier
                    )
                    feedbackMessage = ok
                        ? "Đang mở phòng \(roomCode) trên UDP :\(udpPort). Máy iOS/Android cùng Wi-Fi hoặc Hotspot sẽ tự thấy phòng ngay!"
                        : "Không thể mở cổng UDP \(udpPort)."
                    appState.refreshCoopHud()
                } label: {
                    Label("Mở phòng Host ngay", systemImage: "antenna.radiowaves.left.and.right")
                        .frame(maxWidth: .infinity)
                }
                .buttonStyle(.borderedProminent)
            }
        }
    }

    private var joinSection: some View {
        Form {
            Section {
                Button {
                    scanLan()
                } label: {
                    HStack {
                        Label(isScanning ? "Đang quét Wi-Fi / Hotspot..." : "Quét phòng iOS & Android quanh đây", systemImage: "magnifyingglass")
                        Spacer()
                        if isScanning { ProgressView() }
                    }
                }
                .disabled(isScanning)

                if discoveredRooms.isEmpty {
                    Text("Chưa thấy phòng nào. Hãy đảm bảo 2 máy chung Wi-Fi / Hotspot hoặc nhập IP thủ công bên dưới.")
                        .font(.caption)
                        .foregroundStyle(.secondary)
                } else {
                    ForEach(Array(discoveredRooms.enumerated()), id: \.offset) { _, room in
                        Button {
                            joinHost(ip: room.ip, port: room.port)
                        } label: {
                            HStack {
                                VStack(alignment: .leading, spacing: 4) {
                                    Text("\(room.trainerName) (\(room.hostTrainerGender == 1 ? "Rosa" : "Nate")) [\(room.platformName)] · \(room.roomCode)")
                                        .font(.headline)
                                    Text("Huy hiệu: \(room.badgeCount) · LvCap: \(room.hostLevelCap) · \(room.hostInBattle ? "Đang đánh (vào chờ)" : "Sẵn sàng") · \(room.rttMs)ms")
                                        .font(.caption)
                                        .foregroundStyle(.secondary)
                                }
                                Spacer()
                                Text("Vào")
                                    .font(.subheadline.bold())
                                    .foregroundStyle(.cyan)
                            }
                        }
                    }
                }
            } header: {
                Text("Phòng phát hiện qua LAN / Hotspot")
            }

            Section("Kết nối trực tiếp theo IP (iOS ↔ Android)") {
                TextField("Ví dụ: 192.168.43.1", text: $manualHostIp)
                    .keyboardType(.decimalPad)
                Button("Kết nối IP trực tiếp") {
                    joinHost(ip: manualHostIp.trimmingCharacters(in: .whitespacesAndNewlines), port: udpPort)
                }
                .disabled(manualHostIp.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty)
            }
        }
    }

    private func scanLan() {
        isScanning = true
        DispatchQueue.global(qos: .userInitiated).async {
            let found = appState.bridge.discoverLanRooms(onPort: udpPort, timeoutMs: 450)
            DispatchQueue.main.async {
                discoveredRooms = found
                isScanning = false
                feedbackMessage = found.isEmpty ? "Không tìm thấy phòng LAN." : "Tìm thấy \(found.count) phòng Co-op."
            }
        }
    }

    private func joinHost(ip: String, port: UInt16) {
        appState.bridge.setLocalTrainerName(appState.trainerName)
        appState.syncLocalCharacterToBridge()
        let ok = appState.bridge.joinRoom(atIp: ip, port: port, guestBadgeMask: 0, guestConfig0: 0)
        feedbackMessage = ok
            ? "Đã gửi yêu cầu tham gia tới \(ip):\(port). Nếu Host đang đánh dở trận, bạn sẽ vào chế độ chờ tự đồng bộ ngay khi trận kết thúc."
            : "Không thể kết nối tới \(ip):\(port)."
        appState.refreshCoopHud()
    }

    private static func generateRoomCode() -> String {
        let chars = Array("ABCDEFGHJKLMNPQRSTUVWXYZ23456789")
        return String((0..<6).map { _ in chars.randomElement()! })
    }
}
