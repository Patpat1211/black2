import SwiftUI
import UIKit

/// DS-styled in-game action dialog triggered when walking up to Partner (`Nate`/`Rosa`)
/// on the real Nintendo DS Overworld and pressing `A` (or tapping the Partner status pill).
struct PartnerActionDialogView: View {
    let partnerName: String
    let partnerGender: UInt8
    let sameMap: Bool
    let autoInviteEnabled: Bool
    let accent: Color
    let onAskTrade: () -> Void
    let onAskPvpBattle: () -> Void
    let onToggleAutoCoopBattle: () -> Void
    let onDismiss: () -> Void

    var body: some View {
        VStack(spacing: 14) {
            HStack(spacing: 10) {
                Image(systemName: "person.2.fill")
                    .font(.title3.bold())
                    .foregroundStyle(accent)
                    .frame(width: 40, height: 40)
                    .background(accent.opacity(0.18), in: RoundedRectangle(cornerRadius: 12, style: .continuous))
                VStack(alignment: .leading, spacing: 2) {
                    Text("Tương tác với \(partnerName)")
                        .font(.headline.bold())
                        .foregroundStyle(.white)
                    Text("\(partnerGender == 1 ? "Rosa" : "Nate") · \(sameMap ? "Đang đứng chung bản đồ với bạn" : "Đang ở bản đồ khác")")
                        .font(.caption)
                        .foregroundStyle(.white.opacity(0.72))
                }
                Spacer()
                Button {
                    onDismiss()
                } label: {
                    Image(systemName: "xmark.circle.fill")
                        .font(.title3)
                        .foregroundStyle(.white.opacity(0.65))
                }
            }

            VStack(spacing: 10) {
                actionRow(
                    icon: "arrow.left.arrow.right.circle.fill",
                    title: "Hỏi Giao Dịch Pokémon (Trade)",
                    subtitle: "Đổi Pokémon thật trực tiếp từ đội hình RAM DS + cập nhật Pokédex",
                    tint: .mint,
                    action: onAskTrade
                )
                actionRow(
                    icon: "bolt.shield.fill",
                    title: "Thách Đấu PvP Trực Tiếp",
                    subtitle: "So tài đội hình thật của 2 máy qua kết nối P2P không trễ",
                    tint: .orange,
                    action: onAskPvpBattle
                )
                actionRow(
                    icon: autoInviteEnabled ? "flame.fill" : "flame",
                    title: autoInviteEnabled ? "Tự Mời Co-op 2v2: ĐANG BẬT" : "Tự Mời Co-op 2v2: ĐANG TẮT",
                    subtitle: autoInviteEnabled
                        ? "Gặp Quái Wild / NPC / Gym / E4 sẽ tự mời đồng đội đánh 3+3 cùng bạn"
                        : "Chạm để bật tự động mời đồng đội khi bạn gặp trận đấu",
                    tint: autoInviteEnabled ? .indigo : .gray,
                    action: onToggleAutoCoopBattle
                )
            }
        }
        .padding(16)
        .background(Color(red: 0.08, green: 0.10, blue: 0.16).opacity(0.96), in: RoundedRectangle(cornerRadius: 22, style: .continuous))
        .overlay(RoundedRectangle(cornerRadius: 22, style: .continuous).strokeBorder(accent.opacity(0.55), lineWidth: 1.4))
        .shadow(color: .black.opacity(0.65), radius: 20, y: 8)
    }

    private func actionRow(icon: String, title: String, subtitle: String, tint: Color, action: @escaping () -> Void) -> some View {
        Button(action: action) {
            HStack(spacing: 12) {
                Image(systemName: icon)
                    .font(.title3.bold())
                    .foregroundStyle(tint)
                    .frame(width: 36, height: 36)
                    .background(tint.opacity(0.18), in: RoundedRectangle(cornerRadius: 10, style: .continuous))
                VStack(alignment: .leading, spacing: 2) {
                    Text(title)
                        .font(.subheadline.bold())
                        .foregroundStyle(.white)
                    Text(subtitle)
                        .font(.caption2)
                        .foregroundStyle(.white.opacity(0.68))
                        .lineLimit(2)
                }
                Spacer()
                Image(systemName: "chevron.right")
                    .font(.caption.bold())
                    .foregroundStyle(.white.opacity(0.45))
            }
            .padding(12)
            .background(Color.white.opacity(0.07), in: RoundedRectangle(cornerRadius: 14, style: .continuous))
            .overlay(RoundedRectangle(cornerRadius: 14, style: .continuous).strokeBorder(tint.opacity(0.32), lineWidth: 1))
        }
        .buttonStyle(.plain)
    }
}

/// Prominent incoming Trade / Battle request banner shown immediately with haptics on the receiver's phone.
struct IncomingCoopRequestBanner: View {
    let partnerName: String
    let requestKind: UInt8 // 1=Trade, 2=PvP Battle, 3=Co-op 3+3 Battle
    let onAccept: () -> Void
    let onDecline: () -> Void

