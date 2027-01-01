import GameController
import SwiftUI
import UIKit

/// Hardware-grade Native UIKit Multi-Touch Console Faceplate & Gamepad Engine.
/// Supports 5 selectable Button Styles (DSi Matte 3D, melonDS Authentic, SNES 4-Color, Folium Frosted Glass, OLED Neon),
/// 6 Console Shell Skins, integrated MENU / FF console keys, pass-through Bottom DS Touch Screen, Live Drag & GCController.
struct TouchControllerOverlay: UIViewRepresentable {
    let geometry: ComputedConsoleGeometry
    let skin: ConsoleSkinTheme
    let buttonStyle: ControllerButtonStyle
    let buttonOpacity: Double
    let hapticsEnabled: Bool
    let hapticStrength: Int
    let isEditingLayout: Bool
    let fastForwardActive: Bool
    let coopConnected: Bool
    let onMaskChanged: (UInt32) -> Void
    let onMenuTapped: () -> Void
    let onToggleFastForward: () -> Void
    let onDragElement: (DraggableLayoutElement, CGFloat, CGFloat) -> Void

    func makeUIView(context: Context) -> NativeGamepadCanvasView {
        let view = NativeGamepadCanvasView()
        bind(view)
        return view
    }

    func updateUIView(_ uiView: NativeGamepadCanvasView, context: Context) {
        bind(uiView)
    }

    private func bind(_ view: NativeGamepadCanvasView) {
        view.onMaskChanged = onMaskChanged
        view.onMenuTapped = onMenuTapped
        view.onToggleFastForward = onToggleFastForward
        view.onDragElement = onDragElement
        view.updateConfiguration(
            geometry: geometry,
            skin: skin,
            buttonStyle: buttonStyle,
            buttonOpacity: buttonOpacity,
            hapticsEnabled: hapticsEnabled,
            hapticStrength: hapticStrength,
            isEditingLayout: isEditingLayout,
            fastForwardActive: fastForwardActive,
            coopConnected: coopConnected
        )
    }
}

final class NativeGamepadCanvasView: UIView {
    private static let bitA: UInt32      = 1 << 0
    private static let bitB: UInt32      = 1 << 1
    private static let bitSelect: UInt32 = 1 << 2
    private static let bitStart: UInt32  = 1 << 3
    private static let bitRight: UInt32  = 1 << 4
    private static let bitLeft: UInt32   = 1 << 5
    private static let bitUp: UInt32     = 1 << 6
    private static let bitDown: UInt32   = 1 << 7
    private static let bitR: UInt32      = 1 << 8
    private static let bitL: UInt32      = 1 << 9
    private static let bitX: UInt32      = 1 << 10
    private static let bitY: UInt32      = 1 << 11

    var onMaskChanged: ((UInt32) -> Void)?
    var onMenuTapped: (() -> Void)?
    var onToggleFastForward: (() -> Void)?
    var onDragElement: ((DraggableLayoutElement, CGFloat, CGFloat) -> Void)?

    private var consoleGeometry: ComputedConsoleGeometry?
    private var skin: ConsoleSkinTheme = .blackKyurem
    private var buttonStyle: ControllerButtonStyle = .dsiMatte3D
    private var buttonOpacity: CGFloat = 0.98
    private var hapticsEnabled: Bool = true
    private var hapticStrength: Int = 1
    private var isEditingLayout: Bool = false
    private var fastForwardActive: Bool = false
    private var coopConnected: Bool = false

    private var activeTouches = Set<UITouch>()
    private var touchMask: UInt32 = 0
    private var hardwareMask: UInt32 = 0
    private var combinedMask: UInt32 = 0
    private var menuPressed = false
    private var ffPressed = false

    private var draggingTouch: UITouch?
    private var draggingElement: DraggableLayoutElement?
    private var lastDragPoint: CGPoint = .zero

    private let lightImpact = UIImpactFeedbackGenerator(style: .light)
    private let mediumImpact = UIImpactFeedbackGenerator(style: .medium)
    private let rigidImpact = UIImpactFeedbackGenerator(style: .rigid)

    // Genuine melonDS template sprites loaded once from Assets.xcassets
    private lazy var melonDpadImage: UIImage? = UIImage(named: "MelonDPad")?.withRenderingMode(.alwaysTemplate)
    private lazy var melonAbxyImage: UIImage? = UIImage(named: "MelonABXY")?.withRenderingMode(.alwaysTemplate)
    private lazy var melonLImage: UIImage? = UIImage(named: "MelonL")?.withRenderingMode(.alwaysTemplate)
    private lazy var melonRImage: UIImage? = UIImage(named: "MelonR")?.withRenderingMode(.alwaysTemplate)

    override init(frame: CGRect) {
        super.init(frame: frame)
        backgroundColor = .clear
        isOpaque = false
        isMultipleTouchEnabled = true
        isExclusiveTouch = false
        contentMode = .redraw
        setupHardwareControllerObservers()
    }

    required init?(coder: NSCoder) {
        fatalError("init(coder:) has not been implemented")
    }

    deinit {
        NotificationCenter.default.removeObserver(self)
    }

