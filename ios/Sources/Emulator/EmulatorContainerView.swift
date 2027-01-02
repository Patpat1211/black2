import SwiftUI
import UIKit

struct EmulatorContainerView: View {
    @EnvironmentObject var appState: LegendAppState
    @EnvironmentObject var layoutStore: EmulatorLayoutStore

    @State private var showConsoleMenu = false
    @State private var showCoopLobby = false
    @State private var showLayoutEditor = false
    @State private var showPartnerActionDialog = false
    @State private var showLiveTradeSheet = false
    @State private var isLiveDraggingLayout = false
    @State private var fastForwardActive = false
    @State private var lastNotifiedInteractKind: UInt8 = 0
    @State private var lastNotifiedAiFailover = false
    @State private var toastMessage: String?

    var body: some View {
        GeometryReader { proxy in
            let containerSize = proxy.size
            let isLandscape = containerSize.width > containerSize.height
            let safeInsets = UIEdgeInsets(
                top: proxy.safeAreaInsets.top,
                left: proxy.safeAreaInsets.leading,
                bottom: proxy.safeAreaInsets.bottom,
                right: proxy.safeAreaInsets.trailing
            )
            let activeCfg = layoutStore.config(isLandscape: isLandscape)
            let consoleGeo = layoutStore.computeGeometry(containerSize: containerSize, safeArea: safeInsets)

            ZStack(alignment: .top) {
                Color.black.ignoresSafeArea()

                // Layer 1: Edge-to-Edge Dual DS Screens (Partner Nate/Rosa is rendered natively by DS 3D hardware!)
                DualScreenRendererRepresentable(
                    bridge: appState.bridge,
                    topScreenFrame: consoleGeo.topScreenFrame,
                    bottomScreenFrame: consoleGeo.bottomScreenFrame,
                    pixelFilterNearest: activeCfg.pixelFilterNearest,
                    accentColor: layoutStore.skin.accentUIColor,
                    onFrameTick: {
                        handleFrameTick()
                    }
                )
                .ignoresSafeArea()

                // Layer 2: Molded Console Faceplate + Native Multi-Touch Gamepad (with integrated MENU & FF keys!)
                TouchControllerOverlay(
                    geometry: consoleGeo,
                    skin: layoutStore.skin,
                    buttonStyle: layoutStore.buttonStyle,
                    buttonOpacity: activeCfg.buttonOpacity,
                    hapticsEnabled: layoutStore.hapticsEnabled,
                    hapticStrength: layoutStore.hapticStrength,
                    isEditingLayout: isLiveDraggingLayout,
                    fastForwardActive: fastForwardActive,
                    coopConnected: appState.hudStatus.connected,
                    onMaskChanged: { newMask in
                        appState.bridge.setButtonMask(newMask)
                    },
                    onMenuTapped: {
                        showConsoleMenu = true
                    },
                    onToggleFastForward: {
                        toggleFastForward()
                    },
                    onDragElement: { element, dx, dy in
                        layoutStore.nudgeElement(element, dx: dx, dy: dy, isLandscape: isLandscape)
                    }
                )
                .ignoresSafeArea()

                // Layer 3: Compact Joined-World status pill, incoming requests, & in-game A-button partner dialog
                VStack(spacing: 8) {
                    if isLiveDraggingLayout {
                        liveDragBanner(isLandscape: isLandscape)
                    } else if appState.hudStatus.connected || appState.hudStatus.aiFailoverActive {
                        compactPartnerPill
                    }

                    if appState.hudStatus.pendingInteractKind != 0 && !isLiveDraggingLayout {
                        IncomingCoopRequestBanner(
                            partnerName: appState.hudStatus.partnerName.isEmpty ? "Đồng đội" : appState.hudStatus.partnerName,
                            requestKind: appState.hudStatus.pendingInteractKind,
                            onAccept: {
                                appState.bridge.respondToPendingInteract(true)
                                appState.refreshCoopHud()
                                if appState.hudStatus.tradeSessionActive {
                                    showLiveTradeSheet = true
                                } else {
                                    showToast("Đã chấp nhận yêu cầu Battle với \(appState.hudStatus.partnerName)!")
                                }
                            },
                            onDecline: {
                                appState.bridge.respondToPendingInteract(false)
                                appState.refreshCoopHud()
                            }
                        )
                    } else if appState.hudStatus.pendingBattleInvite && !isLiveDraggingLayout {
                        battleInviteBanner
                    } else if appState.hudStatus.outgoingBattleInvitePending && !isLiveDraggingLayout {
                        outgoingBattleInviteBanner
                    }

                    if showPartnerActionDialog && appState.hudStatus.connected && !isLiveDraggingLayout {
                        PartnerActionDialogView(
                            partnerName: appState.hudStatus.partnerName.isEmpty ? "Đồng đội" : appState.hudStatus.partnerName,
                            partnerGender: appState.hudStatus.partnerTrainerGender,
                            sameMap: appState.hudStatus.sameMapAsPartner,
                            autoInviteEnabled: appState.hudStatus.autoInviteBattles,
                            accent: layoutStore.skin.accent,
                            onAskTrade: {
                                showPartnerActionDialog = false
                                appState.bridge.sendInteractRequest(kind: 1) // Trade
                                showToast("Đã gửi yêu cầu Giao Dịch Pokémon tới \(appState.hudStatus.partnerName)...")
                            },
                            onAskPvpBattle: {
                                showPartnerActionDialog = false
                                appState.bridge.sendInteractRequest(kind: 2) // PvP Battle
                                showToast("Đã gửi lời thách đấu PvP tới \(appState.hudStatus.partnerName)...")
                            },
                            onToggleAutoCoopBattle: {
                                let nextState = !appState.hudStatus.autoInviteBattles
                                appState.bridge.setAutoInviteBattles(nextState)
                                appState.refreshCoopHud()
                                showToast(nextState ? "Đã BẬT tự mời Co-op 2v2 khi gặp Quái / NPC / Gym!" : "Đã TẮT tự mời Co-op (sẽ đánh Solo khi gặp trận).")
                            },
                            onDismiss: {
                                showPartnerActionDialog = false
                            }
                        )
                        .padding(.top, 4)
                    }

                    Spacer()

                    if let msg = toastMessage {
                        Text(msg)
                            .font(.caption.bold())
                            .foregroundStyle(.white)
                            .padding(.horizontal, 14)
                            .padding(.vertical, 8)
                            .background(.ultraThinMaterial, in: Capsule())
                            .overlay(Capsule().strokeBorder(layoutStore.skin.accent.opacity(0.45), lineWidth: 1))
                            .padding(.bottom, isLandscape ? 16 : 215)
                    }
                }
                .padding(.top, max(safeInsets.top, 6))
                .padding(.horizontal, max(safeInsets.left, safeInsets.right, 10))
                .ignoresSafeArea(edges: [.top, .horizontal])
            }
            .sheet(isPresented: $showConsoleMenu) {
                consoleQuickMenuSheet(isLandscape: isLandscape)
                    .presentationDetents([.medium, .large])
                    .presentationDragIndicator(.visible)
            }
            .sheet(isPresented: $showCoopLobby) {
                CoopLobbyView()
                    .environmentObject(appState)
                    .environmentObject(layoutStore)
            }
            .sheet(isPresented: $showLiveTradeSheet, onDismiss: {
                if appState.hudStatus.tradeSessionActive {
                    appState.bridge.cancelActiveTrade()
                    appState.refreshCoopHud()
                }
            }) {
                CoopLiveTradeSheetView()
                    .environmentObject(appState)
                    .environmentObject(layoutStore)
            }
            .sheet(isPresented: $showLayoutEditor) {
                LayoutEditorSheetView(
                    layoutStore: layoutStore,
                    initialIsLandscape: isLandscape,
                    onStartLiveDrag: {
                        isLiveDraggingLayout = true
                    }
                )
            }
        }
        .defersSystemGestures(on: .all)
        .persistentSystemOverlays(.hidden)
        .statusBarHidden(true)
    }

