import CoreGraphics
import Foundation
import SwiftUI
import UIKit

enum ScreenArrangementPreset: Int, CaseIterable, Codable, Identifiable {
    case classicVertical = 0    // Delta Edge-to-Edge: 2 màn 100% rộng điện thoại xếp dọc!
    case sideBySide = 1         // Chia đều 50/50 cạnh nhau + 2 cánh tay cầm cân xứng (mặc định khi xoay ngang!)
    case topFocus = 2           // Màn trên 100% rộng + màn dưới 82% gọn tay
    case bottomFocus = 3        // Màn cảm ứng dưới lớn hơn
    case immersiveOverlay = 4   // Tràn viền tối đa + Nút nổi bán trong suốt

    var id: Int { rawValue }

    var title: String {
        switch self {
        case .classicVertical: return "Delta Full Dọc"
        case .sideBySide: return "Chia Đều 50/50"
        case .topFocus: return "Màn Trên Lớn"
        case .bottomFocus: return "Màn Dưới Lớn"
        case .immersiveOverlay: return "Tràn Viền Nổi"
        }
    }

    var iconName: String {
        switch self {
        case .classicVertical: return "rectangle.split.1x2.fill"
        case .sideBySide: return "rectangle.split.2x1.fill"
        case .topFocus: return "uiwindow.split.2x1"
        case .bottomFocus: return "rectangle.bottomhalf.inset.filled"
        case .immersiveOverlay: return "viewfinder"
        }
    }
}

enum DraggableLayoutElement: String, CaseIterable {
    case topScreen
    case bottomScreen
    case dpad
    case abxy
    case shoulderL
    case shoulderR
    case startSelect

    var displayLabel: String {
        switch self {
        case .topScreen: return "Màn Trên"
        case .bottomScreen: return "Màn Dưới"
        case .dpad: return "D-Pad"
        case .abxy: return "A B X Y"
        case .shoulderL: return "Nút L"
        case .shoulderR: return "Nút R"
        case .startSelect: return "Start / Select"
        }
    }
}

struct OrientationLayoutConfig: Codable, Equatable {
    var preset: ScreenArrangementPreset
    var screenScale: Double            // 0.78 ... 1.12
    var topToBottomRatio: Double       // 0.75 ... 1.35 (1.0 = 50/50 full width!)
    var screenGap: Double              // 0 ... 20
    var screensVerticalOffset: Double  // -60 ... 60
    var swapScreens: Bool
    var pixelFilterNearest: Bool

    var buttonScale: Double            // 0.80 ... 1.35
    var buttonOpacity: Double          // 0.30 ... 1.0
    var horizontalEdgeInset: Double    // 6 ... 36
    var controlsVerticalOffset: Double // -60 ... 40

    // Freeform drag offsets (points)
    var topScreenOffsetX: Double = 0
    var topScreenOffsetY: Double = 0
    var bottomScreenOffsetX: Double = 0
    var bottomScreenOffsetY: Double = 0
    var dpadOffsetX: Double = 0
    var dpadOffsetY: Double = 0
    var abxyOffsetX: Double = 0
    var abxyOffsetY: Double = 0
    var lButtonOffsetX: Double = 0
    var lButtonOffsetY: Double = 0
    var rButtonOffsetX: Double = 0
    var rButtonOffsetY: Double = 0
    var startSelectOffsetX: Double = 0
    var startSelectOffsetY: Double = 0

    static let defaultPortrait = OrientationLayoutConfig(
        preset: .classicVertical,
        screenScale: 1.0,
        topToBottomRatio: 1.0,
        screenGap: 4,
        screensVerticalOffset: 0,
        swapScreens: false,
        pixelFilterNearest: true,
        buttonScale: 1.06,
        buttonOpacity: 0.98,
        horizontalEdgeInset: 14,
        controlsVerticalOffset: 0
    )

    static let defaultLandscape = OrientationLayoutConfig(
        preset: .sideBySide,
        screenScale: 1.0,
        topToBottomRatio: 1.0,
        screenGap: 8,
        screensVerticalOffset: 0,
        swapScreens: false,
        pixelFilterNearest: true,
        buttonScale: 1.02,
        buttonOpacity: 0.96,
        horizontalEdgeInset: 12,
        controlsVerticalOffset: 0
    )