    func updateConfiguration(
        geometry: ComputedConsoleGeometry,
        skin: ConsoleSkinTheme,
        buttonStyle: ControllerButtonStyle,
        buttonOpacity: Double,
        hapticsEnabled: Bool,
        hapticStrength: Int,
        isEditingLayout: Bool,
        fastForwardActive: Bool,
        coopConnected: Bool
    ) {
        let changed =
            self.consoleGeometry != geometry ||
            self.skin != skin ||
            self.buttonStyle != buttonStyle ||
            abs(self.buttonOpacity - CGFloat(buttonOpacity)) > 0.005 ||
            self.isEditingLayout != isEditingLayout ||
            self.fastForwardActive != fastForwardActive ||
            self.coopConnected != coopConnected

        self.consoleGeometry = geometry
        self.skin = skin
        self.buttonStyle = buttonStyle
        self.buttonOpacity = CGFloat(min(max(buttonOpacity, 0.25), 1.0))
        self.hapticsEnabled = hapticsEnabled
        self.hapticStrength = hapticStrength
        self.fastForwardActive = fastForwardActive
        self.coopConnected = coopConnected

        if self.isEditingLayout != isEditingLayout {
            self.isEditingLayout = isEditingLayout
            activeTouches.removeAll()
            draggingTouch = nil
            draggingElement = nil
            menuPressed = false
            ffPressed = false
            if touchMask != 0 {
                touchMask = 0
                emitCombinedMaskIfNeeded(previousMask: combinedMask)
            }
        }

        if changed {
            setNeedsDisplay()
        }
    }

    // Pass-through hit testing: touches inside DS Bottom Screen pass straight to DualScreenHostView for pixel-exact Stylus!
    override func point(inside point: CGPoint, with event: UIEvent?) -> Bool {
        guard let geo = consoleGeometry else { return false }
        if isEditingLayout {
            return hitTestEditableElement(at: point, geo: geo) != nil
        }
        if geo.menuFrame.insetBy(dx: -8, dy: -8).contains(point) { return true }
        if geo.fastForwardFrame.insetBy(dx: -8, dy: -8).contains(point) { return true }
        return evaluateMaskForSinglePoint(point, geo: geo) != 0
    }

    // MARK: - Touch Handling (0ms Native UIKit Multi-Touch)

    override func touchesBegan(_ touches: Set<UITouch>, with event: UIEvent?) {
        guard let geo = consoleGeometry else { return }
        if isEditingLayout {
            if draggingTouch == nil, let t = touches.first {
                let pt = t.location(in: self)
                if let elem = hitTestEditableElement(at: pt, geo: geo) {
                    draggingTouch = t
                    draggingElement = elem
                    lastDragPoint = pt
                    triggerHaptic()
                    setNeedsDisplay()
                }
            }
            return
        }

        for t in touches {
            let pt = t.location(in: self)
            if geo.menuFrame.insetBy(dx: -8, dy: -8).contains(pt) {
                menuPressed = true
                triggerHaptic()
                setNeedsDisplay()
                continue
            }
            if geo.fastForwardFrame.insetBy(dx: -8, dy: -8).contains(pt) {
                ffPressed = true
                triggerHaptic()
                setNeedsDisplay()
                continue
            }
            activeTouches.insert(t)
        }
        recomputeTouchMask()
    }

    override func touchesMoved(_ touches: Set<UITouch>, with event: UIEvent?) {
        if isEditingLayout {
            if let dt = draggingTouch, touches.contains(dt), let elem = draggingElement {
                let pt = dt.location(in: self)
                let dx = pt.x - lastDragPoint.x
                let dy = pt.y - lastDragPoint.y
                lastDragPoint = pt
                if abs(dx) > 0.1 || abs(dy) > 0.1 {
                    onDragElement?(elem, dx, dy)
                }
            }
            return
        }
        recomputeTouchMask()
    }

    override func touchesEnded(_ touches: Set<UITouch>, with event: UIEvent?) {
        guard let geo = consoleGeometry else { return }
        if isEditingLayout {
            if let dt = draggingTouch, touches.contains(dt) {
                draggingTouch = nil
                draggingElement = nil
                setNeedsDisplay()
            }
            return
        }

        for t in touches {
            let pt = t.location(in: self)
            if menuPressed && geo.menuFrame.insetBy(dx: -14, dy: -14).contains(pt) {
                menuPressed = false
                setNeedsDisplay()
                onMenuTapped?()
                continue
            }
            if ffPressed && geo.fastForwardFrame.insetBy(dx: -14, dy: -14).contains(pt) {
                ffPressed = false
                setNeedsDisplay()
                onToggleFastForward?()
                continue
            }
            activeTouches.remove(t)
        }
        if menuPressed || ffPressed {
            menuPressed = false
            ffPressed = false
            setNeedsDisplay()
        }
        recomputeTouchMask()
    }

    override func touchesCancelled(_ touches: Set<UITouch>, with event: UIEvent?) {
        menuPressed = false
        ffPressed = false
        if isEditingLayout {
            draggingTouch = nil
            draggingElement = nil
            setNeedsDisplay()
            return
        }
        for t in touches { activeTouches.remove(t) }
        recomputeTouchMask()
        setNeedsDisplay()
    }

    private func recomputeTouchMask() {
        guard let geo = consoleGeometry else { return }
        let old = combinedMask
        var nextTouch: UInt32 = 0
        for touch in activeTouches {
            nextTouch |= evaluateMaskForSinglePoint(touch.location(in: self), geo: geo)
        }
        touchMask = nextTouch
        emitCombinedMaskIfNeeded(previousMask: old)
    }

    private func emitCombinedMaskIfNeeded(previousMask: UInt32) {
        let next = (touchMask | hardwareMask) & 0xFFF
        if next != combinedMask {
            let newlyPressed = next & ~previousMask
            combinedMask = next
            onMaskChanged?(next)
            if newlyPressed != 0 {
                triggerHaptic()
            }
            setNeedsDisplay()
        }
    }

    private func triggerHaptic() {
        guard hapticsEnabled else { return }
        switch hapticStrength {
        case 0: lightImpact.impactOccurred(intensity: 0.50)
        case 2: rigidImpact.impactOccurred(intensity: 0.92)
        default: mediumImpact.impactOccurred(intensity: 0.72)
        }
    }