    private func handleFrameTick() {
        appState.refreshCoopHud()
        let hud = appState.hudStatus

        // Trigger partner interaction menu when player walks up to Partner MMdl in DS Overworld and presses A!
        if appState.bridge.consumeInGamePartnerInteractTrigger() {
            UINotificationFeedbackGenerator().notificationOccurred(.success)
            showPartnerActionDialog = true
        }

        // Haptic notification when a new Trade or Battle request arrives from partner
        if hud.pendingInteractKind != 0 && hud.pendingInteractKind != lastNotifiedInteractKind {
            UINotificationFeedbackGenerator().notificationOccurred(.warning)
        }
        lastNotifiedInteractKind = hud.pendingInteractKind

        // Notify immediately if partner disconnected / left mid-battle and AI took over cleanly
        if hud.aiFailoverActive && !lastNotifiedAiFailover {
            UINotificationFeedbackGenerator().notificationOccurred(.warning)
            showToast("Đồng đội rời trận — AI tạm điều khiển thay để bạn đánh xong trận!")
        }
        lastNotifiedAiFailover = hud.aiFailoverActive

        // Automatically open/close live 220-byte Gen 5 Party Trade sheet when both sides enter/finish Trade
        if hud.tradeSessionActive && !showLiveTradeSheet {
            showPartnerActionDialog = false
            showLiveTradeSheet = true
        } else if !hud.tradeSessionActive && showLiveTradeSheet {
            showLiveTradeSheet = false
        }

        // Show completion notice & flush battery save after live RAM Pokémon Trade!
        if !hud.tradeCompletedNotice.isEmpty {
            let notice = hud.tradeCompletedNotice
            appState.bridge.clearTradeCompletedNotice()
            _ = appState.bridge.flushBatterySave()
            UINotificationFeedbackGenerator().notificationOccurred(.success)
            showToast(notice)
        }
    }

