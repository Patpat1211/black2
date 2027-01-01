import SwiftUI
import UIKit

enum ConsoleSkinTheme: Int, CaseIterable, Codable, Identifiable {
    case obsidianCyber = 0
    case kyuremIce = 1
    case reshiramCrimson = 2
    case retroEmerald = 3

    var id: Int { rawValue }

    var displayName: String {
        switch self {
        case .obsidianCyber: return "Unova Obsidian"
        case .kyuremIce: return "Kyurem Ice"
        case .reshiramCrimson: return "Reshiram Gold"
        case .retroEmerald: return "Emerald Mint"
        }
    }

    var shortName: String {
        switch self {
        case .obsidianCyber: return "Obsidian"
        case .kyuremIce: return "Kyurem"
        case .reshiramCrimson: return "Reshiram"
        case .retroEmerald: return "Mint"
        }
    }

    var accent: Color {
        switch self {
        case .obsidianCyber: return Color(red: 0.20, green: 0.85, blue: 1.00)
        case .kyuremIce: return Color(red: 0.45, green: 0.88, blue: 1.00)
        case .reshiramCrimson: return Color(red: 1.00, green: 0.62, blue: 0.22)
        case .retroEmerald: return Color(red: 0.22, green: 0.92, blue: 0.68)
        }
    }

    var secondaryAccent: Color {
        switch self {
        case .obsidianCyber: return Color(red: 0.56, green: 0.36, blue: 1.00)
        case .kyuremIce: return Color(red: 0.24, green: 0.46, blue: 0.98)
        case .reshiramCrimson: return Color(red: 0.95, green: 0.26, blue: 0.38)
        case .retroEmerald: return Color(red: 0.16, green: 0.68, blue: 0.96)
        }
    }

    var accentUIColor: UIColor {
        switch self {
        case .obsidianCyber: return UIColor(red: 0.20, green: 0.85, blue: 1.00, alpha: 1)
        case .kyuremIce: return UIColor(red: 0.45, green: 0.88, blue: 1.00, alpha: 1)
        case .reshiramCrimson: return UIColor(red: 1.00, green: 0.62, blue: 0.22, alpha: 1)
        case .retroEmerald: return UIColor(red: 0.22, green: 0.92, blue: 0.68, alpha: 1)
        }
    }

    var bgTop: Color {
        switch self {
        case .obsidianCyber: return Color(red: 0.04, green: 0.06, blue: 0.11)
        case .kyuremIce: return Color(red: 0.03, green: 0.08, blue: 0.15)
        case .reshiramCrimson: return Color(red: 0.10, green: 0.05, blue: 0.08)
        case .retroEmerald: return Color(red: 0.03, green: 0.09, blue: 0.09)
        }
    }

    var bgBottom: Color {
        switch self {
        case .obsidianCyber: return Color(red: 0.07, green: 0.09, blue: 0.17)
        case .kyuremIce: return Color(red: 0.05, green: 0.13, blue: 0.22)
        case .reshiramCrimson: return Color(red: 0.16, green: 0.08, blue: 0.10)
        case .retroEmerald: return Color(red: 0.05, green: 0.14, blue: 0.13)
        }
    }

    var padFillUIColor: UIColor {
        switch self {
        case .obsidianCyber: return UIColor(red: 0.11, green: 0.13, blue: 0.20, alpha: 1)
        case .kyuremIce: return UIColor(red: 0.10, green: 0.18, blue: 0.28, alpha: 1)
        case .reshiramCrimson: return UIColor(red: 0.18, green: 0.11, blue: 0.14, alpha: 1)
        case .retroEmerald: return UIColor(red: 0.09, green: 0.17, blue: 0.16, alpha: 1)
        }
    }

    var padStrokeUIColor: UIColor {
        switch self {
        case .obsidianCyber: return UIColor(white: 1.0, alpha: 0.22)
        case .kyuremIce: return UIColor(red: 0.62, green: 0.90, blue: 1.0, alpha: 0.34)
        case .reshiramCrimson: return UIColor(red: 1.0, green: 0.72, blue: 0.42, alpha: 0.32)
        case .retroEmerald: return UIColor(red: 0.45, green: 0.96, blue: 0.76, alpha: 0.30)
        }
    }
}

