import SwiftUI

struct CoopLobbyView: View {
    @EnvironmentObject var appState: LegendAppState
    @EnvironmentObject var layoutStore: EmulatorLayoutStore
    @Environment(\.dismiss) private var dismiss

    @State private var selectedTab: Int = 0
    @State private var roomCode: String = CoopLobbyView.generateRoomCode()
    @State private var enableLevelSync: Bool = true
    @State private var enableWildSync: Bool = true
    @State private var difficultyTier: UInt8 = 1 // 0=ROM gốc, 1=Cân bằng 2P, 2=Legend Khó 2P
    @State private var manualHostIp: String = ""
    @State private var udpPort: UInt16 = 39452
    @State private var discoveredRooms: [LegendDiscoveredRoomObjC] = []
    @State private var localIps: [String] = []
    @State private var isScanning: Bool = false
    @State private var feedbackMessage: String = ""

    var body: some View {
        NavigationStack {
            ZStack {
                LegendBackdropView(skin: layoutStore.skin)

                ScrollView {
                    VStack(spacing: 16) {
                        Picker("Chế độ", selection: $selectedTab) {
                            Text("Tạo phòng (Host)").tag(0)
                            Text("Vào phòng (Join)").tag(1)
                        }
                        .pickerStyle(.segmented)

                        if selectedTab == 0 {
                            hostSection
                        } else {
                            joinSection
                        }

                        if !feedbackMessage.isEmpty {
                            HStack(spacing: 8) {
                                Image(systemName: "checkmark.seal.fill")
                                    .foregroundStyle(.mint)
                                Text(feedbackMessage)
                                    .font(.caption.bold())
                                    .foregroundStyle(.white)
                                Spacer()
                            }
                            .padding(12)
                            .background(Color.mint.opacity(0.16), in: RoundedRectangle(cornerRadius: 14, style: .continuous))
                            .overlay(RoundedRectangle(cornerRadius: 14, style: .continuous).strokeBorder(Color.mint.opacity(0.4), lineWidth: 1))
                        }
                    }
                    .padding()
                }
            }
            .navigationTitle("Phòng Co-op iOS ↔ Android")
            .navigationBarTitleDisplayMode(.inline)
            .onAppear {
                localIps = appState.bridge.localIPv4Addresses()
            }
            .toolbar {
                ToolbarItem(placement: .navigationBarTrailing) {
                    Button("Đóng") { dismiss() }
                        .foregroundStyle(layoutStore.skin.accent)
                }
            }
        }
    }