    private var compactPartnerPill: some View {
        Button {
            showPartnerActionDialog.toggle()
        } label: {
            HStack(spacing: 6) {
                Circle()
                    .fill(appState.hudStatus.sameMapAsPartner ? Color.green : Color.yellow)
                    .frame(width: 7, height: 7)
                Text(partnerPillText)
                    .font(.system(size: 11, weight: .bold))
                    .foregroundStyle(.white)
                    .lineLimit(1)
                Image(systemName: "arrow.left.arrow.right")
                    .font(.system(size: 10, weight: .bold))
                    .foregroundStyle(layoutStore.skin.accent)
            }
            .padding(.horizontal, 11)
            .padding(.vertical, 5)
            .background(Color.black.opacity(0.68), in: Capsule())
            .overlay(Capsule().strokeBorder(Color.white.opacity(0.22), lineWidth: 0.9))
        }
        .buttonStyle(.plain)
    }

    private var partnerPillText: String {
        let h = appState.hudStatus
        let name = h.partnerName.isEmpty ? "Đồng đội" : h.partnerName
        if h.aiFailoverActive {
            return "AI đang điều khiển thay \(name) (Đánh tiếp không bị đơ)"
        }
        if h.nativeBattleLockstepActive {
            let mode = h.nativeBattleIsPvp ? "PvP 1v1" : "Co-op 2v2"
            return "\(name) · \(mode) Đồng Bộ · \(max(1, h.rttMs))ms"
        }
        if !h.romHookActive {
            return "\(name) · Đang chờ ROM Hook · \(max(1, h.rttMs))ms"
        }
        if h.partnerMmdlVisible {
            return "\(name) · Đã hiện · Lại gần bấm A / Chạm"
        }
        if h.sameMapAsPartner {
            let dx = Int(h.partnerX) - Int(h.localX)
            let dy = Int(h.partnerY) - Int(h.localY)
            let dist = max(abs(dx), abs(dy))
            let dirArrow: String = abs(dx) >= abs(dy) ? (dx > 0 ? "→" : "←") : (dy > 0 ? "↓" : "↑")
            return "\(name) · Cùng vùng \(dirArrow)\(dist) ô · \(max(1, h.rttMs))ms"
        }
        if h.partnerMapId == 0 {
            return "\(name) · Đang vào game · \(max(1, h.rttMs))ms"
        }
        return "\(name) · Map #\(h.partnerMapId) (bạn #\(h.localMapId)) · \(max(1, h.rttMs))ms"
    }

    // MARK: - Clean Delta-Style Console Quick Menu Sheet