struct LegendBackdropView: View {
    let skin: ConsoleSkinTheme

    var body: some View {
        ZStack {
            LinearGradient(
                colors: [skin.bgTop, skin.bgBottom],
                startPoint: .topLeading,
                endPoint: .bottomTrailing
            )
            .ignoresSafeArea()

            Circle()
                .fill(skin.accent.opacity(0.18))
                .frame(width: 340, height: 340)
                .blur(radius: 90)
                .offset(x: -130, y: -220)

            Circle()
                .fill(skin.secondaryAccent.opacity(0.16))
                .frame(width: 320, height: 320)
                .blur(radius: 100)
                .offset(x: 150, y: 240)
        }
    }
}

struct LegendGlassCard<Content: View>: View {
    let skin: ConsoleSkinTheme
    var cornerRadius: CGFloat = 22
    var padding: CGFloat = 16
    @ViewBuilder let content: Content

    var body: some View {
        content
            .padding(padding)
            .background(
                RoundedRectangle(cornerRadius: cornerRadius, style: .continuous)
                    .fill(Color.white.opacity(0.065))
                    .overlay(
                        RoundedRectangle(cornerRadius: cornerRadius, style: .continuous)
                            .strokeBorder(
                                LinearGradient(
                                    colors: [Color.white.opacity(0.18), skin.accent.opacity(0.18), Color.white.opacity(0.04)],
                                    startPoint: .topLeading,
                                    endPoint: .bottomTrailing
                                ),
                                lineWidth: 1
                            )
                    )
            )
    }
}

struct LegendCartridgeBadgeView: View {
    let skin: ConsoleSkinTheme
    let title: String
    let gameCode: String
    let hasRom: Bool

    var body: some View {
        ZStack {
            // Nintendo DS Cartridge silhouette with subtle angled notch
            RoundedRectangle(cornerRadius: 14, style: .continuous)
                .fill(
                    LinearGradient(
                        colors: [Color(red: 0.14, green: 0.16, blue: 0.24), Color(red: 0.08, green: 0.09, blue: 0.15)],
                        startPoint: .topLeading,
                        endPoint: .bottomTrailing
                    )
                )
                .overlay(
                    RoundedRectangle(cornerRadius: 14, style: .continuous)
                        .strokeBorder(skin.accent.opacity(hasRom ? 0.55 : 0.22), lineWidth: 1.4)
                )
                .shadow(color: skin.accent.opacity(hasRom ? 0.24 : 0.0), radius: 14, y: 6)

            VStack(spacing: 6) {
                HStack(spacing: 3) {
                    Capsule().fill(Color.white.opacity(0.18)).frame(width: 24, height: 3)
                    Capsule().fill(skin.accent.opacity(0.75)).frame(width: 10, height: 3)
                }
                .padding(.top, 6)

                // Cartridge Sticker Artwork
                ZStack {
                    RoundedRectangle(cornerRadius: 8, style: .continuous)
                        .fill(
                            LinearGradient(
                                colors: [skin.accent.opacity(0.85), skin.secondaryAccent.opacity(0.90)],
                                startPoint: .topLeading,
                                endPoint: .bottomTrailing
                            )
                        )
                    VStack(spacing: 2) {
                        Image(systemName: hasRom ? "bolt.shield.fill" : "opticaldisc")
                            .font(.system(size: 20, weight: .bold))
                            .foregroundStyle(.white)
                        Text("BLACK 2")
                            .font(.system(size: 10, weight: .black, design: .rounded))
                            .foregroundStyle(.white)
                        Text(hasRom ? gameCode : "NDS")
                            .font(.system(size: 8, weight: .bold, design: .monospaced))
                            .foregroundStyle(.white.opacity(0.85))
                    }
                }
                .frame(width: 58, height: 54)

                Text(hasRom ? "TWL" : "EMPTY")
                    .font(.system(size: 7, weight: .bold, design: .monospaced))
                    .foregroundStyle(.white.opacity(0.45))
                    .padding(.bottom, 4)
            }
        }
        .frame(width: 74, height: 86)
    }
}
