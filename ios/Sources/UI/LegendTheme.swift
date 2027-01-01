import SwiftUI
import UIKit

/// 5 distinct selectable controller button styles inspired by Delta, DSi hardware, New 3DS SNES, melonDS & Folium.
enum ControllerButtonStyle: Int, CaseIterable, Codable, Identifiable {
    case dsiMatte3D = 0       // Chuẩn Nintendo DSi / Delta nhám 3D liền khối
    case melonAuthentic = 1   // Template nút gốc melonDS (trích xuất trực tiếp từ melonDS)
    case snesColor3D = 2      // 4 nút màu đặc 3D nổi bật (New 3DS / Super Famicom)
    case frostedGlass = 3     // Kính mờ tối giản không vỏ nền (Folium style)
    case cyberNeon = 4        // Nút đen OLED viền phát sáng hiện đại

    var id: Int { rawValue }

    var displayName: String {
        switch self {
        case .dsiMatte3D: return "DSi Matte 3D"
        case .melonAuthentic: return "melonDS Gốc"
        case .snesColor3D: return "3DS / SNES 4 Màu"
        case .frostedGlass: return "Kính Mờ Folium"
        case .cyberNeon: return "OLED Neon"
        }
    }

    var shortName: String {
        switch self {
        case .dsiMatte3D: return "DSi 3D"
        case .melonAuthentic: return "melonDS"
        case .snesColor3D: return "4 Màu"
        case .frostedGlass: return "Kính mờ"
        case .cyberNeon: return "Neon"
        }
    }

    var iconName: String {
        switch self {
        case .dsiMatte3D: return "dpad.fill"
        case .melonAuthentic: return "gamecontroller.fill"
        case .snesColor3D: return "circle.grid.cross.fill"
        case .frostedGlass: return "sparkles.rectangle.stack"
        case .cyberNeon: return "bolt.circle.fill"
        }
    }

    var drawsConsoleShellFaceplate: Bool {
        switch self {
        case .dsiMatte3D, .snesColor3D:
            return true
        case .melonAuthentic, .frostedGlass, .cyberNeon:
            return false
        }
    }
}

/// 6 selectable UI & Handheld Shell themes transforming both the Home Page and the In-Game Console Faceplate!
enum ConsoleSkinTheme: Int, CaseIterable, Codable, Identifiable {
    case blackKyurem = 0
    case deltaIndigo = 1
    case dsLiteWhite = 2
    case dsiCharcoal = 3
    case zekromStorm = 4
    case atomicEmerald = 5

    var id: Int { rawValue }

    var displayName: String {
        switch self {
        case .blackKyurem: return "Black Kyurem"
        case .deltaIndigo: return "Delta Purple"
        case .dsLiteWhite: return "DS Lite Trắng"
        case .dsiCharcoal: return "DSi Đen Nhám"
        case .zekromStorm: return "Zekrom Storm"
        case .atomicEmerald: return "Atomic Emerald"
        }
    }

    var shortName: String {
        switch self {
        case .blackKyurem: return "Kyurem"
        case .deltaIndigo: return "Delta"
        case .dsLiteWhite: return "DS Trắng"
        case .dsiCharcoal: return "DSi Đen"
        case .zekromStorm: return "Zekrom"
        case .atomicEmerald: return "Emerald"
        }
    }

    var isLightShell: Bool {
        self == .dsLiteWhite
    }

    var heroImageName: String {
        switch self {
        case .zekromStorm: return "BannerStorm"
        default: return "HeroKyurem"
        }
    }

    var accent: Color {
        switch self {
        case .blackKyurem: return Color(red: 0.22, green: 0.84, blue: 1.00)
        case .deltaIndigo: return Color(red: 0.56, green: 0.44, blue: 1.00)
        case .dsLiteWhite: return Color(red: 0.20, green: 0.56, blue: 0.98)
        case .dsiCharcoal: return Color(red: 0.34, green: 0.78, blue: 0.98)
        case .zekromStorm: return Color(red: 1.00, green: 0.52, blue: 0.20)
        case .atomicEmerald: return Color(red: 0.20, green: 0.90, blue: 0.62)
        }
    }