    private func consoleQuickMenuSheet(isLandscape: Bool) -> some View {
        NavigationStack {
            ZStack {
                LegendBackdropView(skin: layoutStore.skin)

                ScrollView {
                    VStack(spacing: 14) {
                        HStack(spacing: 10) {
                            Circle()
                                .fill(appState.hudStatus.connected ? Color.green : (appState.hudStatus.isHost ? Color.orange : Color.gray))
                                .frame(width: 9, height: 9)
                            Text(coopStatusSummary)
                                .font(.caption.bold())
                                .foregroundStyle(.white)
                            Spacer()
                            Text("Cap Lv.\(appState.hudStatus.effectiveBattleCap > 0 ? appState.hudStatus.effectiveBattleCap : appState.hudStatus.personalLevelCap)")
                                .font(.caption.monospaced().bold())
                                .foregroundStyle(layoutStore.skin.accent)
                                .padding(.horizontal, 9)
                                .padding(.vertical, 4)
                                .background(layoutStore.skin.accent.opacity(0.16), in: Capsule())
                        }
                        .padding(12)
                        .background(Color.white.opacity(0.06), in: RoundedRectangle(cornerRadius: 14, style: .continuous))

                        LazyVGrid(columns: [GridItem(.flexible(), spacing: 10), GridItem(.flexible(), spacing: 10)], spacing: 10) {
                            menuTile(icon: "paintbrush.fill", title: "Style Nút & UI", subtitle: "\(layoutStore.buttonStyle.shortName) · \(layoutStore.skin.shortName)", tint: layoutStore.skin.accent) {
                                showConsoleMenu = false
                                DispatchQueue.main.asyncAfter(deadline: .now() + 0.15) { showLayoutEditor = true }
                            }

                            menuTile(icon: "hand.draw.fill", title: "Kéo-Thả Vị Trí", subtitle: "Kéo màn & nút bằng tay", tint: .yellow) {
                                showConsoleMenu = false
                                DispatchQueue.main.asyncAfter(deadline: .now() + 0.15) { isLiveDraggingLayout = true }
                            }

                            menuTile(icon: "person.2.wave.2.fill", title: "Phòng Co-op", subtitle: appState.hudStatus.connected ? "Đang kết nối" : "Host / Join", tint: .mint) {
                                showConsoleMenu = false
                                DispatchQueue.main.asyncAfter(deadline: .now() + 0.15) { showCoopLobby = true }
                            }

                            menuTile(icon: "forward.fill", title: fastForwardActive ? "Đang Tăng Tốc" : "Tăng Tốc Game", subtitle: "Tốc độ \(fastForwardActive ? max(2, appState.fastForwardMultiplier) : 1)x", tint: .orange) {
                                toggleFastForward()
                            }

                            menuTile(icon: "tray.and.arrow.down.fill", title: "Save State", subtitle: "Lưu nhanh vào Ô 1", tint: .cyan) {
                                showConsoleMenu = false
                                performSaveState()
                            }

                            menuTile(icon: "tray.and.arrow.up.fill", title: "Load State", subtitle: "Tải nhanh từ Ô 1", tint: .purple) {
                                showConsoleMenu = false
                                performLoadState()
                            }
                        }

                        if appState.hudStatus.connected {
                            HStack(spacing: 10) {
                                Button {
                                    showConsoleMenu = false
                                    appState.bridge.sendInteractRequest(kind: 1)
                                    showToast("Đã gửi yêu cầu Giao Dịch Pokémon tới \(appState.hudStatus.partnerName)!")
                                } label: {
                                    Label("Hỏi Trade", systemImage: "arrow.left.arrow.right.circle.fill")
                                        .font(.subheadline.bold())
                                        .foregroundStyle(.black)
                                        .frame(maxWidth: .infinity)
                                        .padding(.vertical, 12)
                                        .background(Color.mint, in: RoundedRectangle(cornerRadius: 14, style: .continuous))
                                }

                                Button {
                                    showConsoleMenu = false
                                    appState.bridge.sendInteractRequest(kind: 2)
                                    showToast("Đã gửi lời thách đấu PvP tới \(appState.hudStatus.partnerName)!")
                                } label: {
                                    Label("Thách Đấu", systemImage: "bolt.shield.fill")
                                        .font(.subheadline.bold())
                                        .foregroundStyle(.white)
                                        .frame(maxWidth: .infinity)
                                        .padding(.vertical, 12)
                                        .background(Color.orange, in: RoundedRectangle(cornerRadius: 14, style: .continuous))
                                }
                            }
                        }

                        HStack(spacing: 10) {
                            Button {
                                _ = appState.bridge.flushBatterySave()
                                showConsoleMenu = false
                                showToast("Đã đồng bộ file Save (.sav) an toàn.")
                            } label: {
                                Label("Ghi Save .sav", systemImage: "externaldrive.badge.checkmark")
                                    .font(.caption.bold())
                                    .foregroundStyle(.white)
                                    .frame(maxWidth: .infinity)
                                    .padding(.vertical, 12)
                                    .background(Color.white.opacity(0.08), in: RoundedRectangle(cornerRadius: 14, style: .continuous))
                            }

                            Button(role: .destructive) {
                                showConsoleMenu = false
                                appState.stopGame()
                            } label: {
                                Label("Về Trang Chủ", systemImage: "house.fill")
                                    .font(.caption.bold())
                                    .foregroundStyle(.red)
                                    .frame(maxWidth: .infinity)
                                    .padding(.vertical, 12)
                                    .background(Color.red.opacity(0.16), in: RoundedRectangle(cornerRadius: 14, style: .continuous))
                            }
                        }
                    }
                    .padding()
                }
            }
            .navigationTitle("Menu Máy Chơi Game")
            .navigationBarTitleDisplayMode(.inline)
            .toolbar {
                ToolbarItem(placement: .navigationBarTrailing) {
                    Button("Chơi tiếp") { showConsoleMenu = false }
                        .font(.headline)
                        .foregroundStyle(layoutStore.skin.accent)
                }
            }
        }
    }

