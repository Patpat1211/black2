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

    private let pollTimer = Timer.publish(every: 0.35, on: .main, in: .common).autoconnect()
    private let autoScanTimer = Timer.publish(every: 2.2, on: .main, in: .common).autoconnect()

    var body: some View {
        NavigationStack {
            ZStack {
                LegendBackdropView(skin: layoutStore.skin)

                ScrollView {
                    VStack(spacing: 16) {
                        if appState.hudStatus.connected {
                            connectedWorldBanner
                        } else if appState.hudStatus.isHost {
                            hostingWaitingBanner
                        }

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

                        if !appState.hudStatus.lastErrorMessage.isEmpty {
                            HStack(spacing: 8) {
                                Image(systemName: "exclamationmark.triangle.fill")
                                    .foregroundStyle(.orange)
                                Text(appState.hudStatus.lastErrorMessage)
                                    .font(.caption.bold())
                                    .foregroundStyle(.white)
                                Spacer()
                            }
                            .padding(12)
                            .background(Color.orange.opacity(0.18), in: RoundedRectangle(cornerRadius: 14, style: .continuous))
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
            .navigationTitle("Phòng Co-op Thế Giới Chung")
            .navigationBarTitleDisplayMode(.inline)
            .onAppear {
                localIps = appState.bridge.localIPv4Addresses()
                appState.refreshCoopHud()
                appState.bonjourManager.startBrowsing()
                scanLan(silent: true)
            }
            .onDisappear {
                appState.bonjourManager.stopBrowsing()
            }
            .onReceive(pollTimer) { _ in
                appState.refreshCoopHud()
            }
            .onReceive(autoScanTimer) { _ in
                if selectedTab == 1 && !appState.hudStatus.connected && !isScanning {
                    scanLan(silent: true)
                }
            }
            .toolbar {
                ToolbarItem(placement: .navigationBarTrailing) {
                    Button("Đóng") { dismiss() }
                        .foregroundStyle(layoutStore.skin.accent)
                }
            }
        }
    }

    private var connectedWorldBanner: some View {
        LegendGlassCard(skin: layoutStore.skin) {
            VStack(alignment: .leading, spacing: 12) {
                HStack(spacing: 10) {
                    Circle()
                        .fill(Color.green)
                        .frame(width: 11, height: 11)
                    VStack(alignment: .leading, spacing: 2) {
                        Text("ĐÃ KẾT NỐI VỚI \(appState.hudStatus.partnerName.uppercased())")
                            .font(.subheadline.weight(.black))
                            .foregroundStyle(.mint)
                        Text("Nhân vật đồng đội: \(appState.hudStatus.partnerTrainerGender == 1 ? "Rosa (Nữ)" : "Nate (Nam)") · \(appState.hudStatus.partnerPlatformName) · \(max(1, appState.hudStatus.rttMs))ms")
                            .font(.caption2)
                            .foregroundStyle(.white.opacity(0.82))
                    }
                    Spacer()
                }

                Text("Hai máy đã nối mạng trực tiếp P2P! Vào game đứng cùng bản đồ (ví dụ trước cửa Gym 1 Aspertia City) sẽ thấy nhân vật của nhau hiện ngay trong thế giới DS, lại gần bấm A để hỏi Trade hoặc Battle.")
                    .font(.caption2)
                    .foregroundStyle(.white.opacity(0.75))

                HStack(spacing: 10) {
                    Button {
                        dismiss()
                        if !appState.isPlaying && appState.romURL != nil {
                            appState.launchGame()
                        }
                    } label: {
                        Label(appState.isPlaying ? "Quay lại Thế Giới Chung" : "Vào Thế Giới Chung Ngay", systemImage: "play.fill")
                            .font(.subheadline.bold())
                            .foregroundStyle(.black)
                            .frame(maxWidth: .infinity)
                            .padding(.vertical, 12)
                            .background(Color.mint, in: RoundedRectangle(cornerRadius: 13, style: .continuous))
                    }
                    .buttonStyle(.plain)

                    Button(role: .destructive) {
                        appState.bonjourManager.stopAdvertising()
                        appState.bridge.leaveRoom()
                        appState.refreshCoopHud()
                        feedbackMessage = "Đã ngắt kết nối phòng Co-op."
                    } label: {
                        Text("Thoát")
                            .font(.caption.bold())
                            .foregroundStyle(.red)
                            .padding(.horizontal, 14)
                            .padding(.vertical, 12)
                            .background(Color.red.opacity(0.16), in: RoundedRectangle(cornerRadius: 13, style: .continuous))
                    }
                    .buttonStyle(.plain)
                }
            }
        }
    }

    private var hostingWaitingBanner: some View {
        HStack(spacing: 10) {
            ProgressView().tint(.mint)
            VStack(alignment: .leading, spacing: 2) {
                Text("Đang mở phòng \(appState.hudStatus.roomCode) · Đang phát sóng Bonjour & LAN")
                    .font(.caption.bold())
                    .foregroundStyle(.white)
                Text("Máy thứ 2 chỉ cần mở tab Vào phòng (Join) cùng Wi-Fi/Hotspot là thấy ngay!")
                    .font(.caption2)
                    .foregroundStyle(.white.opacity(0.72))
            }
            Spacer()
            Button("Tắt") {
                appState.bonjourManager.stopAdvertising()
                appState.bridge.leaveRoom()
                appState.refreshCoopHud()
            }
            .font(.caption2.bold())
            .foregroundStyle(.orange)
        }
        .padding(12)
        .background(Color.cyan.opacity(0.15), in: RoundedRectangle(cornerRadius: 14, style: .continuous))
        .overlay(RoundedRectangle(cornerRadius: 14, style: .continuous).strokeBorder(Color.cyan.opacity(0.45), lineWidth: 1))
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
                    Label("Thế giới chung trực tiếp trên ROM NDS", systemImage: "cpu.fill")
                        .font(.caption.bold())
                        .foregroundStyle(layoutStore.skin.accent)
                    Text("• Patch trực tiếp nhân ARM9 của ROM Legend Black 2: nhân vật Nate/Rosa của bạn bè xuất hiện thật trên bản đồ 3D DS (0 delay, không vẽ đè giả).\n• Lại gần đồng đội bấm A để hỏi Giao Dịch Pokémon (Trade trực tiếp RAM) hoặc Thách Đấu PvP / Co-op 3+3.\n• Chạy nền mạng 120Hz: mở phòng ngay từ Trang Chủ hoặc trong game đều nhận lời mời tức thì.")
                        .font(.caption2)
                        .foregroundStyle(.white.opacity(0.74))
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
                if ok {
                    localIps = appState.bridge.localIPv4Addresses()
                    appState.bonjourManager.startAdvertising(
                        roomCode: roomCode,
                        trainerName: appState.trainerName,
                        gender: appState.selectedCharacterGender,
                        udpPort: udpPort,
                        badgeCount: 0,
                        levelCap: 13,
                        localIps: localIps
                    )
                    feedbackMessage = "Đã mở phòng \(roomCode) (UDP :\(udpPort) + Bonjour). Máy kia vào tab Vào phòng là thấy ngay!"
                } else {
                    feedbackMessage = "Không thể mở cổng UDP \(udpPort)."
                }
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
                        scanLan(silent: false)
                    } label: {
                        HStack {
                            Label(isScanning ? "Đang quét Wi-Fi / Hotspot..." : "Quét lại phòng iOS & Android quanh đây", systemImage: "magnifyingglass")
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

                    // Native Apple Bonjour hosts (instant <0.3s discovery on iPhone Wi-Fi & Hotspot!)
                    ForEach(appState.bonjourManager.discoveredHosts) { host in
                        roomRow(
                            title: "\(host.trainerName) (\(host.gender == 1 ? "Rosa" : "Nate")) [\(host.platformName) · Bonjour] · \(host.roomCode)",
                            subtitle: "IP \(host.ip):\(host.port) · Huy hiệu \(host.badgeCount) · LvCap \(host.levelCap)",
                            ip: host.ip,
                            port: host.port
                        )
                    }

                    // UDP multi-subnet LAN rooms (iOS <-> Android cross-play)
                    ForEach(Array(filteredUdpRooms.enumerated()), id: \.offset) { _, room in
                        roomRow(
                            title: "\(room.trainerName) (\(room.hostTrainerGender == 1 ? "Rosa" : "Nate")) [\(room.platformName)] · \(room.roomCode)",
                            subtitle: "IP \(room.endpointText) · Huy hiệu \(room.badgeCount) · LvCap \(room.hostLevelCap) · \(room.rttMs)ms",
                            ip: room.ip,
                            port: room.port
                        )
                    }

                    if appState.bonjourManager.discoveredHosts.isEmpty && discoveredRooms.isEmpty {
                        Text("Đang tự động dò phòng mỗi 2 giây qua Bonjour & LAN... Hãy bật Host trên máy kia (cùng Wi-Fi hoặc điểm phát sóng Hotspot) hoặc nhập IP bên dưới.")
                            .font(.caption)
                            .foregroundStyle(.white.opacity(0.65))
                    }
                }
            }

            LegendGlassCard(skin: layoutStore.skin) {
                VStack(alignment: .leading, spacing: 10) {
                    Text("Kết nối trực tiếp theo IP (iOS ↔ Android)")
                        .font(.subheadline.bold())
                    TextField("Ví dụ: 172.20.10.1 hoặc 192.168.1.15", text: $manualHostIp)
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

    private var filteredUdpRooms: [LegendDiscoveredRoomObjC] {
        let bonjourKeys = Set(appState.bonjourManager.discoveredHosts.map { "\($0.ip):\($0.port)" })
        return discoveredRooms.filter { !bonjourKeys.contains("\($0.ip):\($0.port)") }
    }

    private func roomRow(title: String, subtitle: String, ip: String, port: UInt16) -> some View {
        Button {
            joinHost(ip: ip, port: port)
        } label: {
            HStack {
                VStack(alignment: .leading, spacing: 4) {
                    Text(title)
                        .font(.subheadline.bold())
                        .foregroundStyle(.white)
                    Text(subtitle)
                        .font(.caption2)
                        .foregroundStyle(.white.opacity(0.70))
                }
                Spacer()
                Text("Vào")
                    .font(.caption.bold())
                    .foregroundStyle(.black)
                    .padding(.horizontal, 13)
                    .padding(.vertical, 7)
                    .background(layoutStore.skin.accent, in: Capsule())
            }
            .padding(10)
            .background(Color.white.opacity(0.07), in: RoundedRectangle(cornerRadius: 12, style: .continuous))
        }
        .buttonStyle(.plain)
    }

    private func scanLan(silent: Bool) {
        isScanning = true
        DispatchQueue.global(qos: .userInitiated).async {
            let found = appState.bridge.discoverLanRooms(onPort: udpPort, timeoutMs: 450)
            DispatchQueue.main.async {
                discoveredRooms = found
                isScanning = false
                if !silent {
                    let total = found.count + appState.bonjourManager.discoveredHosts.count
                    feedbackMessage = total == 0 ? "Chưa tìm thấy phòng LAN/Bonjour." : "Tìm thấy \(total) phòng Co-op sẵn sàng!"
                }
            }
        }
    }

    private func joinHost(ip: String, port: UInt16) {
        appState.bridge.setLocalTrainerName(appState.trainerName)
        appState.syncLocalCharacterToBridge()
        let ok = appState.bridge.joinRoom(atIp: ip, port: port, guestBadgeMask: 0, guestConfig0: 0)
        feedbackMessage = ok
            ? "Đang bắt tay P2P với \(ip):\(port) (tự động gửi lại đảm bảo không mất gói)..."
            : "Không thể kết nối tới \(ip):\(port)."
        appState.refreshCoopHud()
    }

    private static func generateRoomCode() -> String {
        let chars = Array("ABCDEFGHJKLMNPQRSTUVWXYZ23456789")
        return String((0..<6).map { _ in chars.randomElement()! })
    }
}

private extension LegendDiscoveredRoomObjC {
    var endpointText: String { "\(ip):\(port)" }
}