    private var titleText: String {
        switch requestKind {
        case 1: return "\(partnerName) hỏi Giao Dịch (Trade Pokémon)!"
        case 2: return "\(partnerName) thách đấu PvP với bạn!"
        default: return "\(partnerName) mời đánh Co-op 3+3!"
        }
    }

    private var subtitleText: String {
        switch requestKind {
        case 1: return "Mở màn hình chọn Pokémon trong đội hình hiện tại để trao đổi trực tiếp"
        case 2: return "Đồng bộ đội hình thật 2 máy vào trận PvP"
        default: return "Chạm Đồng ý để vào Multi-Battle 2v2 cùng đồng đội"
        }
    }

    private var tintColor: Color {
        switch requestKind {
        case 1: return .teal
        case 2: return .orange
        default: return .indigo
        }
    }

    var body: some View {
        VStack(alignment: .leading, spacing: 10) {
            HStack(spacing: 10) {
                Image(systemName: requestKind == 1 ? "arrow.left.arrow.right.circle.fill" : "bolt.fill")
                    .font(.title3.bold())
                    .foregroundStyle(.white)
                VStack(alignment: .leading, spacing: 2) {
                    Text(titleText)
                        .font(.subheadline.bold())
                        .foregroundStyle(.white)
                    Text(subtitleText)
                        .font(.caption2)
                        .foregroundStyle(.white.opacity(0.86))
                }
                Spacer()
            }
            HStack(spacing: 10) {
                Button(action: onDecline) {
                    Text("Từ chối")
                        .font(.caption.bold())
                        .foregroundStyle(.white)
                        .frame(maxWidth: .infinity)
                        .padding(.vertical, 9)
                        .background(Color.black.opacity(0.35), in: RoundedRectangle(cornerRadius: 12, style: .continuous))
                }
                .buttonStyle(.plain)

                Button(action: onAccept) {
                    Text("Đồng ý ngay")
                        .font(.caption.bold())
                        .foregroundStyle(.black)
                        .frame(maxWidth: .infinity)
                        .padding(.vertical, 9)
                        .background(Color.white, in: RoundedRectangle(cornerRadius: 12, style: .continuous))
                }
                .buttonStyle(.plain)
            }
        }
        .padding(13)
        .background(tintColor.opacity(0.95), in: RoundedRectangle(cornerRadius: 16, style: .continuous))
        .overlay(RoundedRectangle(cornerRadius: 16, style: .continuous).strokeBorder(Color.white.opacity(0.35), lineWidth: 1))
        .shadow(color: .black.opacity(0.55), radius: 14, y: 6)
    }
}

/// Real-time 6-slot Gen 5 Party Trade sheet reading live decrypted Pokémon directly from DS MainRAM!
struct CoopLiveTradeSheetView: View {
    @EnvironmentObject var appState: LegendAppState
    @EnvironmentObject var layoutStore: EmulatorLayoutStore
    @State private var localParty: [LegendPartyMonObjC] = []
    @State private var selectedIndex: Int = -1
    @State private var isConfirmed: Bool = false

    private let refreshTimer = Timer.publish(every: 0.25, on: .main, in: .common).autoconnect()

