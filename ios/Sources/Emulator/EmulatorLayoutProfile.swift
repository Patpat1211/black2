import CoreGraphics
import Foundation
import SwiftUI
import UIKit

enum ScreenArrangementPreset: Int, CaseIterable, Codable, Identifiable {
    case classicVertical = 0    // Chia đều Trên / Dưới 50-50
    case sideBySide = 1         // Chia đều Cạnh nhau 50-50 (mặc định khi xoay ngang!)
    case topFocus = 2           // Màn chính lớn 68% + Màn cảm ứng gọn
    case bottomFocus = 3        // Màn cảm ứng lớn hơn
    case immersiveOverlay = 4   // Phóng to tràn viền + Nút nổi bán trong suốt

    var id: Int { rawValue }

    var title: String {
        switch self {
        case .classicVertical: return "Chia đều Dọc"
        case .sideBySide: return "Chia đều Ngang"
        case .topFocus: return "Màn trên lớn"
        case .bottomFocus: return "Màn dưới lớn"
        case .immersiveOverlay: return "Tràn viền"
        }
    }

    var subtitle: String {
        switch self {
        case .classicVertical: return "2 màn bằng nhau 50/50 xếp dọc"
        case .sideBySide: return "2 màn bằng nhau 50/50 cạnh nhau, chia đều 2 cánh nút"
        case .topFocus: return "Ưu tiên màn 3D chính to rõ + màn phụ gọn"
        case .bottomFocus: return "Ưu tiên màn cảm ứng lớn khi chọn chiêu/túi đồ"
        case .immersiveOverlay: return "Màn hình phóng tối đa + cụm nút nổi bán trong suốt"
        }
    }

