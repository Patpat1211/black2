import SwiftUI
import UIKit

/// Defers iOS bottom Home Indicator & screen-edge gestures so rapid taps on D-Pad / B / START / SELECT
/// respond instantly with 0ms system gesture delay!
struct SystemGestureDeferringModifier: UIViewControllerRepresentable {
    func makeUIViewController(context: Context) -> EdgeDeferringController {
        EdgeDeferringController()
    }

    func updateUIViewController(_ uiViewController: EdgeDeferringController, context: Context) {
        uiViewController.setNeedsUpdateOfScreenEdgesDeferringSystemGestures()
        uiViewController.setNeedsUpdateOfHomeIndicatorAutoHidden()
    }
}

final class EdgeDeferringController: UIViewController {
    override var preferredScreenEdgesDeferringSystemGestures: UIRectEdge { .all }
    override var prefersHomeIndicatorAutoHidden: Bool { true }
    override func viewDidLoad() {
        super.viewDidLoad()
        view.backgroundColor = .clear
        view.isUserInteractionEnabled = false
    }
}

struct EmulatorContainerView: View {
    @EnvironmentObject var appState: LegendAppState
    @EnvironmentObject var layoutStore: EmulatorLayoutStore

    @State private var showCoopLobby = false
    @State private var showLayoutEditor = false
    @State private var showMenuSheet = false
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
            let topBarHeight: CGFloat = isLandscape ? 36 : 42
            let activeCfg = layoutStore.config(isLandscape: isLandscape)
            let consoleGeo = layoutStore.computeGeometry(
                containerSize: containerSize,
                safeArea: safeInsets,
                topBarHeight: topBarHeight
            )