    // MARK: - Ergonomic Hit Zones

    private func abxyCenters(geo: ComputedConsoleGeometry) -> [(bit: UInt32, label: String, center: CGPoint, snesColor: UIColor)] {
        let spread = geo.abxyRadius * 0.65
        let c = geo.abxyCenter
        return [
            (Self.bitX, "X", CGPoint(x: c.x, y: c.y - spread), UIColor(red: 0.16, green: 0.48, blue: 0.96, alpha: 1)),
            (Self.bitB, "B", CGPoint(x: c.x, y: c.y + spread), UIColor(red: 0.96, green: 0.72, blue: 0.10, alpha: 1)),
            (Self.bitY, "Y", CGPoint(x: c.x - spread, y: c.y), UIColor(red: 0.12, green: 0.72, blue: 0.42, alpha: 1)),
            (Self.bitA, "A", CGPoint(x: c.x + spread, y: c.y), UIColor(red: 0.92, green: 0.22, blue: 0.26, alpha: 1)),
        ]
    }

    private func evaluateMaskForSinglePoint(_ pt: CGPoint, geo: ComputedConsoleGeometry) -> UInt32 {
        var mask: UInt32 = 0

        // 1. 8-Way D-Pad with forgiving outer halo
        let dx = pt.x - geo.dpadCenter.x
        let dy = pt.y - geo.dpadCenter.y
        let dist = hypot(dx, dy)
        if dist <= geo.dpadRadius * 1.32 && dist >= geo.dpadRadius * 0.14 {
            let angle = atan2(dy, dx) * 180.0 / .pi
            if angle >= -67.5 && angle <= 67.5 { mask |= Self.bitRight }
            if angle >= 112.5 || angle <= -112.5 { mask |= Self.bitLeft }
            if angle >= -157.5 && angle <= -22.5 { mask |= Self.bitUp }
            if angle >= 22.5 && angle <= 157.5 { mask |= Self.bitDown }
        }

        // 2. Large ABXY Diamond with chord support
        let faceButtons = abxyCenters(geo: geo)
        let hitR = geo.abxyButtonRadius * 1.32
        var hitAny = false
        for fb in faceButtons {
            if hypot(pt.x - fb.center.x, pt.y - fb.center.y) <= hitR {
                mask |= fb.bit
                hitAny = true
            }
        }
        if !hitAny && hypot(pt.x - geo.abxyCenter.x, pt.y - geo.abxyCenter.y) <= geo.abxyRadius * 1.20 {
            if let nearest = faceButtons.min(by: {
                hypot(pt.x - $0.center.x, pt.y - $0.center.y) < hypot(pt.x - $1.center.x, pt.y - $1.center.y)
            }) {
                mask |= nearest.bit
            }
        }

        // 3. Shoulders L/R & SELECT/START
        if geo.lFrame.insetBy(dx: -10, dy: -10).contains(pt) { mask |= Self.bitL }
        if geo.rFrame.insetBy(dx: -10, dy: -10).contains(pt) { mask |= Self.bitR }
        if geo.selectFrame.insetBy(dx: -8, dy: -10).contains(pt) { mask |= Self.bitSelect }
        if geo.startFrame.insetBy(dx: -8, dy: -10).contains(pt) { mask |= Self.bitStart }
        return mask
    }

    private func hitTestEditableElement(at pt: CGPoint, geo: ComputedConsoleGeometry) -> DraggableLayoutElement? {
        if hypot(pt.x - geo.dpadCenter.x, pt.y - geo.dpadCenter.y) <= geo.dpadRadius * 1.15 { return .dpad }
        if hypot(pt.x - geo.abxyCenter.x, pt.y - geo.abxyCenter.y) <= geo.abxyRadius * 1.15 { return .abxy }
        if geo.lFrame.insetBy(dx: -10, dy: -10).contains(pt) { return .shoulderL }
        if geo.rFrame.insetBy(dx: -10, dy: -10).contains(pt) { return .shoulderR }
        if geo.startSelectBounds.insetBy(dx: -8, dy: -8).contains(pt) { return .startSelect }
        if geo.topScreenFrame.contains(pt) { return .topScreen }
        if geo.bottomScreenFrame.contains(pt) { return .bottomScreen }
        return nil
    }

    // MARK: - Hardware GameController (Xbox / PS5 / Backbone MFi)