    private func menuTile(icon: String, title: String, subtitle: String, tint: Color, action: @escaping () -> Void) -> some View {
        Button(action: action) {
            VStack(alignment: .leading, spacing: 8) {
                Image(systemName: icon)
                    .font(.system(size: 18, weight: .bold))
                    .foregroundStyle(tint)
                    .frame(width: 34, height: 34)
                    .background(tint.opacity(0.18), in: RoundedRectangle(cornerRadius: 10, style: .continuous))
                Text(title)
                    .font(.subheadline.bold())
                    .foregroundStyle(.white)
                Text(subtitle)
                    .font(.caption2)
                    .foregroundStyle(.white.opacity(0.62))
                    .lineLimit(1)
            }
            .frame(maxWidth: .infinity, alignment: .leading)
            .padding(12)
            .background(Color.white.opacity(0.065), in: RoundedRectangle(cornerRadius: 16, style: .continuous))
            .overlay(RoundedRectangle(cornerRadius: 16, style: .continuous).strokeBorder(Color.white.opacity(0.10), lineWidth: 1))
        }
        .buttonStyle(.plain)
    }

    private func liveDragBanner(isLandscape: Bool) -> some View {
        HStack(spacing: 8) {
            Image(systemName: "hand.draw.fill")
                .foregroundStyle(.yellow)
            Text("Kéo màn & nút (\(isLandscape ? "Ngang" : "Dọc"))")
                .font(.caption.bold())
                .foregroundStyle(.white)
                .lineLimit(1)
            Spacer()
            Button("Reset") {
                layoutStore.resetOrientation(isLandscape: isLandscape)
            }
            .font(.caption2.bold())
            .padding(.horizontal, 10)
            .padding(.vertical, 6)
            .background(Color.white.opacity(0.16), in: Capsule())
            .foregroundStyle(.white)

            Button("Style") {
                isLiveDraggingLayout = false
                showLayoutEditor = true
            }
            .font(.caption2.bold())
            .padding(.horizontal, 10)
            .padding(.vertical, 6)
            .background(layoutStore.skin.accent.opacity(0.30), in: Capsule())
            .foregroundStyle(.white)

            Button("Xong") {
                isLiveDraggingLayout = false
            }
            .font(.caption2.bold())
            .padding(.horizontal, 12)
            .padding(.vertical, 6)
            .background(layoutStore.skin.accent, in: Capsule())
            .foregroundStyle(.black)
        }
        .padding(.horizontal, 12)
        .padding(.vertical, 6)
        .background(Color.black.opacity(0.84), in: Capsule())
        .overlay(Capsule().strokeBorder(Color.yellow.opacity(0.7), lineWidth: 1.2))
    }

    private var coopStatusSummary: String {
        if appState.hudStatus.aiFailoverActive {
            return "AI Partner (3+3) · Đang chờ đồng đội nối lại"
        } else if appState.hudStatus.connected && appState.hudStatus.standbyHostInBattle {
            return "Đang chờ Host kết thúc trận..."
        } else if appState.hudStatus.connected {
            let ch = appState.hudStatus.partnerTrainerGender == 1 ? "Rosa" : "Nate"
            return "Co-op: \(appState.hudStatus.partnerName) (\(ch)) · \(max(1, appState.hudStatus.rttMs))ms"
        } else if appState.hudStatus.isHost {
            return "Đang mở Host \(appState.hudStatus.roomCode)"
        } else {
            return "Chơi đơn (Co-op ngoại tuyến)"
        }
    }