    mutating func resetDragOffsets() {
        topScreenOffsetX = 0; topScreenOffsetY = 0
        bottomScreenOffsetX = 0; bottomScreenOffsetY = 0
        dpadOffsetX = 0; dpadOffsetY = 0
        abxyOffsetX = 0; abxyOffsetY = 0
        lButtonOffsetX = 0; lButtonOffsetY = 0
        rButtonOffsetX = 0; rButtonOffsetY = 0
        startSelectOffsetX = 0; startSelectOffsetY = 0
    }
}

struct ComputedConsoleGeometry: Equatable {
    let containerSize: CGSize
    let isLandscape: Bool
    let isImmersive: Bool
    let topScreenFrame: CGRect
    let bottomScreenFrame: CGRect
    let hingeFrame: CGRect
    let deckFaceplateFrame: CGRect
    let leftWingFrame: CGRect
    let rightWingFrame: CGRect
    let dpadCenter: CGPoint
    let dpadRadius: CGFloat
    let abxyCenter: CGPoint
    let abxyRadius: CGFloat
    let abxyButtonRadius: CGFloat
    let lFrame: CGRect
    let rFrame: CGRect
    let selectFrame: CGRect
    let startFrame: CGRect
    let menuFrame: CGRect
    let fastForwardFrame: CGRect

    var startSelectBounds: CGRect {
        selectFrame.union(startFrame).insetBy(dx: -6, dy: -6)
    }
}

final class EmulatorLayoutStore: ObservableObject {
    // v3 upgrades older small-screen configs directly to Delta Edge-to-Edge full-width geometry!
    private static let storageKey = "dev.legendblack2.ios.layoutStore.v3"

    private struct PersistedData: Codable {
        var portrait: OrientationLayoutConfig
        var landscape: OrientationLayoutConfig
        var skin: ConsoleSkinTheme
        var buttonStyle: ControllerButtonStyle
        var hapticsEnabled: Bool
        var hapticStrength: Int
    }

    @Published var portrait: OrientationLayoutConfig = .defaultPortrait { didSet { save() } }
    @Published var landscape: OrientationLayoutConfig = .defaultLandscape { didSet { save() } }
    @Published var skin: ConsoleSkinTheme = .blackKyurem { didSet { save() } }
    @Published var buttonStyle: ControllerButtonStyle = .dsiMatte3D { didSet { save() } }
    @Published var hapticsEnabled: Bool = true { didSet { save() } }
    @Published var hapticStrength: Int = 1 { didSet { save() } }

    init() {
        load()
    }

    func config(isLandscape: Bool) -> OrientationLayoutConfig {
        isLandscape ? landscape : portrait
    }

    func updateConfig(isLandscape: Bool, _ mutate: (inout OrientationLayoutConfig) -> Void) {
        if isLandscape {
            var copy = landscape
            mutate(&copy)
            landscape = copy
        } else {
            var copy = portrait
            mutate(&copy)
            portrait = copy
        }
    }

    func applyPreset(_ preset: ScreenArrangementPreset, isLandscape: Bool) {
        updateConfig(isLandscape: isLandscape) { cfg in
            cfg.preset = preset
            cfg.resetDragOffsets()
            cfg.screensVerticalOffset = 0
            cfg.controlsVerticalOffset = 0
            switch preset {
            case .classicVertical:
                cfg.topToBottomRatio = 1.0
                cfg.screenScale = 1.0
                cfg.buttonOpacity = 0.98
            case .sideBySide:
                cfg.topToBottomRatio = 1.0
                cfg.screenScale = 1.0
                cfg.buttonOpacity = 0.96
            case .topFocus:
                cfg.topToBottomRatio = 1.24
                cfg.screenScale = 1.0
                cfg.buttonOpacity = 0.96
            case .bottomFocus:
                cfg.topToBottomRatio = 0.80
                cfg.screenScale = 1.0
                cfg.buttonOpacity = 0.96
            case .immersiveOverlay:
                cfg.topToBottomRatio = 1.0
                cfg.screenScale = 1.04
                cfg.buttonOpacity = 0.62
            }
        }
    }

    func resetOrientation(isLandscape: Bool) {
        if isLandscape {
            landscape = .defaultLandscape
        } else {
            portrait = .defaultPortrait
        }
    }