    var secondaryAccent: Color {
        switch self {
        case .blackKyurem: return Color(red: 0.14, green: 0.44, blue: 0.95)
        case .deltaIndigo: return Color(red: 0.82, green: 0.36, blue: 0.96)
        case .dsLiteWhite: return Color(red: 0.42, green: 0.66, blue: 0.98)
        case .dsiCharcoal: return Color(red: 0.45, green: 0.50, blue: 0.58)
        case .zekromStorm: return Color(red: 0.94, green: 0.22, blue: 0.32)
        case .atomicEmerald: return Color(red: 0.10, green: 0.64, blue: 0.74)
        }
    }

    var accentUIColor: UIColor {
        switch self {
        case .blackKyurem: return UIColor(red: 0.22, green: 0.84, blue: 1.00, alpha: 1)
        case .deltaIndigo: return UIColor(red: 0.56, green: 0.44, blue: 1.00, alpha: 1)
        case .dsLiteWhite: return UIColor(red: 0.18, green: 0.54, blue: 0.96, alpha: 1)
        case .dsiCharcoal: return UIColor(red: 0.34, green: 0.78, blue: 0.98, alpha: 1)
        case .zekromStorm: return UIColor(red: 1.00, green: 0.52, blue: 0.20, alpha: 1)
        case .atomicEmerald: return UIColor(red: 0.20, green: 0.90, blue: 0.62, alpha: 1)
        }
    }

    var bgTop: Color {
        switch self {
        case .blackKyurem: return Color(red: 0.04, green: 0.05, blue: 0.09)
        case .deltaIndigo: return Color(red: 0.10, green: 0.07, blue: 0.20)
        case .dsLiteWhite: return Color(red: 0.08, green: 0.10, blue: 0.14)
        case .dsiCharcoal: return Color(red: 0.06, green: 0.07, blue: 0.08)
        case .zekromStorm: return Color(red: 0.10, green: 0.04, blue: 0.06)
        case .atomicEmerald: return Color(red: 0.03, green: 0.10, blue: 0.08)
        }
    }

    var bgBottom: Color {
        switch self {
        case .blackKyurem: return Color(red: 0.06, green: 0.08, blue: 0.14)
        case .deltaIndigo: return Color(red: 0.15, green: 0.11, blue: 0.30)
        case .dsLiteWhite: return Color(red: 0.13, green: 0.15, blue: 0.20)
        case .dsiCharcoal: return Color(red: 0.10, green: 0.11, blue: 0.13)
        case .zekromStorm: return Color(red: 0.16, green: 0.07, blue: 0.09)
        case .atomicEmerald: return Color(red: 0.05, green: 0.16, blue: 0.13)
        }
    }

    // Physical Handheld Console Shell Colors (Delta / DSi / DS Lite Matte Faceplate)
    var shellTopUIColor: UIColor {
        switch self {
        case .blackKyurem: return UIColor(red: 0.11, green: 0.13, blue: 0.18, alpha: 1)
        case .deltaIndigo: return UIColor(red: 0.24, green: 0.19, blue: 0.44, alpha: 1)
        case .dsLiteWhite: return UIColor(red: 0.92, green: 0.93, blue: 0.95, alpha: 1)
        case .dsiCharcoal: return UIColor(red: 0.14, green: 0.15, blue: 0.17, alpha: 1)
        case .zekromStorm: return UIColor(red: 0.18, green: 0.10, blue: 0.12, alpha: 1)
        case .atomicEmerald: return UIColor(red: 0.08, green: 0.22, blue: 0.18, alpha: 1)
        }
    }

    var shellBottomUIColor: UIColor {
        switch self {
        case .blackKyurem: return UIColor(red: 0.06, green: 0.07, blue: 0.11, alpha: 1)
        case .deltaIndigo: return UIColor(red: 0.14, green: 0.11, blue: 0.29, alpha: 1)
        case .dsLiteWhite: return UIColor(red: 0.83, green: 0.85, blue: 0.89, alpha: 1)
        case .dsiCharcoal: return UIColor(red: 0.08, green: 0.09, blue: 0.10, alpha: 1)
        case .zekromStorm: return UIColor(red: 0.10, green: 0.05, blue: 0.07, alpha: 1)
        case .atomicEmerald: return UIColor(red: 0.04, green: 0.13, blue: 0.11, alpha: 1)
        }
    }

