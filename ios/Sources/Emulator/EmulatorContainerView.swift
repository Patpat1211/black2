import SwiftUI
import UIKit

struct EmulatorContainerView: View {
    @EnvironmentObject var appState: LegendAppState
    @EnvironmentObject var layoutStore: EmulatorLayoutStore

    @State private var showConsoleMenu = false
    @State private var showCoopLobby = false
    @State private var showLayoutEditor = false
    @State private var isLiveDraggingLayout = false
    @State private var fastForwardActive = false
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

                // Layer 1: Edge-to-Edge Dual DS Screens (100% Full Width in Portrait / Even 50-50 in Landscape)
                DualScreenRendererRepresentable(
                    bridge: appState.bridge,
                    topScreenFrame: consoleGeo.topScreenFrame,
                    bottomScreenFrame: consoleGeo.bottomScreenFrame,
                    pixelFilterNearest: activeCfg.pixelFilterNearest,
                    accentColor: layoutStore.skin.accentUIColor,
                    onFrameTick: {
                        appState.refreshCoopHud()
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

                // Layer 3: Only shown when actively dragging layout, receiving a Co-op battle invite, or showing brief toast
                VStack(spacing: 8) {
                    if isLiveDraggingLayout {
                        liveDragBanner(isLandscape: isLandscape)
                    }

                    if appState.hudStatus.pendingBattleInvite && !isLiveDraggingLayout {
                        battleInviteBanner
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

    // MARK: - Clean Delta-Style Console Quick Menu Sheet (triggered by hardware MENU button on faceplate)

    private func consoleQuickMenuSheet(isLandscape: Bool) -> some View {
        NavigationStack {
            ZStack {
                LegendBackdropView(skin: layoutStore.skin)

                ScrollView {
                    VStack(spacing: 14) {
                        // Compact Live Status Strip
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

                        // 2x3 Visual Console Action Grid
                        LazyVGrid(columns: [GridItem(.flexible(), spacing: 10), GridItem(.flexible(), spacing: 10)], spacing: 10) {
                            menuTile(icon: "paintbrush.fill", title: "Style Nút & UI", subtitle: "\(layoutStore.buttonStyle.shortName) · \(layoutStore.skin.shortName)", tint: layoutStore.skin.accent) {
                                showConsoleMenu = false
                                DispatchQueue.main.asyncAfter(deadline: .now() + 0.15) { showLayoutEditor = true }
                            }

                            menuTile(icon: "hand.draw.fill", title: "Kéo-Thả Vị Trí", subtitle: "Kéo màn & nút bằng tay", tint: .yellow) {
                                showConsoleMenu = false
                                DispatchQueue.main.asyncAfter(deadline: .now() + 0.15) { isLiveDraggingLayout = true }
                            }

                            menuTile(icon: "person.2.wave.2.fill", title: "Phòng Co-op", subtitle: "iOS ↔ Android · Gym 3+3", tint: .mint) {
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
                            Button {
                                showConsoleMenu = false
                                appState.bridge.sendBattleInvite(kind: 2, trainerOrSpeciesId: 1)
                                showToast("Đã gửi lời mời Co-op Battle 3+3 tới \(appState.hudStatus.partnerName)!")
                            } label: {
                                Label("Mời \(appState.hudStatus.partnerName) đánh Co-op 3+3", systemImage: "flame.fill")
                                    .font(.subheadline.bold())
                                    .foregroundStyle(.white)
                                    .frame(maxWidth: .infinity)
                                    .padding(.vertical, 12)
                                    .background(Color.indigo, in: RoundedRectangle(cornerRadius: 14, style: .continuous))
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
            return "Co-op: \(appState.hudStatus.partnerName) (\(ch)) · \(appState.hudStatus.rttMs)ms"
        } else if appState.hudStatus.isHost {
            return "Đang mở Host \(appState.hudStatus.roomCode)"
        } else {
            return "Chơi đơn (Co-op ngoại tuyến)"
        }
    }

    private var battleInviteBanner: some View {
        HStack {
            VStack(alignment: .leading, spacing: 2) {
                Text("\(appState.hudStatus.partnerName) mời đánh Co-op 3+3!")
                    .font(.subheadline.bold())
                    .foregroundStyle(.white)
                Text("Chạm để vào Multi-Battle 2v2 cùng đồng đội")
                    .font(.caption2)
                    .foregroundStyle(.white.opacity(0.85))
            }
            Spacer()
            Button("Vào đánh!") {
                appState.bridge.acceptPendingBattleInvite()
                appState.refreshCoopHud()
            }
            .buttonStyle(.borderedProminent)
            .tint(.orange)
        }
        .padding(12)
        .background(Color.indigo.opacity(0.92), in: RoundedRectangle(cornerRadius: 14, style: .continuous))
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
        DispatchQueue.main.asyncAfter(deadline: .now() + 2.2) {
            if toastMessage == text {
                toastMessage = nil
            }
        }
    }
}