    private func setupHardwareControllerObservers() {
        NotificationCenter.default.addObserver(self, selector: #selector(handleControllersChanged), name: .GCControllerDidConnect, object: nil)
        NotificationCenter.default.addObserver(self, selector: #selector(handleControllersChanged), name: .GCControllerDidDisconnect, object: nil)
        attachHardwareControllers()
    }

    @objc private func handleControllersChanged() { attachHardwareControllers() }

    private func attachHardwareControllers() {
        for controller in GCController.controllers() {
            guard let gp = controller.extendedGamepad else { continue }
            gp.valueChangedHandler = { [weak self] pad, _ in
                guard let self = self else { return }
                var m: UInt32 = 0
                if pad.buttonB.isPressed { m |= Self.bitA }
                if pad.buttonA.isPressed { m |= Self.bitB }
                if pad.buttonY.isPressed { m |= Self.bitX }
                if pad.buttonX.isPressed { m |= Self.bitY }
                if pad.leftShoulder.isPressed { m |= Self.bitL }
                if pad.rightShoulder.isPressed { m |= Self.bitR }
                if pad.buttonMenu.isPressed { m |= Self.bitStart }
                if pad.buttonOptions?.isPressed == true { m |= Self.bitSelect }
                if pad.dpad.up.isPressed || pad.leftThumbstick.yAxis.value > 0.35 { m |= Self.bitUp }
                if pad.dpad.down.isPressed || pad.leftThumbstick.yAxis.value < -0.35 { m |= Self.bitDown }
                if pad.dpad.left.isPressed || pad.leftThumbstick.xAxis.value < -0.35 { m |= Self.bitLeft }
                if pad.dpad.right.isPressed || pad.leftThumbstick.xAxis.value > 0.35 { m |= Self.bitRight }
                DispatchQueue.main.async {
                    let old = self.combinedMask
                    self.hardwareMask = m
                    self.emitCombinedMaskIfNeeded(previousMask: old)
                }
            }
        }
    }

    // MARK: - Molded Handheld Console Faceplate & 5 Button Styles Rendering

    override func draw(_ rect: CGRect) {
        guard let ctx = UIGraphicsGetCurrentContext(), let geo = consoleGeometry else { return }

        // 1. Draw physical molded DS console faceplate + hinge LEDs (for Hardware Shell styles)
        if !geo.isImmersive && buttonStyle.drawsConsoleShellFaceplate {
            drawConsoleShell(ctx: ctx, geo: geo)
        }

        // 2. Draw Controller Cluster in chosen Button Style
        ctx.saveGState()
        ctx.setAlpha(isEditingLayout ? max(buttonOpacity, 0.90) : buttonOpacity)

        if buttonStyle == .melonAuthentic {
            drawMelonAuthenticControls(ctx: ctx, geo: geo)
        } else {
            drawSculptedDPad(ctx: ctx, geo: geo)
            drawSculptedABXY(ctx: ctx, geo: geo)
            drawShoulderTrigger(ctx: ctx, frame: geo.lFrame, title: "L", isLeft: true, active: (combinedMask & Self.bitL) != 0)
            drawShoulderTrigger(ctx: ctx, frame: geo.rFrame, title: "R", isLeft: false, active: (combinedMask & Self.bitR) != 0)
        }

        drawSystemPill(ctx: ctx, frame: geo.selectFrame, title: "SELECT", active: (combinedMask & Self.bitSelect) != 0, highlightColor: nil)
        drawSystemPill(ctx: ctx, frame: geo.startFrame, title: "START", active: (combinedMask & Self.bitStart) != 0, highlightColor: nil)
        drawSystemPill(ctx: ctx, frame: geo.menuFrame, title: "MENU", active: menuPressed, highlightColor: skin.accentUIColor)
        drawSystemPill(ctx: ctx, frame: geo.fastForwardFrame, title: fastForwardActive ? "FF ON" : "FF", active: ffPressed || fastForwardActive, highlightColor: UIColor.systemOrange)

        ctx.restoreGState()

        if isEditingLayout {
            drawEditModeGuides(ctx: ctx, geo: geo)
        }
    }

    private func drawVerticalGradient(ctx: CGContext, rect: CGRect, top: UIColor, bottom: UIColor, clipPath: CGPath? = nil) {
        ctx.saveGState()
        if let clipPath {
            ctx.addPath(clipPath)
            ctx.clip()
        } else {
            ctx.clip(to: rect)
        }
        let colors = [top.cgColor, bottom.cgColor] as CFArray
        if let grad = CGGradient(colorsSpace: CGColorSpaceCreateDeviceRGB(), colors: colors, locations: [0, 1]) {
            ctx.drawLinearGradient(grad, start: CGPoint(x: rect.midX, y: rect.minY), end: CGPoint(x: rect.midX, y: rect.maxY), options: [])
        }
        ctx.restoreGState()
    }

    private func drawConsoleShell(ctx: CGContext, geo: ComputedConsoleGeometry) {
        // DS Hinge Seam with green Power LED & cyan Co-op Wireless LED
        if !geo.hingeFrame.isEmpty {
            ctx.setFillColor(skin.hingeUIColor.cgColor)
            ctx.fill(geo.hingeFrame)
            if !geo.isLandscape && geo.hingeFrame.height >= 3 {
                let ledY = geo.hingeFrame.midY - 1.5
                ctx.setFillColor(UIColor.systemGreen.cgColor)
                ctx.fillEllipse(in: CGRect(x: geo.containerSize.width - 28, y: ledY, width: 3.5, height: 3.5))
                ctx.setFillColor((coopConnected ? skin.accentUIColor : UIColor.white.withAlphaComponent(0.22)).cgColor)
                ctx.fillEllipse(in: CGRect(x: geo.containerSize.width - 18, y: ledY, width: 3.5, height: 3.5))
            }
        }

        // Portrait Molded Bottom Console Deck
        if !geo.deckFaceplateFrame.isEmpty {
            let deck = geo.deckFaceplateFrame
            drawVerticalGradient(ctx: ctx, rect: deck, top: skin.shellTopUIColor, bottom: skin.shellBottomUIColor)

            // Crisp top specular hardware bezel lip
            ctx.setFillColor((skin.isLightShell ? UIColor.white : UIColor.white.withAlphaComponent(0.14)).cgColor)
            ctx.fill(CGRect(x: deck.minX, y: deck.minY, width: deck.width, height: 1.2))

            // Authentic DS Lite / DSi subtle stereo speaker micro-dots on left & right of center console buttons
            let dotColor = (skin.isLightShell ? UIColor.black.withAlphaComponent(0.22) : UIColor.black.withAlphaComponent(0.45)).cgColor
            ctx.setFillColor(dotColor)
            let dotY = geo.menuFrame.maxY + 18
            for side in [-1.0, 1.0] {
                let baseX = geo.containerSize.width * 0.5 + CGFloat(side) * 20
                for row in 0..<2 {
                    for col in 0..<3 {
                        let dx = baseX + CGFloat(col - 1) * 5.5
                        let dy = dotY + CGFloat(row) * 5.5
                        ctx.fillEllipse(in: CGRect(x: dx - 1.3, y: dy - 1.3, width: 2.6, height: 2.6))
                    }
                }
            }
        }

        // Landscape Symmetric Molded Left & Right Grip Wings
        for wing in [geo.leftWingFrame, geo.rightWingFrame] where !wing.isEmpty {
            drawVerticalGradient(ctx: ctx, rect: wing, top: skin.shellTopUIColor, bottom: skin.shellBottomUIColor)
            ctx.setFillColor(UIColor.white.withAlphaComponent(skin.isLightShell ? 0.5 : 0.10).cgColor)
            let edgeX = (wing.minX == 0) ? (wing.maxX - 1.2) : wing.minX
            ctx.fill(CGRect(x: edgeX, y: wing.minY, width: 1.2, height: wing.height))
        }
    }

    // MARK: - Unified Single-Piece Cross Path (Zero Overlapping Rectangle Seam!)

    private func unifiedCrossPath(center c: CGPoint, radius r: CGFloat, armHalf a: CGFloat, corner cr: CGFloat) -> CGPath {
        // 12-vertex clockwise polygon for a clean Nintendo DS cross with rounded outer corners
        let pts: [CGPoint] = [
            CGPoint(x: c.x - a, y: c.y - r),
            CGPoint(x: c.x + a, y: c.y - r),
            CGPoint(x: c.x + a, y: c.y - a),
            CGPoint(x: c.x + r, y: c.y - a),
            CGPoint(x: c.x + r, y: c.y + a),
            CGPoint(x: c.x + a, y: c.y + a),
            CGPoint(x: c.x + a, y: c.y + r),
            CGPoint(x: c.x - a, y: c.y + r),
            CGPoint(x: c.x - a, y: c.y + a),
            CGPoint(x: c.x - r, y: c.y + a),
            CGPoint(x: c.x - r, y: c.y - a),
            CGPoint(x: c.x - a, y: c.y - a),
        ]
        let path = CGMutablePath()
        let count = pts.count
        for i in 0..<count {
            let prev = pts[(i + count - 1) % count]
            let curr = pts[i]
            let next = pts[(i + 1) % count]
            let rad = (i % 3 == 2) ? (cr * 0.45) : cr // tighter inner concave corner, smooth outer arm corners
            if i == 0 {
                let mid = CGPoint(x: (prev.x + curr.x) * 0.5, y: (prev.y + curr.y) * 0.5)
                path.move(to: mid)
            }
            path.addArc(tangent1End: curr, tangent2End: next, radius: rad)
        }
        path.closeSubpath()
        return path
    }

    private func drawSculptedDPad(ctx: CGContext, geo: ComputedConsoleGeometry) {
        let c = geo.dpadCenter
        let r = geo.dpadRadius
        let armHalf = r * 0.34
        let crossPath = unifiedCrossPath(center: c, radius: r, armHalf: armHalf, corner: 8.5)
        let crossRect = CGRect(x: c.x - r, y: c.y - r, width: r * 2, height: r * 2)

        // Deep recessed socket well under D-Pad (no ugly wireframe circle!)
        let wellPath = unifiedCrossPath(center: c, radius: r + 3.5, armHalf: armHalf + 3.5, corner: 10.5)
        if buttonStyle != .frostedGlass {
            ctx.saveGState()
            ctx.addPath(wellPath)
            ctx.setFillColor(skin.wellUIColor.cgColor)
            ctx.fillPath()
            ctx.restoreGState()
        }

        // Fill body based on Button Style
        switch buttonStyle {
        case .frostedGlass:
            ctx.saveGState()
            ctx.addPath(crossPath)
            ctx.setFillColor(UIColor.white.withAlphaComponent(0.18).cgColor)
            ctx.fillPath()
            ctx.addPath(crossPath)
            ctx.setStrokeColor(UIColor.white.withAlphaComponent(0.42).cgColor)
            ctx.setLineWidth(1.4)
            ctx.strokePath()
            ctx.restoreGState()

        case .cyberNeon:
            ctx.saveGState()
            ctx.setShadow(offset: .zero, blur: 10, color: skin.accentUIColor.withAlphaComponent(0.45).cgColor)
            ctx.addPath(crossPath)
            ctx.setFillColor(UIColor(white: 0.05, alpha: 0.94).cgColor)
            ctx.fillPath()
            ctx.addPath(crossPath)
            ctx.setStrokeColor(skin.accentUIColor.cgColor)
            ctx.setLineWidth(1.8)
            ctx.strokePath()
            ctx.restoreGState()

        default:
            // DSi Matte 3D & SNES 4-Color 3D molded cross
            ctx.saveGState()
            ctx.setShadow(offset: CGSize(width: 0, height: 3), blur: 6, color: UIColor.black.withAlphaComponent(0.38).cgColor)
            ctx.addPath(crossPath)
            ctx.setFillColor(skin.buttonBottomUIColor.cgColor)
            ctx.fillPath()
            ctx.restoreGState()

            drawVerticalGradient(ctx: ctx, rect: crossRect, top: skin.buttonTopUIColor, bottom: skin.buttonBottomUIColor, clipPath: crossPath)
            ctx.saveGState()
            ctx.addPath(crossPath)
            ctx.setStrokeColor((skin.isLightShell ? UIColor.black.withAlphaComponent(0.14) : UIColor.white.withAlphaComponent(0.16)).cgColor)
            ctx.setLineWidth(1.0)
            ctx.strokePath()
            ctx.restoreGState()
        }

        // Authentic Nintendo DSi / DS Lite directional ridge bars (illuminated on active press!)
        let barThick = max(4.0, r * 0.082)
        let barLen = r * 0.34
        let armOffset = r * 0.62
        let bars: [(UInt32, CGRect)] = [
            (Self.bitUp, CGRect(x: c.x - barThick * 0.5, y: c.y - armOffset - barLen * 0.5, width: barThick, height: barLen)),
            (Self.bitDown, CGRect(x: c.x - barThick * 0.5, y: c.y + armOffset - barLen * 0.5, width: barThick, height: barLen)),
            (Self.bitLeft, CGRect(x: c.x - armOffset - barLen * 0.5, y: c.y - barThick * 0.5, width: barLen, height: barThick)),
            (Self.bitRight, CGRect(x: c.x + armOffset - barLen * 0.5, y: c.y - barThick * 0.5, width: barLen, height: barThick)),
        ]

        for (bit, barRect) in bars {
            let active = (combinedMask & bit) != 0
            let barPath = UIBezierPath(roundedRect: barRect, cornerRadius: barThick * 0.5)
            ctx.saveGState()
            if active {
                ctx.setShadow(offset: .zero, blur: 10, color: skin.accentUIColor.cgColor)
                ctx.setFillColor(skin.accentUIColor.cgColor)
            } else {
                let idleCol = skin.isLightShell ? UIColor.black.withAlphaComponent(0.28) : UIColor.white.withAlphaComponent(0.50)
                ctx.setFillColor(idleCol.cgColor)
            }
            barPath.fill()
            ctx.restoreGState()
        }

        // Subtle concave center thumb pivot
        let pivotR = armHalf * 0.42
        let pivotRect = CGRect(x: c.x - pivotR, y: c.y - pivotR, width: pivotR * 2, height: pivotR * 2)
        ctx.setFillColor((skin.isLightShell ? UIColor.black.withAlphaComponent(0.08) : UIColor.black.withAlphaComponent(0.26)).cgColor)
        ctx.fillEllipse(in: pivotRect)
    }

    private func drawSculptedABXY(ctx: CGContext, geo: ComputedConsoleGeometry) {
        for fb in abxyCenters(geo: geo) {
            let active = (combinedMask & fb.bit) != 0
            let baseR = geo.abxyButtonRadius
            let br = baseR * (active ? 0.93 : 1.0)
            let wellRect = CGRect(x: fb.center.x - baseR - 2.5, y: fb.center.y - baseR - 2.5, width: (baseR + 2.5) * 2, height: (baseR + 2.5) * 2)
            let rect = CGRect(x: fb.center.x - br, y: fb.center.y - br, width: br * 2, height: br * 2)

            if buttonStyle != .frostedGlass {
                ctx.setFillColor(skin.wellUIColor.cgColor)
                ctx.fillEllipse(in: wellRect)
            }

            var labelColor = skin.buttonLabelUIColor
            switch buttonStyle {
            case .snesColor3D:
                let topCol = active ? fb.snesColor : fb.snesColor.withAlphaComponent(0.95)
                let botCol = fb.snesColor.withAlphaComponent(0.68)
                let clip = UIBezierPath(ovalIn: rect).cgPath
                ctx.saveGState()
                ctx.setShadow(offset: CGSize(width: 0, height: active ? 1 : 3), blur: active ? 10 : 6, color: (active ? fb.snesColor : UIColor.black.withAlphaComponent(0.45)).cgColor)
                ctx.setFillColor(topCol.cgColor)
                ctx.fillEllipse(in: rect)
                ctx.restoreGState()
                drawVerticalGradient(ctx: ctx, rect: rect, top: topCol, bottom: botCol, clipPath: clip)
                // Glossy top crescent highlight
                ctx.setFillColor(UIColor.white.withAlphaComponent(0.24).cgColor)
                ctx.fillEllipse(in: CGRect(x: rect.minX + br * 0.35, y: rect.minY + br * 0.14, width: br * 1.3, height: br * 0.6))
                labelColor = .white

            case .frostedGlass:
                ctx.setFillColor((active ? skin.accentUIColor.withAlphaComponent(0.65) : UIColor.white.withAlphaComponent(0.18)).cgColor)
                ctx.fillEllipse(in: rect)
                ctx.setStrokeColor(UIColor.white.withAlphaComponent(active ? 0.95 : 0.45).cgColor)
                ctx.setLineWidth(1.4)
                ctx.strokeEllipse(in: rect.insetBy(dx: 0.7, dy: 0.7))
                labelColor = .white

            case .cyberNeon:
                ctx.saveGState()
                ctx.setShadow(offset: .zero, blur: active ? 14 : 7, color: fb.snesColor.withAlphaComponent(0.85).cgColor)
                ctx.setFillColor((active ? fb.snesColor.withAlphaComponent(0.75) : UIColor(white: 0.05, alpha: 0.94)).cgColor)
                ctx.fillEllipse(in: rect)
                ctx.restoreGState()
                ctx.setStrokeColor((active ? UIColor.white : fb.snesColor).cgColor)
                ctx.setLineWidth(active ? 2.2 : 1.8)
                ctx.strokeEllipse(in: rect.insetBy(dx: 0.9, dy: 0.9))
                labelColor = active ? .white : fb.snesColor

            default:
                // Authentic DSi / Delta Matte 3D Convex Button
                let clip = UIBezierPath(ovalIn: rect).cgPath
                ctx.saveGState()
                ctx.setShadow(offset: CGSize(width: 0, height: active ? 1 : 3), blur: active ? 10 : 6, color: (active ? skin.accentUIColor : UIColor.black.withAlphaComponent(0.42)).cgColor)
                ctx.setFillColor(skin.buttonBottomUIColor.cgColor)
                ctx.fillEllipse(in: rect)
                ctx.restoreGState()

                drawVerticalGradient(
                    ctx: ctx,
                    rect: rect,
                    top: active ? skin.accentUIColor : skin.buttonTopUIColor,
                    bottom: active ? skin.accentUIColor.withAlphaComponent(0.75) : skin.buttonBottomUIColor,
                    clipPath: clip
                )
                ctx.setStrokeColor((skin.isLightShell ? UIColor.black.withAlphaComponent(0.14) : UIColor.white.withAlphaComponent(0.18)).cgColor)
                ctx.setLineWidth(1.0)
                ctx.strokeEllipse(in: rect.insetBy(dx: 0.5, dy: 0.5))
                labelColor = active ? .white : skin.buttonLabelUIColor
            }

            let font = UIFont.systemFont(ofSize: max(18, br * 0.80), weight: .bold)
            let attrs: [NSAttributedString.Key: Any] = [.font: font, .foregroundColor: labelColor]
            let ns = fb.label as NSString
            let sz = ns.size(withAttributes: attrs)
            ns.draw(at: CGPoint(x: fb.center.x - sz.width * 0.5, y: fb.center.y - sz.height * 0.5), withAttributes: attrs)
        }
    }

    /// Authentic melonDS Template Renderer using genuine `MelonDPad`, `MelonABXY`, `MelonL`, `MelonR` textures!
    private func drawMelonAuthenticControls(ctx: CGContext, geo: ComputedConsoleGeometry) {
        let baseTint = skin.isLightShell ? UIColor(white: 0.35, alpha: 0.85) : UIColor.white.withAlphaComponent(0.72)

        // 1. melonDS D-Pad sprite + active direction highlight
        let dpadRect = CGRect(x: geo.dpadCenter.x - geo.dpadRadius, y: geo.dpadCenter.y - geo.dpadRadius, width: geo.dpadRadius * 2, height: geo.dpadRadius * 2)
        if let img = melonDpadImage {
            baseTint.setFill()
            img.draw(in: dpadRect)
        }
        // Subtle glow dot on pressed directions
        let dirOffsets: [(UInt32, CGPoint)] = [
            (Self.bitUp, CGPoint(x: 0, y: -geo.dpadRadius * 0.62)),
            (Self.bitDown, CGPoint(x: 0, y: geo.dpadRadius * 0.62)),
            (Self.bitLeft, CGPoint(x: -geo.dpadRadius * 0.62, y: 0)),
            (Self.bitRight, CGPoint(x: geo.dpadRadius * 0.62, y: 0)),
        ]
        for (bit, off) in dirOffsets where (combinedMask & bit) != 0 {
            let glowR = geo.dpadRadius * 0.28
            ctx.setFillColor(skin.accentUIColor.withAlphaComponent(0.55).cgColor)
            ctx.fillEllipse(in: CGRect(x: geo.dpadCenter.x + off.x - glowR, y: geo.dpadCenter.y + off.y - glowR, width: glowR * 2, height: glowR * 2))
        }

        // 2. melonDS ABXY sprite + active glow
        let abxyRect = CGRect(x: geo.abxyCenter.x - geo.abxyRadius, y: geo.abxyCenter.y - geo.abxyRadius, width: geo.abxyRadius * 2, height: geo.abxyRadius * 2)
        if let img = melonAbxyImage {
            baseTint.setFill()
            img.draw(in: abxyRect)
        }
        for fb in abxyCenters(geo: geo) where (combinedMask & fb.bit) != 0 {
            let r = geo.abxyButtonRadius * 0.96
            ctx.setFillColor(skin.accentUIColor.withAlphaComponent(0.52).cgColor)
            ctx.fillEllipse(in: CGRect(x: fb.center.x - r, y: fb.center.y - r, width: r * 2, height: r * 2))
        }

        // 3. melonDS L / R corner bumpers
        let lTint = (combinedMask & Self.bitL) != 0 ? skin.accentUIColor : baseTint
        if let img = melonLImage {
            lTint.setFill()
            img.draw(in: geo.lFrame)
        }
        let rTint = (combinedMask & Self.bitR) != 0 ? skin.accentUIColor : baseTint
        if let img = melonRImage {
            rTint.setFill()
            img.draw(in: geo.rFrame)
        }
    }

    private func drawShoulderTrigger(ctx: CGContext, frame: CGRect, title: String, isLeft: Bool, active: Bool) {
        let r = active ? frame.insetBy(dx: 1.5, dy: 1.0) : frame
        let corners: UIRectCorner = isLeft ? [.topLeft, .bottomRight, .topRight, .bottomLeft] : [.topRight, .bottomLeft, .topLeft, .bottomRight]
        let path = UIBezierPath(roundedRect: r, byRoundingCorners: corners, cornerRadii: CGSize(width: r.height * 0.48, height: r.height * 0.48))

        if buttonStyle == .frostedGlass {
            ctx.setFillColor((active ? skin.accentUIColor.withAlphaComponent(0.65) : UIColor.white.withAlphaComponent(0.16)).cgColor)
            path.fill()
            ctx.setStrokeColor(UIColor.white.withAlphaComponent(0.42).cgColor)
            path.lineWidth = 1.2
            path.stroke()
        } else if buttonStyle == .cyberNeon {
            ctx.setFillColor((active ? skin.accentUIColor.withAlphaComponent(0.65) : UIColor(white: 0.05, alpha: 0.94)).cgColor)
            path.fill()
            ctx.setStrokeColor(skin.accentUIColor.cgColor)
            path.lineWidth = 1.5
            path.stroke()
        } else {
            ctx.saveGState()
            ctx.setShadow(offset: CGSize(width: 0, height: 2), blur: 5, color: UIColor.black.withAlphaComponent(0.35).cgColor)
            ctx.setFillColor(skin.buttonBottomUIColor.cgColor)
            path.fill()
            ctx.restoreGState()
            drawVerticalGradient(
                ctx: ctx,
                rect: r,
                top: active ? skin.accentUIColor : skin.buttonTopUIColor,
                bottom: active ? skin.accentUIColor.withAlphaComponent(0.72) : skin.buttonBottomUIColor,
                clipPath: path.cgPath
            )
            ctx.setStrokeColor((skin.isLightShell ? UIColor.black.withAlphaComponent(0.15) : UIColor.white.withAlphaComponent(0.16)).cgColor)
            path.lineWidth = 1.0
            path.stroke()
        }

        let labelCol: UIColor = (active || buttonStyle == .frostedGlass || buttonStyle == .cyberNeon) ? .white : skin.buttonLabelUIColor
        let attrs: [NSAttributedString.Key: Any] = [.font: UIFont.systemFont(ofSize: 14, weight: .heavy), .foregroundColor: labelCol]
        let ns = title as NSString
        let sz = ns.size(withAttributes: attrs)
        ns.draw(at: CGPoint(x: r.midX - sz.width * 0.5, y: r.midY - sz.height * 0.5), withAttributes: attrs)
    }

    private func drawSystemPill(ctx: CGContext, frame: CGRect, title: String, active: Bool, highlightColor: UIColor?) {
        let r = active ? frame.insetBy(dx: 1.0, dy: 0.8) : frame
        let path = UIBezierPath(roundedRect: r, cornerRadius: r.height * 0.5)
        let activeTint = highlightColor ?? skin.accentUIColor

        if active {
            ctx.setFillColor(activeTint.cgColor)
            path.fill()
        } else if buttonStyle == .frostedGlass || buttonStyle == .melonAuthentic {
            ctx.setFillColor(UIColor.white.withAlphaComponent(0.15).cgColor)
            path.fill()
            ctx.setStrokeColor(UIColor.white.withAlphaComponent(0.32).cgColor)
            path.lineWidth = 1.0
            path.stroke()
        } else if buttonStyle == .cyberNeon {
            ctx.setFillColor(UIColor(white: 0.06, alpha: 0.94).cgColor)
            path.fill()
            ctx.setStrokeColor((highlightColor ?? skin.accentUIColor).withAlphaComponent(0.75).cgColor)
            path.lineWidth = 1.2
            path.stroke()
        } else {
            drawVerticalGradient(ctx: ctx, rect: r, top: skin.buttonTopUIColor, bottom: skin.buttonBottomUIColor, clipPath: path.cgPath)
            ctx.setStrokeColor((skin.isLightShell ? UIColor.black.withAlphaComponent(0.16) : UIColor.white.withAlphaComponent(0.14)).cgColor)
            path.lineWidth = 1.0
            path.stroke()
        }

        let labelCol: UIColor = active
            ? .black
            : ((buttonStyle == .frostedGlass || buttonStyle == .melonAuthentic || buttonStyle == .cyberNeon) ? UIColor.white.withAlphaComponent(0.88) : skin.buttonLabelUIColor.withAlphaComponent(0.85))
        let attrs: [NSAttributedString.Key: Any] = [.font: UIFont.systemFont(ofSize: 9.5, weight: .heavy), .foregroundColor: labelCol]
        let ns = title as NSString
        let sz = ns.size(withAttributes: attrs)
        ns.draw(at: CGPoint(x: r.midX - sz.width * 0.5, y: r.midY - sz.height * 0.5), withAttributes: attrs)
    }

    private func drawEditModeGuides(ctx: CGContext, geo: ComputedConsoleGeometry) {
        let items: [(DraggableLayoutElement, CGRect)] = [
            (.topScreen, geo.topScreenFrame),
            (.bottomScreen, geo.bottomScreenFrame),
            (.dpad, CGRect(x: geo.dpadCenter.x - geo.dpadRadius, y: geo.dpadCenter.y - geo.dpadRadius, width: geo.dpadRadius * 2, height: geo.dpadRadius * 2)),
            (.abxy, CGRect(x: geo.abxyCenter.x - geo.abxyRadius, y: geo.abxyCenter.y - geo.abxyRadius, width: geo.abxyRadius * 2, height: geo.abxyRadius * 2)),
            (.shoulderL, geo.lFrame),
            (.shoulderR, geo.rFrame),
            (.startSelect, geo.startSelectBounds),
        ]

        for (elem, box) in items {
            let isSelected = (draggingElement == elem)
            let strokeColor = isSelected ? UIColor.systemYellow : skin.accentUIColor
            let path = UIBezierPath(roundedRect: box.insetBy(dx: -2, dy: -2), cornerRadius: 8)
            ctx.saveGState()
            ctx.setStrokeColor(strokeColor.cgColor)
            ctx.setLineWidth(isSelected ? 2.5 : 1.6)
            ctx.setLineDash(phase: 0, lengths: [6, 4])
            path.stroke()
            ctx.restoreGState()

            let tag = "✥ \(elem.displayLabel)" as NSString
            let attrs: [NSAttributedString.Key: Any] = [.font: UIFont.systemFont(ofSize: 10, weight: .heavy), .foregroundColor: UIColor.white]
            let sz = tag.size(withAttributes: attrs)
            let badgeRect = CGRect(x: box.midX - (sz.width + 10) * 0.5, y: max(8, box.minY + 6), width: sz.width + 10, height: sz.height + 4)
            let badgePath = UIBezierPath(roundedRect: badgeRect, cornerRadius: 6)
            ctx.setFillColor((isSelected ? UIColor.systemOrange : UIColor.black.withAlphaComponent(0.78)).cgColor)
            badgePath.fill()
            tag.draw(at: CGPoint(x: badgeRect.minX + 5, y: badgeRect.minY + 2), withAttributes: attrs)
        }
    }
}