    private var hostSection: some View {
        VStack(spacing: 14) {
            LegendGlassCard(skin: layoutStore.skin) {
                VStack(alignment: .leading, spacing: 12) {
                    HStack {
                        Text("Mã phòng 6 ký tự")
                            .font(.subheadline.bold())
                        Spacer()
                        Text(roomCode)
                            .font(.title3.monospaced().bold())
                            .foregroundStyle(layoutStore.skin.accent)
                    }

                    HStack {
                        Text("IP Wi-Fi / Hotspot")
                            .font(.caption.bold())
                            .foregroundStyle(.white.opacity(0.75))
                        Spacer()
                        Text(localIps.isEmpty ? "Chưa bật Wi-Fi/Hotspot" : localIps.joined(separator: ", "))
                            .font(.caption.monospaced().bold())
                            .foregroundStyle(.mint)
                    }

                    Divider().overlay(Color.white.opacity(0.12))

                    VStack(alignment: .leading, spacing: 6) {
                        Text("Độ khó Co-op 2 người (Luật Gym 3+3)")
                            .font(.caption.bold())
                            .foregroundStyle(.white.opacity(0.85))
                        Picker("Độ khó", selection: $difficultyTier) {
                            Text("ROM Gốc").tag(UInt8(0))
                            Text("Cân bằng 2P").tag(UInt8(1))
                            Text("Legend Khó 2P").tag(UInt8(2))
                        }
                        .pickerStyle(.segmented)
                    }

                    Toggle("Co-op Battle Level Sync (cân bằng LvCap)", isOn: $enableLevelSync)
                        .font(.subheadline)
                        .tint(layoutStore.skin.accent)

                    Toggle("Đồng bộ Pokémon hoang dã & Cỏ rung", isOn: $enableWildSync)
                        .font(.subheadline)
                        .tint(layoutStore.skin.accent)
                }
            }

            LegendGlassCard(skin: layoutStore.skin, cornerRadius: 18, padding: 14) {
                VStack(alignment: .leading, spacing: 6) {
                    Label("Luật chơi Co-op 2 người tích hợp", systemImage: "shield.lefthalf.filled")
                        .font(.caption.bold())
                        .foregroundStyle(layoutStore.skin.accent)
                    Text("• Đánh Gym 6 con / Boss: mỗi người chọn tối đa 3 Pokémon (3 + 3 = 6) đấu 2v2.\n• Nhân vật hiển thị đồng bộ theo đúng Nam (Nate) / Nữ (Rosa) & đồ họa gốc từ RAM.\n• Nếu đồng đội rớt mạng giữa trận, Partner AI lập tức tiếp quản 3 Pokémon của họ để trận đánh không bị treo (cho phép nối lại trong 30 giây).")
                        .font(.caption2)
                        .foregroundStyle(.white.opacity(0.72))
                }
            }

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
                    ? "Đã mở phòng \(roomCode) (UDP :\(udpPort)). Máy iOS/Android cùng Wi-Fi hoặc Hotspot bấm Quét phòng là thấy ngay!"
                    : "Không thể mở cổng UDP \(udpPort)."
                appState.refreshCoopHud()
            } label: {
                Label("Mở phòng Host ngay", systemImage: "antenna.radiowaves.left.and.right")
                    .font(.headline.bold())
                    .foregroundStyle(.black)
                    .frame(maxWidth: .infinity)
                    .padding(.vertical, 14)
                    .background(layoutStore.skin.accent, in: RoundedRectangle(cornerRadius: 16, style: .continuous))
            }
        }
    }

    private var joinSection: some View {
        VStack(spacing: 14) {
            LegendGlassCard(skin: layoutStore.skin) {
                VStack(alignment: .leading, spacing: 12) {
                    Button {
                        scanLan()
                    } label: {
                        HStack {
                            Label(isScanning ? "Đang quét Wi-Fi / Hotspot..." : "Quét phòng iOS & Android quanh đây", systemImage: "magnifyingglass")
                                .font(.subheadline.bold())
                            Spacer()
                            if isScanning { ProgressView().tint(.white) }
                        }
                        .padding(.vertical, 11)
                        .padding(.horizontal, 12)
                        .background(layoutStore.skin.accent.opacity(0.22), in: RoundedRectangle(cornerRadius: 12, style: .continuous))
                        .foregroundStyle(.white)
                    }
                    .disabled(isScanning)

                    if discoveredRooms.isEmpty {
                        Text("Chưa thấy phòng nào. Hãy đảm bảo 2 máy cùng Wi-Fi / Phát Wi-Fi Hotspot hoặc nhập IP Host bên dưới.")
                            .font(.caption)
                            .foregroundStyle(.white.opacity(0.62))
                    } else {
                        ForEach(Array(discoveredRooms.enumerated()), id: \.offset) { _, room in
                            Button {
                                joinHost(ip: room.ip, port: room.port)
                            } label: {
                                HStack {
                                    VStack(alignment: .leading, spacing: 4) {
                                        Text("\(room.trainerName) (\(room.hostTrainerGender == 1 ? "Rosa" : "Nate")) [\(room.platformName)] · \(room.roomCode)")
                                            .font(.subheadline.bold())
                                            .foregroundStyle(.white)
                                        Text("Huy hiệu: \(room.badgeCount) · LvCap: \(room.hostLevelCap) · \(room.hostInBattle ? "Đang đánh (vào chờ)" : "Sẵn sàng") · \(room.rttMs)ms")
                                            .font(.caption2)
                                            .foregroundStyle(.white.opacity(0.68))
                                    }
                                    Spacer()
                                    Text("Vào")
                                        .font(.caption.bold())
                                        .foregroundStyle(.black)
                                        .padding(.horizontal, 12)
                                        .padding(.vertical, 6)
                                        .background(layoutStore.skin.accent, in: Capsule())
                                }
                                .padding(10)
                                .background(Color.white.opacity(0.06), in: RoundedRectangle(cornerRadius: 12, style: .continuous))
                            }
                            .buttonStyle(.plain)
                        }
                    }
                }
            }

            LegendGlassCard(skin: layoutStore.skin) {
                VStack(alignment: .leading, spacing: 10) {
                    Text("Kết nối trực tiếp theo IP (iOS ↔ Android)")
                        .font(.subheadline.bold())
                    TextField("Ví dụ: 192.168.43.1", text: $manualHostIp)
                        .keyboardType(.decimalPad)
                        .padding(11)
                        .background(Color.black.opacity(0.32), in: RoundedRectangle(cornerRadius: 12, style: .continuous))
                        .overlay(RoundedRectangle(cornerRadius: 12, style: .continuous).strokeBorder(Color.white.opacity(0.12), lineWidth: 1))
                    Button {
                        joinHost(ip: manualHostIp.trimmingCharacters(in: .whitespacesAndNewlines), port: udpPort)
                    } label: {
                        Text("Kết nối IP trực tiếp")
                            .font(.subheadline.bold())
                            .foregroundStyle(.black)
                            .frame(maxWidth: .infinity)
                            .padding(.vertical, 12)
                            .background(layoutStore.skin.accent, in: RoundedRectangle(cornerRadius: 12, style: .continuous))
                    }
                    .disabled(manualHostIp.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty)
                }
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
            ? "Đã gửi yêu cầu tham gia tới \(ip):\(port). Nếu Host đang đánh dở trận, bạn sẽ vào chế độ chờ và tự đồng bộ ngay khi trận kết thúc."
            : "Không thể kết nối tới \(ip):\(port)."
        appState.refreshCoopHud()
    }

    private static func generateRoomCode() -> String {
        let chars = Array("ABCDEFGHJKLMNPQRSTUVWXYZ23456789")
        return String((0..<6).map { _ in chars.randomElement()! })
    }
}
