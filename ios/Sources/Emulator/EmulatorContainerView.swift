import SwiftUI
import UIKit

struct EmulatorContainerView: View {
    @EnvironmentObject var appState: LegendAppState
    @State private var showCoopLobby = false
    @State private var showMenuSheet = false
    @State private var buttonMask: UInt32 = 0
    @State private var fastForwardActive = false
    @State private var toastMessage: String?

    var body: some View {
        ZStack {
            Color.black.ignoresSafeArea()

            VStack(spacing: 4) {
                topStatusBar

                DualScreenRendererRepresentable(
                    bridge: appState.bridge,
                    onFrameTick: {
                        appState.refreshCoopHud()
                    }
                )
                .frame(maxWidth: .infinity, maxHeight: .infinity)

                TouchControllerOverlay(
                    onMaskChanged: { newMask in
                        buttonMask = newMask
                        appState.bridge.setButtonMask(newMask)
                    },
                    onToggleFastForward: {
                        fastForwardActive.toggle()
                        appState.bridge.setFastForwardMultiplier(fastForwardActive ? max(2, appState.fastForwardMultiplier) : 1)
                    },
                    fastForwardActive: fastForwardActive
                )
                .frame(height: 185)
            }

            if appState.hudStatus.pendingBattleInvite {
                VStack {
                    battleInviteBanner
                    Spacer()
                }
                .padding(.top, 52)
                .padding(.horizontal)
            }

            if let msg = toastMessage {
                VStack {
                    Spacer()
                    Text(msg)
                        .font(.caption.bold())
                        .padding(.horizontal, 14)
                        .padding(.vertical, 8)
                        .background(.ultraThinMaterial, in: Capsule())
                        .padding(.bottom, 200)
                }
            }
        }
        .sheet(isPresented: $showCoopLobby) {
            CoopLobbyView()
                .environmentObject(appState)
        }
        .confirmationDialog("Menu Giả lập", isPresented: $showMenuSheet) {
            Button("Phòng Co-op (Host / Join)") {
                showCoopLobby = true
            }
            if appState.hudStatus.connected {
                Button("Gửi lời mời Co-op Battle (Test 2 máy)") {
                    appState.bridge.sendBattleInvite(kind: 2, trainerOrSpeciesId: 1)
                    showToast("Đã gửi lời mời Co-op Battle tới \(appState.hudStatus.partnerName)!")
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

    private var topStatusBar: some View {
        HStack(spacing: 8) {
            Button {
                showMenuSheet = true
            } label: {
                Image(systemName: "line.3.horizontal")
                    .padding(8)
                    .background(Color.white.opacity(0.12), in: Circle())
            }

            Button {
                showCoopLobby = true
            } label: {
                HStack(spacing: 6) {
                    Circle()
                        .fill(appState.hudStatus.aiFailoverActive ? Color.yellow : (appState.hudStatus.connected ? Color.green : (appState.hudStatus.isHost ? Color.orange : Color.gray)))
                        .frame(width: 8, height: 8)
                    if appState.hudStatus.aiFailoverActive {
                        Text("AI Partner (3+3) · Chờ kết nối lại")
                            .font(.caption2.bold())
                    } else if appState.hudStatus.connected && appState.hudStatus.standbyHostInBattle {
                        Text("Đang chờ Host xong trận...")
                            .font(.caption2.bold())
                    } else if appState.hudStatus.connected {
                        let partnerChar = appState.hudStatus.partnerTrainerGender == 1 ? "Rosa" : "Nate"
                        Text("\(appState.hudStatus.partnerName) (\(partnerChar)) [\(appState.hudStatus.partnerPlatformName)] · \(appState.hudStatus.rttMs)ms")
                            .font(.caption2.bold())
                    } else if appState.hudStatus.isHost {
                        Text("Host \(appState.hudStatus.roomCode) · Đang chờ...")
                            .font(.caption2.bold())
                    } else {
                        Text("Co-op: Ngoại tuyến")
                            .font(.caption2)
                    }
                }
                .padding(.horizontal, 10)
                .padding(.vertical, 6)
                .background(Color.white.opacity(0.10), in: Capsule())
            }

            Spacer()

            if appState.hudStatus.guestAheadShieldActive {
                Label("Khiên Save", systemImage: "shield.lefthalf.filled")
                    .font(.caption2.bold())
                    .foregroundStyle(.mint)
            }

            Text("Cap Lv.\(appState.hudStatus.effectiveBattleCap > 0 ? appState.hudStatus.effectiveBattleCap : appState.hudStatus.personalLevelCap)")
                .font(.caption2.monospaced().bold())
                .foregroundStyle(.cyan)
                .padding(.horizontal, 8)
                .padding(.vertical, 4)
                .background(Color.cyan.opacity(0.15), in: Capsule())
        }
        .padding(.horizontal, 12)
        .padding(.top, 4)
    }

    private var battleInviteBanner: some View {
        HStack {
            VStack(alignment: .leading, spacing: 2) {
                Text("\(appState.hudStatus.partnerName) đang vào trận!")
                    .font(.subheadline.bold())
                Text("Chạm để tham gia Multi Battle Co-op cùng đồng đội")
                    .font(.caption2)
                    .foregroundStyle(.white.opacity(0.85))
            }
            Spacer()
            Button("Vào đánh cùng!") {
                appState.bridge.acceptPendingBattleInvite()
                appState.refreshCoopHud()
            }
            .buttonStyle(.borderedProminent)
            .tint(.orange)
        }
        .padding(12)
        .background(Color.indigo.opacity(0.92), in: RoundedRectangle(cornerRadius: 14))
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
        DispatchQueue.main.asyncAfter(deadline: .now() + 2.5) {
            if toastMessage == text {
                toastMessage = nil
            }
        }
    }
}