    var buttonTopUIColor: UIColor {
        switch self {
        case .dsLiteWhite: return UIColor(red: 0.99, green: 0.99, blue: 1.00, alpha: 1)
        case .deltaIndigo: return UIColor(red: 0.34, green: 0.28, blue: 0.58, alpha: 1)
        case .dsiCharcoal: return UIColor(red: 0.25, green: 0.26, blue: 0.29, alpha: 1)
        case .zekromStorm: return UIColor(red: 0.28, green: 0.17, blue: 0.20, alpha: 1)
        case .atomicEmerald: return UIColor(red: 0.15, green: 0.33, blue: 0.28, alpha: 1)
        case .blackKyurem: return UIColor(red: 0.21, green: 0.24, blue: 0.32, alpha: 1)
        }
    }

    var buttonBottomUIColor: UIColor {
        switch self {
        case .dsLiteWhite: return UIColor(red: 0.84, green: 0.86, blue: 0.90, alpha: 1)
        case .deltaIndigo: return UIColor(red: 0.21, green: 0.17, blue: 0.40, alpha: 1)
        case .dsiCharcoal: return UIColor(red: 0.16, green: 0.17, blue: 0.19, alpha: 1)
        case .zekromStorm: return UIColor(red: 0.17, green: 0.10, blue: 0.12, alpha: 1)
        case .atomicEmerald: return UIColor(red: 0.08, green: 0.21, blue: 0.17, alpha: 1)
        case .blackKyurem: return UIColor(red: 0.13, green: 0.15, blue: 0.21, alpha: 1)
        }
    }

    var buttonLabelUIColor: UIColor {
        isLightShell ? UIColor(red: 0.20, green: 0.23, blue: 0.29, alpha: 1) : UIColor.white.withAlphaComponent(0.94)
    }

    var wellUIColor: UIColor {
        isLightShell ? UIColor(red: 0.72, green: 0.75, blue: 0.80, alpha: 1) : UIColor.black.withAlphaComponent(0.52)
    }

    var hingeUIColor: UIColor {
        isLightShell ? UIColor(red: 0.78, green: 0.80, blue: 0.85, alpha: 1) : UIColor(white: 0.07, alpha: 1)
    }
}

struct LegendBackdropView: View {
    let skin: ConsoleSkinTheme

    var body: some View {
        GeometryReader { geo in
            ZStack {
                LinearGradient(
                    colors: [skin.bgTop, skin.bgBottom],
                    startPoint: .topLeading,
                    endPoint: .bottomTrailing
                )

                Circle()
                    .fill(skin.accent.opacity(0.14))
                    .frame(width: min(320, geo.size.width * 0.85), height: min(320, geo.size.width * 0.85))
                    .blur(radius: 95)
                    .offset(x: -geo.size.width * 0.30, y: -geo.size.height * 0.24)

                Circle()
                    .fill(skin.secondaryAccent.opacity(0.12))
                    .frame(width: min(300, geo.size.width * 0.80), height: min(300, geo.size.width * 0.80))
                    .blur(radius: 100)
                    .offset(x: geo.size.width * 0.32, y: geo.size.height * 0.26)
            }
            .frame(width: geo.size.width, height: geo.size.height)
            .clipped()
        }
        .ignoresSafeArea()
    }
}

struct LegendGlassCard<Content: View>: View {
    let skin: ConsoleSkinTheme
    var cornerRadius: CGFloat = 20
    var padding: CGFloat = 14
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
                                    colors: [Color.white.opacity(0.16), skin.accent.opacity(0.14), Color.white.opacity(0.04)],
                                    startPoint: .topLeading,
                                    endPoint: .bottomTrailing
                                ),
                                lineWidth: 1
                            )
                    )
            )
    }
}