    var iconName: String {
        switch self {
        case .classicVertical: return "rectangle.split.1x2"
        case .sideBySide: return "rectangle.split.2x1"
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
    var screenScale: Double          // 0.70 ... 1.18
    var topToBottomRatio: Double     // 0.65 ... 1.65 (1.0 = chia đều 50/50)
    var screenGap: Double            // 0 ... 28
    var screensVerticalOffset: Double // -80 ... 80
    var swapScreens: Bool
    var pixelFilterNearest: Bool

    var buttonScale: Double          // 0.75 ... 1.45
    var buttonOpacity: Double        // 0.25 ... 1.0
    var horizontalEdgeInset: Double  // 4 ... 42
    var controlsVerticalOffset: Double // -90 ... 60

    // Freeform drag offsets (points) applied on top of auto-calculated balanced geometry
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
        screenGap: 6,
        screensVerticalOffset: 0,
        swapScreens: false,
        pixelFilterNearest: true,
        buttonScale: 1.04,
        buttonOpacity: 0.92,
        horizontalEdgeInset: 16,
        controlsVerticalOffset: 0
    )

    static let defaultLandscape = OrientationLayoutConfig(
        preset: .sideBySide,
        screenScale: 1.0,
        topToBottomRatio: 1.0,
        screenGap: 10,
        screensVerticalOffset: 0,
        swapScreens: false,
        pixelFilterNearest: true,
        buttonScale: 1.0,
        buttonOpacity: 0.88,
        horizontalEdgeInset: 14,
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
    let topScreenFrame: CGRect
    let bottomScreenFrame: CGRect
    let dpadCenter: CGPoint
    let dpadRadius: CGFloat
    let abxyCenter: CGPoint
    let abxyRadius: CGFloat
    let abxyButtonRadius: CGFloat
    let lFrame: CGRect
    let rFrame: CGRect
    let selectFrame: CGRect
    let startFrame: CGRect

    var startSelectBounds: CGRect {
        selectFrame.union(startFrame).insetBy(dx: -6, dy: -6)
    }
}

final class EmulatorLayoutStore: ObservableObject {
    private static let storageKey = "dev.legendblack2.ios.layoutStore.v2"

    private struct PersistedData: Codable {
        var portrait: OrientationLayoutConfig
        var landscape: OrientationLayoutConfig
        var skin: ConsoleSkinTheme
        var hapticsEnabled: Bool
        var hapticStrength: Int
    }

    @Published var portrait: OrientationLayoutConfig = .defaultPortrait { didSet { save() } }
    @Published var landscape: OrientationLayoutConfig = .defaultLandscape { didSet { save() } }
    @Published var skin: ConsoleSkinTheme = .obsidianCyber { didSet { save() } }
    @Published var hapticsEnabled: Bool = true { didSet { save() } }
    @Published var hapticStrength: Int = 1 { didSet { save() } } // 0=Nhẹ, 1=Vừa, 2=Mạnh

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
                cfg.buttonOpacity = isLandscape ? 0.88 : 0.92
            case .sideBySide:
                cfg.topToBottomRatio = 1.0
                cfg.screenScale = 1.0
                cfg.buttonOpacity = 0.88
            case .topFocus:
                cfg.topToBottomRatio = 1.42
                cfg.screenScale = 1.02
                cfg.buttonOpacity = isLandscape ? 0.84 : 0.90
            case .bottomFocus:
                cfg.topToBottomRatio = 0.72
                cfg.screenScale = 1.02
                cfg.buttonOpacity = isLandscape ? 0.84 : 0.90
            case .immersiveOverlay:
                cfg.topToBottomRatio = 1.0
                cfg.screenScale = 1.06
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

    /// Computes exact, 100% symmetrical 4:3 screen frames and ergonomic controller geometry
    /// across ALL iPhone & iPad aspect ratios (iPhone SE 16:9, iPhone 13-16 19.5:9, Pro Max, iPad).
    func computeGeometry(containerSize: CGSize, safeArea: UIEdgeInsets, topBarHeight: CGFloat) -> ComputedConsoleGeometry {
        let w = max(containerSize.width, 320)
        let h = max(containerSize.height, 320)
        let isLandscape = w > h
        let cfg = config(isLandscape: isLandscape)
        let aspectDS: CGFloat = 256.0 / 192.0 // exact 4:3

        let btnScale = CGFloat(min(max(cfg.buttonScale, 0.75), 1.45))
        let scrScale = CGFloat(min(max(cfg.screenScale, 0.70), 1.18))
        let ratio = CGFloat(min(max(cfg.topToBottomRatio, 0.65), 1.65))
        let gap = CGFloat(min(max(cfg.screenGap, 0), 32))
        let edgeInset = CGFloat(min(max(cfg.horizontalEdgeInset, 4), 44))
        let scrOffsetY = CGFloat(cfg.screensVerticalOffset)
        let ctrlOffsetY = CGFloat(cfg.controlsVerticalOffset)

        // Symmetrical horizontal inset so Dynamic Island / Notch NEVER shifts dual screens off-center!
        let symSideSafe = isLandscape ? max(safeArea.left, safeArea.right, 10) : max(safeArea.left, safeArea.right, 0)
        let topSafe = safeArea.top + topBarHeight + (isLandscape ? 4 : 6)
        let bottomSafe = max(safeArea.bottom, isLandscape ? 10 : 12)

        let usableLeft = symSideSafe
        let usableRight = w - symSideSafe
        let usableW = max(240, usableRight - usableLeft)
        let usableH = max(200, h - topSafe - bottomSafe)

        var rawTopRect = CGRect.zero
        var rawBotRect = CGRect.zero

        // Proportional controller base dimensions adapted to phone physical height/width
        let minDim = min(w, h)
        let basePadRadius = min(max(minDim * (isLandscape ? 0.168 : 0.162), 54), 78) * btnScale
        let baseAbxyRadius = basePadRadius * 1.02
        let abxyBtnRadius = baseAbxyRadius * 0.365
        let shoulderW = min(max(basePadRadius * 1.12, 62), 96)
        let shoulderH = min(max(basePadRadius * 0.44, 28), 38)
        let pillW = min(max(basePadRadius * 0.96, 54), 84)
        let pillH = min(max(basePadRadius * 0.36, 22), 30)

        var dpadCenter = CGPoint.zero
        var abxyCenter = CGPoint.zero
        var lFrame = CGRect.zero
        var rFrame = CGRect.zero
        var selectFrame = CGRect.zero
        var startFrame = CGRect.zero

        if isLandscape {
            // =========================================================================
            // ADAPTIVE EVEN-SPLIT LANDSCAPE ENGINE (Works on iPhone SE .. 16 Pro Max .. iPad)
            // =========================================================================
            let isImmersive = (cfg.preset == .immersiveOverlay)
            // Symmetric left & right controller wings proportional to screen size
            let wingW: CGFloat = isImmersive ? 0 : min(max(usableW * 0.175, basePadRadius * 2.02 + 12), usableW * 0.25)
            let stageX = usableLeft + wingW
            let stageW = max(180, usableW - wingW * 2)
            let stageY = topSafe
            let stageH = usableH

            if cfg.preset == .classicVertical {
                // Even 50/50 vertically stacked dual 4:3 screens centered dead-middle between spacious wings
                let availH = max(120, stageH - gap)
                let topWeight = ratio / (ratio + 1.0)
                let botWeight = 1.0 / (ratio + 1.0)

                var hTop = availH * topWeight * scrScale
                var wTop = hTop * aspectDS
                if wTop > stageW * scrScale {
                    wTop = stageW * scrScale
                    hTop = wTop / aspectDS
                }
                var hBot = availH * botWeight * scrScale
                var wBot = hBot * aspectDS
                if wBot > stageW * scrScale {
                    wBot = stageW * scrScale
                    hBot = wBot / aspectDS
                }
                let totalH = hTop + gap + hBot
                let startY = stageY + (stageH - totalH) * 0.5 + scrOffsetY
                rawTopRect = CGRect(x: stageX + (stageW - wTop) * 0.5, y: startY, width: wTop, height: hTop)
                rawBotRect = CGRect(x: stageX + (stageW - wBot) * 0.5, y: startY + hTop + gap, width: wBot, height: hBot)
            } else {
                // Side-by-Side Even Split (50/50 when ratio==1.0) or Focus Split (TopFocus / BottomFocus / Immersive)
                let effStageW = max(200, stageW - (isImmersive ? 8 : 12))
                let availW = max(160, effStageW - gap)
                let leftWeight = ratio / (ratio + 1.0)
                let rightWeight = 1.0 / (ratio + 1.0)

                // Fit both 4:3 screens inside availW and stageH while preserving exact ratio
                var wLeft = availW * leftWeight
                var hLeft = wLeft / aspectDS
                var wRight = availW * rightWeight
                var hRight = wRight / aspectDS

                let maxH = max(hLeft, hRight)
                if maxH > stageH {
                    let shrink = stageH / maxH
                    wLeft *= shrink; hLeft *= shrink
                    wRight *= shrink; hRight *= shrink
                }

                // Apply user screenScale cleanly within container bounds
                let maxScaleX = (usableW - gap) / max(1, (wLeft + wRight))
                let maxScaleY = (h - topSafe - 8) / max(1, max(hLeft, hRight))
                let appliedScale = min(scrScale, maxScaleX, maxScaleY)
                wLeft *= appliedScale; hLeft *= appliedScale
                wRight *= appliedScale; hRight *= appliedScale

                let totalW = wLeft + gap + wRight
                let startX = stageX + (stageW - totalW) * 0.5
                let centerY = stageY + stageH * 0.5 + scrOffsetY

                rawTopRect = CGRect(x: startX, y: centerY - hLeft * 0.5, width: wLeft, height: hLeft)
                rawBotRect = CGRect(x: startX + wLeft + gap, y: centerY - hRight * 0.5, width: wRight, height: hRight)
            }

            // Symmetric Left & Right Handheld Controller Wings
            let leftWingCenterX = isImmersive
                ? (usableLeft + edgeInset + basePadRadius)
                : (usableLeft + wingW * 0.5)
            let rightWingCenterX = isImmersive
                ? (usableRight - edgeInset - baseAbxyRadius)
                : (usableRight - wingW * 0.5)

            let padCenterY = isImmersive
                ? (h - bottomSafe - basePadRadius - 10 + ctrlOffsetY)
                : (stageY + stageH * 0.54 + ctrlOffsetY)

            dpadCenter = CGPoint(x: leftWingCenterX, y: padCenterY)
            abxyCenter = CGPoint(x: rightWingCenterX, y: padCenterY)

            let shoulderY = stageY + 12 + ctrlOffsetY * 0.35
            lFrame = CGRect(x: leftWingCenterX - shoulderW * 0.5, y: shoulderY, width: shoulderW, height: shoulderH)
            rFrame = CGRect(x: rightWingCenterX - shoulderW * 0.5, y: shoulderY, width: shoulderW, height: shoulderH)

            let bottomPillY = min(h - bottomSafe - pillH - 2, padCenterY + basePadRadius + 14)
            selectFrame = CGRect(x: leftWingCenterX - pillW * 0.5, y: bottomPillY, width: pillW, height: pillH)
            startFrame = CGRect(x: rightWingCenterX - pillW * 0.5, y: bottomPillY, width: pillW, height: pillH)
        } else {
            // =========================================================================
            // ADAPTIVE PORTRAIT ENGINE (Balanced Dual Screens + Spacious Ergonomic Deck)
            // =========================================================================
            let isImmersive = (cfg.preset == .immersiveOverlay)
            let deckHeight: CGFloat = isImmersive
                ? 0
                : min(max(basePadRadius * 2.45 + shoulderH + 26, 206), usableH * 0.40)

            let stageX = usableLeft + 6
            let stageW = max(200, usableW - 12)
            let stageY = topSafe
            let stageH = max(180, usableH - deckHeight - (isImmersive ? 0 : 8))

            if cfg.preset == .sideBySide {
                let availW = max(140, stageW - gap)
                let leftWeight = ratio / (ratio + 1.0)
                let rightWeight = 1.0 / (ratio + 1.0)
                var wL = availW * leftWeight * scrScale
                var hL = wL / aspectDS
                var wR = availW * rightWeight * scrScale
                var hR = wR / aspectDS
                let maxH = max(hL, hR)
                if maxH > stageH {
                    let s = stageH / maxH
                    wL *= s; hL *= s; wR *= s; hR *= s
                }
                let totalW = wL + gap + wR
                let startX = stageX + (stageW - totalW) * 0.5
                let midY = stageY + stageH * 0.5 + scrOffsetY
                rawTopRect = CGRect(x: startX, y: midY - hL * 0.5, width: wL, height: hL)
                rawBotRect = CGRect(x: startX + wL + gap, y: midY - hR * 0.5, width: wR, height: hR)
            } else {
                let availH = max(140, stageH - gap)
                let topWeight = ratio / (ratio + 1.0)
                let botWeight = 1.0 / (ratio + 1.0)

                var hTop = availH * topWeight
                var wTop = hTop * aspectDS
                if wTop > stageW {
                    wTop = stageW
                    hTop = wTop / aspectDS
                }
                var hBot = availH * botWeight
                var wBot = hBot * aspectDS
                if wBot > stageW {
                    wBot = stageW
                    hBot = wBot / aspectDS
                }

                // Apply user screenScale safely
                let maxScaleX = stageW / max(1, max(wTop, wBot))
                let maxScaleY = (availH + 24) / max(1, hTop + hBot)
                let applied = min(scrScale, maxScaleX, maxScaleY)
                wTop *= applied; hTop *= applied
                wBot *= applied; hBot *= applied

                let totalH = hTop + gap + hBot
                let startY = stageY + (stageH - totalH) * 0.5 + scrOffsetY
                rawTopRect = CGRect(x: stageX + (stageW - wTop) * 0.5, y: startY, width: wTop, height: hTop)
                rawBotRect = CGRect(x: stageX + (stageW - wBot) * 0.5, y: startY + hTop + gap, width: wBot, height: hBot)
            }

            let deckTop = h - bottomSafe - max(deckHeight, 210)
            let shoulderY = deckTop + 4 + ctrlOffsetY
            lFrame = CGRect(x: usableLeft + edgeInset, y: shoulderY, width: shoulderW, height: shoulderH)
            rFrame = CGRect(x: usableRight - edgeInset - shoulderW, y: shoulderY, width: shoulderW, height: shoulderH)

            let padCenterY = shoulderY + shoulderH + basePadRadius + 10
            dpadCenter = CGPoint(x: usableLeft + edgeInset + basePadRadius, y: padCenterY)
            abxyCenter = CGPoint(x: usableRight - edgeInset - baseAbxyRadius, y: padCenterY)

            let centerX = w * 0.5
            let pillGap: CGFloat = 10
            let pillsY = min(h - bottomSafe - pillH - 2, padCenterY + basePadRadius - pillH * 0.65)
            selectFrame = CGRect(x: centerX - pillW - pillGap * 0.5, y: pillsY, width: pillW, height: pillH)
            startFrame = CGRect(x: centerX + pillGap * 0.5, y: pillsY, width: pillW, height: pillH)
        }

        // Apply Swap Screens & Freeform Drag Offsets
        let finalTopBase = cfg.swapScreens ? rawBotRect : rawTopRect
        let finalBotBase = cfg.swapScreens ? rawTopRect : rawBotRect

        let finalTop = finalTopBase.offsetBy(dx: CGFloat(cfg.topScreenOffsetX), dy: CGFloat(cfg.topScreenOffsetY))
        let finalBot = finalBotBase.offsetBy(dx: CGFloat(cfg.bottomScreenOffsetX), dy: CGFloat(cfg.bottomScreenOffsetY))

        return ComputedConsoleGeometry(
            containerSize: containerSize,
            isLandscape: isLandscape,
            topScreenFrame: finalTop,
            bottomScreenFrame: finalBot,
            dpadCenter: CGPoint(x: dpadCenter.x + CGFloat(cfg.dpadOffsetX), y: dpadCenter.y + CGFloat(cfg.dpadOffsetY)),
            dpadRadius: basePadRadius,
            abxyCenter: CGPoint(x: abxyCenter.x + CGFloat(cfg.abxyOffsetX), y: abxyCenter.y + CGFloat(cfg.abxyOffsetY)),
            abxyRadius: baseAbxyRadius,
            abxyButtonRadius: abxyBtnRadius,
            lFrame: lFrame.offsetBy(dx: CGFloat(cfg.lButtonOffsetX), dy: CGFloat(cfg.lButtonOffsetY)),
            rFrame: rFrame.offsetBy(dx: CGFloat(cfg.rButtonOffsetX), dy: CGFloat(cfg.rButtonOffsetY)),
            selectFrame: selectFrame.offsetBy(dx: CGFloat(cfg.startSelectOffsetX), dy: CGFloat(cfg.startSelectOffsetY)),
            startFrame: startFrame.offsetBy(dx: CGFloat(cfg.startSelectOffsetX), dy: CGFloat(cfg.startSelectOffsetY))
        )
    }

    private func save() {
        let payload = PersistedData(
            portrait: portrait,
            landscape: landscape,
            skin: skin,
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
        hapticsEnabled = payload.hapticsEnabled
        hapticStrength = payload.hapticStrength
    }
}