    private func battleKindLabel(_ kind: UInt8) -> String {
        switch kind {
        case 0: return "Quái Hoang Dã"
        case 1: return "NPC Trainer"
        case 2: return "Gym Leader"
        case 3: return "Cốt Truyện"
        case 4: return "PvP 1v1"
        default: return "Co-op"
        }
    }

    private var battleInviteBanner: some View {
        let name = appState.hudStatus.partnerName.isEmpty ? "Đồng đội" : appState.hudStatus.partnerName
        let kindStr = battleKindLabel(appState.hudStatus.pendingBattleKind)
        return HStack(spacing: 8) {
            VStack(alignment: .leading, spacing: 2) {
                Text("\(name) mời đánh \(kindStr) (3+3)!")
                    .font(.subheadline.bold())
                    .foregroundStyle(.white)
                Text("Multi-Battle 2v2 gốc của game · Đồng bộ Ability/Move/Đổi con")
                    .font(.caption2)
                    .foregroundStyle(.white.opacity(0.85))
            }
            Spacer()
            Button("Từ chối") {
                appState.bridge.declinePendingBattleInvite()
                appState.refreshCoopHud()
            }
            .buttonStyle(.bordered)
            .tint(.white)

            Button("Vào đánh!") {
                appState.bridge.acceptPendingBattleInvite()
                appState.refreshCoopHud()
            }
            .buttonStyle(.borderedProminent)
            .tint(.orange)
        }
        .padding(12)
        .background(Color.indigo.opacity(0.94), in: RoundedRectangle(cornerRadius: 14, style: .continuous))
        .overlay(RoundedRectangle(cornerRadius: 14, style: .continuous).strokeBorder(Color.orange.opacity(0.55), lineWidth: 1))
    }

    private var outgoingBattleInviteBanner: some View {
        let name = appState.hudStatus.partnerName.isEmpty ? "Đồng đội" : appState.hudStatus.partnerName
        let kindStr = battleKindLabel(appState.hudStatus.outgoingBattleKind)
        return HStack(spacing: 8) {
            ProgressView()
                .tint(.white)
                .scaleEffect(0.85)
            VStack(alignment: .leading, spacing: 2) {
                Text("Đang mời \(name) vào trận \(kindStr)...")
                    .font(.caption.bold())
                    .foregroundStyle(.white)
                Text("Trận sẽ tự bắt đầu 2v2 ngay khi \(name) đồng ý")
                    .font(.caption2)
                    .foregroundStyle(.white.opacity(0.82))
            }
            Spacer()
            Button("Đánh Solo") {
                appState.bridge.soloOverridePendingBattle()
                appState.refreshCoopHud()
            }
            .font(.caption.bold())
            .buttonStyle(.bordered)
            .tint(.white)
        }
        .padding(11)
        .background(Color.black.opacity(0.84), in: RoundedRectangle(cornerRadius: 14, style: .continuous))
        .overlay(RoundedRectangle(cornerRadius: 14, style: .continuous).strokeBorder(layoutStore.skin.accent.opacity(0.6), lineWidth: 1))
    }

    private func toggleFastForward() {
        fastForwardActive.toggle()
        let mult = fastForwardActive ? max(2, appState.fastForwardMultiplier) : 1
        appState.bridge.setFastForwardMultiplier(mult)
        showToast(fastForwardActive ? "Tăng tốc \(mult)x" : "Tốc độ chuẩn 1x")
    }

    private func performSaveState() {
        let stateURL = appState.documentsDirectory.appendingPathComponent("legend_slot1.mln")
        if let err = appState.bridge.saveState(toPath: stateURL.path) {
            showToast(err)
        } else {
            showToast("Đã lưu Save State vào Ô 1.")
        }
    }

    private func performLoadState() {
        let stateURL = appState.documentsDirectory.appendingPathComponent("legend_slot1.mln")
        if let err = appState.bridge.loadState(fromPath: stateURL.path) {
            showToast(err)
        } else {
            showToast("Đã tải Save State từ Ô 1.")
        }
    }

    private func showToast(_ text: String) {
        toastMessage = text
        DispatchQueue.main.asyncAfter(deadline: .now() + 2.8) {
            if toastMessage == text {
                toastMessage = nil
            }
        }
    }
}