    var body: some View {
        NavigationStack {
            ZStack {
                LegendBackdropView(skin: layoutStore.skin)

                ScrollView {
                    VStack(spacing: 14) {
                        // Partner's live offered Pokémon card
                        LegendGlassCard(skin: layoutStore.skin) {
                            VStack(alignment: .leading, spacing: 8) {
                                HStack {
                                    Label("\(appState.hudStatus.partnerName) đưa ra:", systemImage: "arrow.down.circle.fill")
                                        .font(.caption.bold())
                                        .foregroundStyle(.mint)
                                    Spacer()
                                    Text(appState.hudStatus.partnerTradeConfirmed ? "ĐÃ KHÓA ✓" : "Đang chọn...")
                                        .font(.caption2.bold())
                                        .foregroundStyle(appState.hudStatus.partnerTradeConfirmed ? .green : .yellow)
                                        .padding(.horizontal, 8)
                                        .padding(.vertical, 3)
                                        .background(Color.white.opacity(0.10), in: Capsule())
                                }

                                if let offer = appState.hudStatus.partnerTradeOffer {
                                    monCardRow(mon: offer, highlight: appState.hudStatus.partnerTradeConfirmed ? .green : .mint)
                                } else {
                                    Text("Chờ \(appState.hudStatus.partnerName) chọn 1 Pokémon trong đội hình...")
                                        .font(.caption)
                                        .foregroundStyle(.white.opacity(0.65))
                                        .padding(.vertical, 8)
                                }
                            }
                        }

                        // Local player's real live DS Party
                        LegendGlassCard(skin: layoutStore.skin) {
                            VStack(alignment: .leading, spacing: 10) {
                                HStack {
                                    Text("Đội hình hiện tại trong máy bạn (\(localParty.count) Pokémon)")
                                        .font(.subheadline.bold())
                                    Spacer()
                                    if selectedIndex >= 0 {
                                        Text("Ô #\(selectedIndex + 1)")
                                            .font(.caption.monospaced().bold())
                                            .foregroundStyle(layoutStore.skin.accent)
                                    }
                                }

                                if localParty.isEmpty {
                                    Text("Đang đọc đội hình từ RAM Nintendo DS... Hãy đứng ngoài bản đồ (Overworld).")
                                        .font(.caption)
                                        .foregroundStyle(.white.opacity(0.65))
                                } else {
                                    ForEach(Array(localParty.enumerated()), id: \.offset) { idx, mon in
                                        let sel = (selectedIndex == idx)
                                        Button {
                                            selectedIndex = idx
                                            isConfirmed = false
                                            appState.bridge.selectTradeSlot(Int32(idx), confirmed: false)
                                            appState.refreshCoopHud()
                                        } label: {
                                            monCardRow(mon: mon, highlight: sel ? layoutStore.skin.accent : .clear)
                                        }
                                        .buttonStyle(.plain)
                                    }
                                }
                            }
                        }

                        // Confirm / Cancel actions
                        HStack(spacing: 10) {
                            Button {
                                appState.bridge.cancelActiveTrade()
                                appState.refreshCoopHud()
                            } label: {
                                Text("Hủy Trade")
                                    .font(.subheadline.bold())
                                    .foregroundStyle(.red)
                                    .frame(maxWidth: .infinity)
                                    .padding(.vertical, 13)
                                    .background(Color.red.opacity(0.16), in: RoundedRectangle(cornerRadius: 14, style: .continuous))
                            }
                            .buttonStyle(.plain)

                            Button {
                                guard selectedIndex >= 0 else { return }
                                isConfirmed.toggle()
                                appState.bridge.selectTradeSlot(Int32(selectedIndex), confirmed: isConfirmed)
                                appState.refreshCoopHud()
                            } label: {
                                Text(isConfirmed ? "Đã xác nhận ✓ (Chờ đối phương)" : "Xác nhận đổi Pokémon")
                                    .font(.subheadline.bold())
                                    .foregroundStyle(.black)
                                    .frame(maxWidth: .infinity)
                                    .padding(.vertical, 13)
                                    .background(
                                        (selectedIndex >= 0 ? (isConfirmed ? Color.green : layoutStore.skin.accent) : Color.gray.opacity(0.5)),
                                        in: RoundedRectangle(cornerRadius: 14, style: .continuous)
                                    )
                            }
                            .buttonStyle(.plain)
                            .disabled(selectedIndex < 0)
                        }
                    }
                    .padding()
                }
            }
            .navigationTitle("Giao Dịch Pokémon Trực Tiếp")
            .navigationBarTitleDisplayMode(.inline)
            .onAppear {
                reloadParty()
            }
            .onReceive(refreshTimer) { _ in
                reloadParty()
            }
        }
    }

    private func reloadParty() {
        appState.refreshCoopHud()
        localParty = appState.bridge.localLiveParty()
    }

    private func monCardRow(mon: LegendPartyMonObjC, highlight: Color) -> some View {
        let displayName = mon.nickname.isEmpty ? "Pokémon #\(mon.species)" : mon.nickname
        return HStack(spacing: 10) {
            Text("#\(mon.species)")
                .font(.caption.monospaced().bold())
                .foregroundStyle(.white)
                .frame(width: 44, height: 36)
                .background(Color.white.opacity(0.12), in: RoundedRectangle(cornerRadius: 10, style: .continuous))

            VStack(alignment: .leading, spacing: 2) {
                HStack(spacing: 6) {
                    Text(displayName)
                        .font(.subheadline.bold())
                        .foregroundStyle(.white)
                    Text("Lv.\(mon.level)")
                        .font(.caption.monospaced().bold())
                        .foregroundStyle(.yellow)
                }
                Text("HP \(mon.currentHp)/\(mon.maxHp) · OT: \(mon.otName.isEmpty ? "—" : mon.otName)")
                    .font(.caption2)
                    .foregroundStyle(.white.opacity(0.68))
            }
            Spacer()
            if highlight != .clear {
                Image(systemName: "checkmark.circle.fill")
                    .foregroundStyle(highlight)
            }
        }
        .padding(10)
        .background(Color.white.opacity(highlight == .clear ? 0.05 : 0.12), in: RoundedRectangle(cornerRadius: 12, style: .continuous))
        .overlay(RoundedRectangle(cornerRadius: 12, style: .continuous).strokeBorder(highlight == .clear ? Color.white.opacity(0.08) : highlight, lineWidth: 1.3))
    }
}