            ZStack(alignment: .top) {
                LegendBackdropView(skin: layoutStore.skin)

                // Tell iOS to defer Home Indicator & screen edge gestures so buttons respond instantly
                SystemGestureDeferringModifier()
                    .frame(width: 1, height: 1)
                    .allowsHitTesting(false)

                // Layer 1: Exact 4:3 Dual DS Screens + Pixel-Accurate Stylus Touch on Bottom Screen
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

                // Layer 2: Full-Screen Native UIKit Multi-Touch Gamepad (passes non-button touches to DS Bottom Screen!)
                TouchControllerOverlay(
                    geometry: consoleGeo,
                    skin: layoutStore.skin,
                    buttonOpacity: activeCfg.buttonOpacity,
                    hapticsEnabled: layoutStore.hapticsEnabled,
                    hapticStrength: layoutStore.hapticStrength,
                    isEditingLayout: isLiveDraggingLayout,
                    onMaskChanged: { newMask in
                        appState.bridge.setButtonMask(newMask)
                    },
                    onDragElement: { element, dx, dy in
                        layoutStore.nudgeElement(element, dx: dx, dy: dy, isLandscape: isLandscape)
                    }
                )
                .ignoresSafeArea()

                // Layer 3: Floating Glass Top Bar (or Live Drag Toolbar)
                VStack(spacing: 8) {
                    if isLiveDraggingLayout {
                        liveDragBanner(isLandscape: isLandscape)
                    } else {
                        floatingTopBar(isLandscape: isLandscape)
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
                            .overlay(Capsule().strokeBorder(layoutStore.skin.accent.opacity(0.5), lineWidth: 1))
                            .padding(.bottom, isLandscape ? 16 : 210)
                    }
                }
                .padding(.top, max(safeInsets.top, 4))
                .padding(.horizontal, max(safeInsets.left, safeInsets.right, 10))
                .ignoresSafeArea(edges: [.top, .horizontal])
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
            .confirmationDialog("Menu Giả lập", isPresented: $showMenuSheet) {
                Button("Chỉnh Màn Hình & Nút Bấm") {
                    showLayoutEditor = true
                }
                Button("Kéo-thả trực tiếp vị trí Màn & Nút") {
                    isLiveDraggingLayout = true
                }
                Button("Phòng Co-op 2 Máy (Host / Join)") {
                    showCoopLobby = true
                }
                if appState.hudStatus.connected {
                    Button("Gửi lời mời Co-op Battle 3+3") {
                        appState.bridge.sendBattleInvite(kind: 2, trainerOrSpeciesId: 1)
                        showToast("Đã gửi lời mời Co-op Battle 3+3 tới \(appState.hudStatus.partnerName)!")
                    }
                }
                Button("Lưu Save State (Ô 1)") {
                    performSaveState()
                }
                Button("Tải Save State (Ô 1)") {
                    performLoadState()
                }
                Button("Ghi file Save (.sav) ngay") {
                    _ = appState.bridge.flushBatterySave()
                    showToast("Đã đồng bộ file save .sav xuống máy.")
                }
                Button("Thoát ra màn hình chính", role: .destructive) {
                    appState.stopGame()
                }
                Button("Đóng", role: .cancel) {}
            }
        }
        .defersSystemGestures(on: .all)
        .persistentSystemOverlays(.hidden)
        .statusBarHidden(true)
    }

    private func floatingTopBar(isLandscape: Bool) -> some View {
        HStack(spacing: 6) {
            Button {
                showMenuSheet = true
            } label: {
                Image(systemName: "line.3.horizontal")
                    .font(.system(size: isLandscape ? 12 : 14, weight: .bold))
                    .foregroundStyle(.white)
                    .frame(width: isLandscape ? 30 : 34, height: isLandscape ? 30 : 34)
                    .background(Color.black.opacity(0.45), in: Circle())
                    .overlay(Circle().strokeBorder(Color.white.opacity(0.18), lineWidth: 1))
            }

            Button {
                showLayoutEditor = true
            } label: {
                HStack(spacing: 4) {
                    Image(systemName: "slider.horizontal.3")
                        .font(.system(size: isLandscape ? 11 : 12, weight: .bold))
                    if !isLandscape {
                        Text("Bố cục")
                            .font(.caption2.bold())
                    }
                }
                .foregroundStyle(layoutStore.skin.accent)
                .padding(.horizontal, isLandscape ? 8 : 10)
                .frame(height: isLandscape ? 30 : 34)
                .background(Color.black.opacity(0.45), in: Capsule())
                .overlay(Capsule().strokeBorder(layoutStore.skin.accent.opacity(0.35), lineWidth: 1))
            }

            Button {
                showCoopLobby = true
            } label: {
                HStack(spacing: 5) {
                    Circle()
                        .fill(appState.hudStatus.aiFailoverActive ? Color.yellow : (appState.hudStatus.connected ? Color.green : (appState.hudStatus.isHost ? Color.orange : Color.gray)))
                        .frame(width: 7, height: 7)
                    Text(coopStatusTitle)
                        .font(.caption2.bold())
                        .lineLimit(1)
                }
                .foregroundStyle(.white)
                .padding(.horizontal, 10)
                .frame(height: isLandscape ? 30 : 34)
                .background(Color.black.opacity(0.45), in: Capsule())
                .overlay(Capsule().strokeBorder(Color.white.opacity(0.16), lineWidth: 1))
            }

            Spacer(minLength: 4)

            Button {
                fastForwardActive.toggle()
                let mult = fastForwardActive ? max(2, appState.fastForwardMultiplier) : 1
                appState.bridge.setFastForwardMultiplier(mult)
                showToast(fastForwardActive ? "Tăng tốc \(mult)x đang bật" : "Đã về tốc độ chuẩn 1x")
            } label: {
                HStack(spacing: 3) {
                    Image(systemName: "forward.fill")
                        .font(.system(size: 10, weight: .bold))
                    Text(fastForwardActive ? "\(max(2, appState.fastForwardMultiplier))x" : "FF")
                        .font(.caption2.monospaced().bold())
                }
                .foregroundStyle(fastForwardActive ? .black : .white)
                .padding(.horizontal, 9)
                .frame(height: isLandscape ? 30 : 34)
                .background(fastForwardActive ? Color.orange : Color.black.opacity(0.45), in: Capsule())
                .overlay(Capsule().strokeBorder(fastForwardActive ? Color.orange : Color.white.opacity(0.16), lineWidth: 1))
            }

            Text("Lv.\(appState.hudStatus.effectiveBattleCap > 0 ? appState.hudStatus.effectiveBattleCap : appState.hudStatus.personalLevelCap)")
                .font(.caption2.monospaced().bold())
                .foregroundStyle(layoutStore.skin.accent)
                .padding(.horizontal, 8)
                .frame(height: isLandscape ? 30 : 34)
                .background(Color.black.opacity(0.45), in: Capsule())
                .overlay(Capsule().strokeBorder(layoutStore.skin.accent.opacity(0.32), lineWidth: 1))
        }
    }

    private func liveDragBanner(isLandscape: Bool) -> some View {
        HStack(spacing: 8) {
            Image(systemName: "hand.draw.fill")
                .foregroundStyle(.yellow)
            Text("Kéo trực tiếp Màn hình & Nút (\(isLandscape ? "Ngang" : "Dọc"))")
                .font(.caption.bold())
                .foregroundStyle(.white)
                .lineLimit(1)
            Spacer()
            Button("Đặt lại") {
                layoutStore.resetOrientation(isLandscape: isLandscape)
            }
            .font(.caption2.bold())
            .padding(.horizontal, 10)
            .padding(.vertical, 6)
            .background(Color.white.opacity(0.16), in: Capsule())
            .foregroundStyle(.white)

            Button("Thanh trượt") {
                isLiveDraggingLayout = false
                showLayoutEditor = true
            }
            .font(.caption2.bold())
            .padding(.horizontal, 10)
            .padding(.vertical, 6)
            .background(layoutStore.skin.accent.opacity(0.28), in: Capsule())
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
        .background(Color.black.opacity(0.82), in: Capsule())
        .overlay(Capsule().strokeBorder(Color.yellow.opacity(0.65), lineWidth: 1.2))
    }

    private var coopStatusTitle: String {
        if appState.hudStatus.aiFailoverActive {
            return "AI Partner (3+3)"
        } else if appState.hudStatus.connected && appState.hudStatus.standbyHostInBattle {
            return "Chờ Host xong trận"
        } else if appState.hudStatus.connected {
            let partnerChar = appState.hudStatus.partnerTrainerGender == 1 ? "Rosa" : "Nate"
            return "\(appState.hudStatus.partnerName) (\(partnerChar)) · \(appState.hudStatus.rttMs)ms"
        } else if appState.hudStatus.isHost {
            return "Host \(appState.hudStatus.roomCode)"
        } else {
            return "Co-op"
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

    private func performSaveState() {
        let stateURL = appState.documentsDirectory.appendingPathComponent("legend_slot1.mln")
        if let err = appState.bridge.saveState(toPath: stateURL.path) {
            showToast(err)
        } else {
            showToast("Đã lưu trạng thái vào Ô 1.")
        }
    }

    private func performLoadState() {
        let stateURL = appState.documentsDirectory.appendingPathComponent("legend_slot1.mln")
        if let err = appState.bridge.loadState(fromPath: stateURL.path) {
            showToast(err)
        } else {
            showToast("Đã tải trạng thái từ Ô 1.")
        }
    }

    private func showToast(_ text: String) {
        toastMessage = text
        DispatchQueue.main.asyncAfter(deadline: .now() + 2.4) {
            if toastMessage == text {
                toastMessage = nil
            }
        }
    }
}