    func nudgeElement(_ element: DraggableLayoutElement, dx: CGFloat, dy: CGFloat, isLandscape: Bool) {
        updateConfig(isLandscape: isLandscape) { cfg in
            let ddx = Double(dx)
            let ddy = Double(dy)
            switch element {
            case .topScreen:
                cfg.topScreenOffsetX += ddx; cfg.topScreenOffsetY += ddy
            case .bottomScreen:
                cfg.bottomScreenOffsetX += ddx; cfg.bottomScreenOffsetY += ddy
            case .dpad:
                cfg.dpadOffsetX += ddx; cfg.dpadOffsetY += ddy
            case .abxy:
                cfg.abxyOffsetX += ddx; cfg.abxyOffsetY += ddy
            case .shoulderL:
                cfg.lButtonOffsetX += ddx; cfg.lButtonOffsetY += ddy
            case .shoulderR:
                cfg.rButtonOffsetX += ddx; cfg.rButtonOffsetY += ddy
            case .startSelect:
                cfg.startSelectOffsetX += ddx; cfg.startSelectOffsetY += ddy
            }
        }
    }

    /// Delta / Ignited Edge-to-Edge NDS Geometry Engine (ZERO wasted top toolbar, 100% full-width dual screens in Portrait,
    /// symmetric 3-zone 50/50 split handheld layout in Landscape across iPhone SE .. iPhone 16 Pro Max .. iPad).
    func computeGeometry(containerSize: CGSize, safeArea: UIEdgeInsets) -> ComputedConsoleGeometry {
        let w = max(containerSize.width, 320)
        let h = max(containerSize.height, 320)
        let isLandscape = w > h
        let cfg = config(isLandscape: isLandscape)
        let isImmersive = (cfg.preset == .immersiveOverlay)
        let aspectDS: CGFloat = 256.0 / 192.0 // exact 4:3

        let btnScale = CGFloat(min(max(cfg.buttonScale, 0.80), 1.35))
        let scrScale = CGFloat(min(max(cfg.screenScale, 0.78), 1.12))
        let ratio = CGFloat(min(max(cfg.topToBottomRatio, 0.75), 1.35))
        let gap = CGFloat(min(max(cfg.screenGap, 0), 20))
        let edgeInset = CGFloat(min(max(cfg.horizontalEdgeInset, 6), 36))
        let scrOffsetY = CGFloat(cfg.screensVerticalOffset)
        let ctrlOffsetY = CGFloat(cfg.controlsVerticalOffset)

        var rawTopRect = CGRect.zero
        var rawBotRect = CGRect.zero
        var hingeFrame = CGRect.zero
        var deckFaceplateFrame = CGRect.zero
        var leftWingFrame = CGRect.zero
        var rightWingFrame = CGRect.zero

        // Large, comfortable handheld thumb controls (Delta / DSi scale!)
        let minDim = min(w, h)
        let dpadRadius = min(max(minDim * (isLandscape ? 0.175 : 0.172), 62), 82) * btnScale
        let abxyRadius = dpadRadius * 1.03
        let abxyButtonRadius = abxyRadius * 0.375 // ~52..60pt diameter buttons!
        let shoulderW = min(max(dpadRadius * 1.24, 76), 104)
        let shoulderH = min(max(dpadRadius * 0.46, 30), 40)
        let pillW = min(max(dpadRadius * 0.88, 56), 78)
        let pillH = min(max(dpadRadius * 0.34, 22), 28)
        let microW: CGFloat = isLandscape ? 54 : 50
        let microH: CGFloat = 24

        var dpadCenter = CGPoint.zero
        var abxyCenter = CGPoint.zero
        var lFrame = CGRect.zero
        var rFrame = CGRect.zero
        var selectFrame = CGRect.zero
        var startFrame = CGRect.zero
        var menuFrame = CGRect.zero
        var ffFrame = CGRect.zero

        if isLandscape {
            // =========================================================================
            // LANDSCAPE: 100% VERTICAL HEIGHT + SYMMETRIC 3-ZONE HANDHELD CONSOLE
            // =========================================================================
            let symSafeSide = max(safeArea.left, safeArea.right, 8)
            let topPad = max(safeArea.top, 6)
            let botPad = max(safeArea.bottom, 6)
            let usableLeft = symSafeSide
            let usableRight = w - symSafeSide
            let usableW = max(260, usableRight - usableLeft)
            let usableH = max(220, h - topPad - botPad)

            let wingW: CGFloat = isImmersive ? 0 : min(max(usableW * 0.185, dpadRadius * 2.02 + 12), usableW * 0.255)
            let stageX = usableLeft + wingW
            let stageW = max(200, usableW - wingW * 2)

            if !isImmersive {
                leftWingFrame = CGRect(x: 0, y: 0, width: stageX, height: h)
                rightWingFrame = CGRect(x: stageX + stageW, y: 0, width: w - (stageX + stageW), height: h)
            }

            if cfg.preset == .classicVertical {
                let availH = max(140, usableH - gap)
                let topWeight = ratio / (ratio + 1.0)
                let botWeight = 1.0 / (ratio + 1.0)
                var hTop = availH * topWeight
                var wTop = hTop * aspectDS
                if wTop > stageW { wTop = stageW; hTop = wTop / aspectDS }
                var hBot = availH * botWeight
                var wBot = hBot * aspectDS
                if wBot > stageW { wBot = stageW; hBot = wBot / aspectDS }
                let s = min(scrScale, stageW / max(1, max(wTop, wBot)), availH / max(1, hTop + hBot))
                wTop *= s; hTop *= s; wBot *= s; hBot *= s
                let totalH = hTop + gap + hBot
                let startY = topPad + (usableH - totalH) * 0.5 + scrOffsetY
                rawTopRect = CGRect(x: stageX + (stageW - wTop) * 0.5, y: startY, width: wTop, height: hTop)
                rawBotRect = CGRect(x: stageX + (stageW - wBot) * 0.5, y: startY + hTop + gap, width: wBot, height: hBot)
            } else {
                // Even 50/50 Side-by-Side (or Focus Split) using full vertical height!
                let effStageW = max(200, stageW - (isImmersive ? 4 : 10))
                let availW = max(180, effStageW - gap)
                let leftWeight = ratio / (ratio + 1.0)
                let rightWeight = 1.0 / (ratio + 1.0)

                var wL = availW * leftWeight
                var hL = wL / aspectDS
                var wR = availW * rightWeight
                var hR = wR / aspectDS

                let maxH = max(hL, hR)
                if maxH > usableH {
                    let shrink = usableH / maxH
                    wL *= shrink; hL *= shrink
                    wR *= shrink; hR *= shrink
                }
                let applied = min(scrScale, (usableW - gap) / max(1, wL + wR), (h - 8) / max(1, max(hL, hR)))
                wL *= applied; hL *= applied
                wR *= applied; hR *= applied

                let totalW = wL + gap + wR
                let startX = stageX + (stageW - totalW) * 0.5
                let midY = topPad + usableH * 0.5 + scrOffsetY
                rawTopRect = CGRect(x: startX, y: midY - hL * 0.5, width: wL, height: hL)
                rawBotRect = CGRect(x: startX + wL + gap, y: midY - hR * 0.5, width: wR, height: hR)
                hingeFrame = CGRect(x: rawTopRect.maxX, y: min(rawTopRect.minY, rawBotRect.minY), width: gap, height: max(rawTopRect.height, rawBotRect.height))
            }

            let leftCX = isImmersive ? (usableLeft + edgeInset + dpadRadius) : (usableLeft + wingW * 0.5)
            let rightCX = isImmersive ? (usableRight - edgeInset - abxyRadius) : (usableRight - wingW * 0.5)
            let padCY = isImmersive
                ? (h - botPad - dpadRadius - 12 + ctrlOffsetY)
                : (h * 0.50 + ctrlOffsetY)

            dpadCenter = CGPoint(x: leftCX, y: padCY)
            abxyCenter = CGPoint(x: rightCX, y: padCY)

            let shoulderY = topPad + 8
            lFrame = CGRect(x: leftCX - shoulderW * 0.5, y: shoulderY, width: shoulderW, height: shoulderH)
            rFrame = CGRect(x: rightCX - shoulderW * 0.5, y: shoulderY, width: shoulderW, height: shoulderH)

            let lowerRowY = min(h - botPad - pillH - 4, padCY + dpadRadius + 16)
            let pairGap: CGFloat = 6
            let leftRowW = pillW + pairGap + microW
            selectFrame = CGRect(x: leftCX - leftRowW * 0.5, y: lowerRowY, width: pillW, height: pillH)
            menuFrame = CGRect(x: selectFrame.maxX + pairGap, y: lowerRowY, width: microW, height: pillH)

            let rightRowW = microW + pairGap + pillW
            ffFrame = CGRect(x: rightCX - rightRowW * 0.5, y: lowerRowY, width: microW, height: pillH)
            startFrame = CGRect(x: ffFrame.maxX + pairGap, y: lowerRowY, width: pillW, height: pillH)
        } else {
            // =========================================================================
            // PORTRAIT: DELTA / IGNITED EDGE-TO-EDGE FULL-WIDTH DUAL SCREENS + MOLDED DECK
            // =========================================================================
            let topSafe = max(safeArea.top, 12)
            let botSafe = max(safeArea.bottom, 10)
            let usableH = max(300, h - topSafe - botSafe)

            // Reserve comfortable molded console deck height (~204..228pt on modern iPhones)
            let minDeckH: CGFloat = isImmersive ? 0 : min(max(dpadRadius * 2.22 + shoulderH + 22, 186), usableH * 0.31)
            let maxScreensH = max(200, usableH - minDeckH - (isImmersive ? 0 : 2))

            if cfg.preset == .sideBySide {
                let availW = max(200, w - gap)
                let wHalf = availW * 0.5 * min(scrScale, 1.0)
                let hHalf = wHalf / aspectDS
                let midY = topSafe + maxScreensH * 0.5 + scrOffsetY
                rawTopRect = CGRect(x: (w - (wHalf * 2 + gap)) * 0.5, y: midY - hHalf * 0.5, width: wHalf, height: hHalf)
                rawBotRect = CGRect(x: rawTopRect.maxX + gap, y: midY - hHalf * 0.5, width: wHalf, height: hHalf)
            } else {
                // Full phone width by default (Delta/Ignited standard!), proportional shrink only if phone is very short (iPhone SE)
                let topWeight = ratio / (ratio + 1.0)
                let botWeight = 1.0 / (ratio + 1.0)

                // Start from 100% phone width for larger screen, proportional width for secondary screen (min 78% width!)
                var wTop: CGFloat
                var wBot: CGFloat
                if abs(ratio - 1.0) < 0.02 {
                    wTop = w
                    wBot = w
                } else if ratio > 1.0 {
                    wTop = w
                    wBot = max(w * 0.78, w * (botWeight / topWeight))
                } else {
                    wBot = w
                    wTop = max(w * 0.78, w * (topWeight / botWeight))
                }

                var hTop = wTop / aspectDS
                var hBot = wBot / aspectDS
                let neededH = hTop + gap + hBot
                if neededH > maxScreensH {
                    let shrink = (maxScreensH - gap) / (hTop + hBot)
                    wTop *= shrink; hTop *= shrink
                    wBot *= shrink; hBot *= shrink
                }

                // Apply user screenScale safely within phone width
                let maxScale = min(w / max(1, max(wTop, wBot)), (usableH - gap) / max(1, hTop + hBot))
                let applied = min(scrScale, maxScale)
                wTop *= applied; hTop *= applied
                wBot *= applied; hBot *= applied

                // Start flush right below Dynamic Island / Notch!
                let startY = topSafe + scrOffsetY
                rawTopRect = CGRect(x: (w - wTop) * 0.5, y: startY, width: wTop, height: hTop)
                hingeFrame = CGRect(x: 0, y: rawTopRect.maxY, width: w, height: max(gap, 4))
                rawBotRect = CGRect(x: (w - wBot) * 0.5, y: rawTopRect.maxY + gap, width: wBot, height: hBot)
            }

            // Full-bleed Molded Console Faceplate Deck right below Bottom Screen -> Bottom of Phone!
            let deckTopY = isImmersive ? (h - botSafe - dpadRadius * 2.25 - shoulderH) : (rawBotRect.maxY + 2)
            let actualDeckH = max(180, h - deckTopY)
            if !isImmersive {
                deckFaceplateFrame = CGRect(x: 0, y: deckTopY, width: w, height: actualDeckH)
            }

            // Top row of deck: L (left) | MENU · ⚡FF (center) | R (right)
            let shoulderY = deckTopY + 8 + ctrlOffsetY * 0.4
            lFrame = CGRect(x: edgeInset * 0.6, y: shoulderY, width: shoulderW, height: shoulderH)
            rFrame = CGRect(x: w - edgeInset * 0.6 - shoulderW, y: shoulderY, width: shoulderW, height: shoulderH)

            let topMidGap: CGFloat = 10
            let centerRowW = microW * 2 + topMidGap
            menuFrame = CGRect(x: (w - centerRowW) * 0.5, y: shoulderY + (shoulderH - microH) * 0.5, width: microW, height: microH)
            ffFrame = CGRect(x: menuFrame.maxX + topMidGap, y: menuFrame.minY, width: microW, height: microH)

            // Main Thumb Zones: Big D-Pad (left) & Big ABXY Diamond (right)
            let deckUsableH = max(130, (h - botSafe) - (shoulderY + shoulderH))
            let padCY = shoulderY + shoulderH + deckUsableH * 0.48 + ctrlOffsetY
            dpadCenter = CGPoint(x: edgeInset + dpadRadius * 0.96, y: padCY)
            abxyCenter = CGPoint(x: w - edgeInset - abxyRadius * 0.96, y: padCY)

            // Bottom Center Console Pills: SELECT & START
            let pillGap: CGFloat = 12
            let pillsY = min(h - botSafe - pillH - 2, padCY + dpadRadius * 0.68)
            selectFrame = CGRect(x: w * 0.5 - pillW - pillGap * 0.5, y: pillsY, width: pillW, height: pillH)
            startFrame = CGRect(x: w * 0.5 + pillGap * 0.5, y: pillsY, width: pillW, height: pillH)
        }

        let finalTopBase = cfg.swapScreens ? rawBotRect : rawTopRect
        let finalBotBase = cfg.swapScreens ? rawTopRect : rawBotRect

        return ComputedConsoleGeometry(
            containerSize: containerSize,
            isLandscape: isLandscape,
            isImmersive: isImmersive,
            topScreenFrame: finalTopBase.offsetBy(dx: CGFloat(cfg.topScreenOffsetX), dy: CGFloat(cfg.topScreenOffsetY)),
            bottomScreenFrame: finalBotBase.offsetBy(dx: CGFloat(cfg.bottomScreenOffsetX), dy: CGFloat(cfg.bottomScreenOffsetY)),
            hingeFrame: hingeFrame,
            deckFaceplateFrame: deckFaceplateFrame,
            leftWingFrame: leftWingFrame,
            rightWingFrame: rightWingFrame,
            dpadCenter: CGPoint(x: dpadCenter.x + CGFloat(cfg.dpadOffsetX), y: dpadCenter.y + CGFloat(cfg.dpadOffsetY)),
            dpadRadius: dpadRadius,
            abxyCenter: CGPoint(x: abxyCenter.x + CGFloat(cfg.abxyOffsetX), y: abxyCenter.y + CGFloat(cfg.abxyOffsetY)),
            abxyRadius: abxyRadius,
            abxyButtonRadius: abxyButtonRadius,
            lFrame: lFrame.offsetBy(dx: CGFloat(cfg.lButtonOffsetX), dy: CGFloat(cfg.lButtonOffsetY)),
            rFrame: rFrame.offsetBy(dx: CGFloat(cfg.rButtonOffsetX), dy: CGFloat(cfg.rButtonOffsetY)),
            selectFrame: selectFrame.offsetBy(dx: CGFloat(cfg.startSelectOffsetX), dy: CGFloat(cfg.startSelectOffsetY)),
            startFrame: startFrame.offsetBy(dx: CGFloat(cfg.startSelectOffsetX), dy: CGFloat(cfg.startSelectOffsetY)),
            menuFrame: menuFrame,
            fastForwardFrame: ffFrame
        )
    }

    private func save() {
        let payload = PersistedData(
            portrait: portrait,
            landscape: landscape,
            skin: skin,
            buttonStyle: buttonStyle,
            hapticsEnabled: hapticsEnabled,
            hapticStrength: hapticStrength
        )
        if let data = try? JSONEncoder().encode(payload) {
            UserDefaults.standard.set(data, forKey: Self.storageKey)
        }
    }

    private func load() {
        guard let data = UserDefaults.standard.data(forKey: Self.storageKey),
              let payload = try? JSONDecoder().decode(PersistedData.self, from: data) else {
            return
        }
        portrait = payload.portrait
        landscape = payload.landscape
        skin = payload.skin
        buttonStyle = payload.buttonStyle
        hapticsEnabled = payload.hapticsEnabled
        hapticStrength = payload.hapticStrength
    }
}
