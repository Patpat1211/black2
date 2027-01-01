import GameController
import SwiftUI
import UIKit

/// Native UIKit Multi-Touch Gamepad + Live Drag-and-Drop Layout Canvas + Hardware GCController Support.
/// Solves all SwiftUI DragGesture hit-test / multi-touch / system edge delay issues with 0ms UIKit touches!
struct TouchControllerOverlay: UIViewRepresentable {
    let geometry: ComputedConsoleGeometry
    let skin: ConsoleSkinTheme
    let buttonOpacity: Double
    let hapticsEnabled: Bool
    let hapticStrength: Int
    let isEditingLayout: Bool
    let onMaskChanged: (UInt32) -> Void
    let onDragElement: (DraggableLayoutElement, CGFloat, CGFloat) -> Void

    func makeUIView(context: Context) -> NativeGamepadCanvasView {
        let view = NativeGamepadCanvasView()
        view.onMaskChanged = onMaskChanged
        view.onDragElement = onDragElement
        view.updateConfiguration(
            geometry: geometry,
            skin: skin,
            buttonOpacity: buttonOpacity,
            hapticsEnabled: hapticsEnabled,
            hapticStrength: hapticStrength,
            isEditingLayout: isEditingLayout
        )
        return view
    }

    func updateUIView(_ uiView: NativeGamepadCanvasView, context: Context) {
        uiView.onMaskChanged = onMaskChanged
        uiView.onDragElement = onDragElement
        uiView.updateConfiguration(
            geometry: geometry,
            skin: skin,
            buttonOpacity: buttonOpacity,
            hapticsEnabled: hapticsEnabled,
            hapticStrength: hapticStrength,
            isEditingLayout: isEditingLayout
        )
    }
}

final class NativeGamepadCanvasView: UIView {
    // Bit positions match legend::DsButtonBit in MelonDSiOSBridge.h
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
    var onDragElement: ((DraggableLayoutElement, CGFloat, CGFloat) -> Void)?

    private var consoleGeometry: ComputedConsoleGeometry?
    private var skin: ConsoleSkinTheme = .obsidianCyber
    private var buttonOpacity: CGFloat = 0.90
    private var hapticsEnabled: Bool = true
    private var hapticStrength: Int = 1
    private var isEditingLayout: Bool = false

    private var activeTouches = Set<UITouch>()
    private var touchMask: UInt32 = 0
    private var hardwareMask: UInt32 = 0
    private var combinedMask: UInt32 = 0

    // Live Drag Mode tracking
    private var draggingTouch: UITouch?
    private var draggingElement: DraggableLayoutElement?
    private var lastDragPoint: CGPoint = .zero

    private var lightImpact = UIImpactFeedbackGenerator(style: .light)
    private var mediumImpact = UIImpactFeedbackGenerator(style: .medium)
    private var rigidImpact = UIImpactFeedbackGenerator(style: .rigid)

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
        buttonOpacity: Double,
        hapticsEnabled: Bool,
        hapticStrength: Int,
        isEditingLayout: Bool
    ) {
        let changed =
            self.consoleGeometry != geometry ||
            self.skin != skin ||
            abs(self.buttonOpacity - CGFloat(buttonOpacity)) > 0.005 ||
            self.isEditingLayout != isEditingLayout

        self.consoleGeometry = geometry
        self.skin = skin
        self.buttonOpacity = CGFloat(min(max(buttonOpacity, 0.20), 1.0))
        self.hapticsEnabled = hapticsEnabled
        self.hapticStrength = hapticStrength

        if self.isEditingLayout != isEditingLayout {
            self.isEditingLayout = isEditingLayout
            activeTouches.removeAll()
            draggingTouch = nil
            draggingElement = nil
            if touchMask != 0 {
                touchMask = 0
                emitCombinedMaskIfNeeded(previousMask: combinedMask)
            }
        }

        if changed {
            setNeedsDisplay()
        }
    }

    // Pass-through hit testing: in Play Mode, touches outside control hit zones go straight to Bottom DS Touch Screen!
    override func point(inside point: CGPoint, with event: UIEvent?) -> Bool {
        guard let geo = consoleGeometry else { return false }
        if isEditingLayout {
            return hitTestEditableElement(at: point, geo: geo) != nil
        }
        return evaluateMaskForSinglePoint(point, geo: geo) != 0
    }

    // MARK: - Multi-Touch Play Mode & Live Drag Mode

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
        if isEditingLayout {
            if let dt = draggingTouch, touches.contains(dt) {
                draggingTouch = nil
                draggingElement = nil
                setNeedsDisplay()
            }
            return
        }
        for t in touches {
            activeTouches.remove(t)
        }
        recomputeTouchMask()
    }

    override func touchesCancelled(_ touches: Set<UITouch>, with event: UIEvent?) {
        touchesEnded(touches, with: event)
    }

    private func recomputeTouchMask() {
        guard let geo = consoleGeometry else { return }
        let oldCombined = combinedMask
        var newTouchMask: UInt32 = 0
        for touch in activeTouches {
            let pt = touch.location(in: self)
            newTouchMask |= evaluateMaskForSinglePoint(pt, geo: geo)
        }
        touchMask = newTouchMask
        emitCombinedMaskIfNeeded(previousMask: oldCombined)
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
        case 0:
            lightImpact.impactOccurred(intensity: 0.55)
        case 2:
            rigidImpact.impactOccurred(intensity: 0.95)
        default:
            mediumImpact.impactOccurred(intensity: 0.72)
        }
    }

    // MARK: - Forgiving Ergonomic Hit-Zone Math (8-Way D-Pad + ABXY Chords + Bumpers)

    private func abxyCenters(geo: ComputedConsoleGeometry) -> [(bit: UInt32, label: String, center: CGPoint, accent: UIColor)] {
        let spread = geo.abxyRadius * 0.64
        let c = geo.abxyCenter
        return [
            (Self.bitX, "X", CGPoint(x: c.x, y: c.y - spread), UIColor(red: 0.30, green: 0.65, blue: 1.00, alpha: 1)),
            (Self.bitB, "B", CGPoint(x: c.x, y: c.y + spread), UIColor(red: 1.00, green: 0.78, blue: 0.22, alpha: 1)),
            (Self.bitY, "Y", CGPoint(x: c.x - spread, y: c.y), UIColor(red: 0.24, green: 0.88, blue: 0.58, alpha: 1)),
            (Self.bitA, "A", CGPoint(x: c.x + spread, y: c.y), UIColor(red: 1.00, green: 0.34, blue: 0.38, alpha: 1)),
        ]
    }

    private func evaluateMaskForSinglePoint(_ pt: CGPoint, geo: ComputedConsoleGeometry) -> UInt32 {
        var mask: UInt32 = 0

        // 1. 8-Way Sculpted D-Pad (generous 1.32x outer halo, small 0.16x center deadzone)
        let dx = pt.x - geo.dpadCenter.x
        let dy = pt.y - geo.dpadCenter.y
        let dist = hypot(dx, dy)
        let dpadOuter = geo.dpadRadius * 1.34
        let dpadDeadzone = geo.dpadRadius * 0.16
        if dist <= dpadOuter && dist >= dpadDeadzone {
            let angle = atan2(dy, dx) * 180.0 / .pi // -180..180
            // 8 sectors with 22.5° half-width for smooth cardinal + diagonal thumb sliding
            if angle >= -67.5 && angle <= 67.5 { mask |= Self.bitRight }
            if angle >= 112.5 || angle <= -112.5 { mask |= Self.bitLeft }
            if angle >= -157.5 && angle <= -22.5 { mask |= Self.bitUp }
            if angle >= 22.5 && angle <= 157.5 { mask |= Self.bitDown }
        }

        // 2. ABXY Diamond (1.36x generous radius per button -> allows instant taps & thumb-roll chords like B+A)
        let faceButtons = abxyCenters(geo: geo)
        let hitR = geo.abxyButtonRadius * 1.36
        var hitAnyFace = false
        for fb in faceButtons {
            if hypot(pt.x - fb.center.x, pt.y - fb.center.y) <= hitR {
                mask |= fb.bit
                hitAnyFace = true
            }
        }
        // Fallback inside ABXY diamond ring: snap to nearest face button so taps in center gap still register!
        if !hitAnyFace && hypot(pt.x - geo.abxyCenter.x, pt.y - geo.abxyCenter.y) <= geo.abxyRadius * 1.24 {
            if let nearest = faceButtons.min(by: {
                hypot(pt.x - $0.center.x, pt.y - $0.center.y) < hypot(pt.x - $1.center.x, pt.y - $1.center.y)
            }) {
                mask |= nearest.bit
            }
        }

        // 3. Shoulders L / R & START / SELECT (expanded by 10pt touch margin)
        if geo.lFrame.insetBy(dx: -10, dy: -10).contains(pt) { mask |= Self.bitL }
        if geo.rFrame.insetBy(dx: -10, dy: -10).contains(pt) { mask |= Self.bitR }
        if geo.selectFrame.insetBy(dx: -8, dy: -10).contains(pt) { mask |= Self.bitSelect }
        if geo.startFrame.insetBy(dx: -8, dy: -10).contains(pt) { mask |= Self.bitStart }

        return mask
    }

    private func hitTestEditableElement(at pt: CGPoint, geo: ComputedConsoleGeometry) -> DraggableLayoutElement? {
        if hypot(pt.x - geo.dpadCenter.x, pt.y - geo.dpadCenter.y) <= geo.dpadRadius * 1.18 { return .dpad }
        if hypot(pt.x - geo.abxyCenter.x, pt.y - geo.abxyCenter.y) <= geo.abxyRadius * 1.18 { return .abxy }
        if geo.lFrame.insetBy(dx: -10, dy: -10).contains(pt) { return .shoulderL }
        if geo.rFrame.insetBy(dx: -10, dy: -10).contains(pt) { return .shoulderR }
        if geo.startSelectBounds.insetBy(dx: -8, dy: -8).contains(pt) { return .startSelect }
        if geo.topScreenFrame.contains(pt) { return .topScreen }
        if geo.bottomScreenFrame.contains(pt) { return .bottomScreen }
        return nil
    }

    // MARK: - Hardware GameController (Backbone / Xbox / PlayStation / MFi)

    private func setupHardwareControllerObservers() {
        NotificationCenter.default.addObserver(
            self,
            selector: #selector(handleControllersChanged),
            name: .GCControllerDidConnect,
            object: nil
        )
        NotificationCenter.default.addObserver(
            self,
            selector: #selector(handleControllersChanged),
            name: .GCControllerDidDisconnect,
            object: nil
        )
        attachHardwareControllers()
    }

    @objc private func handleControllersChanged() {
        attachHardwareControllers()
    }

    private func attachHardwareControllers() {
        for controller in GCController.controllers() {
            guard let gp = controller.extendedGamepad else { continue }
            gp.valueChangedHandler = { [weak self] pad, _ in
                guard let self = self else { return }
                var m: UInt32 = 0
                if pad.buttonB.isPressed { m |= Self.bitA } // Nintendo east = A
                if pad.buttonA.isPressed { m |= Self.bitB } // Nintendo south = B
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

    // MARK: - Hardware-Grade Vector Drawing

    override func draw(_ rect: CGRect) {
        guard let ctx = UIGraphicsGetCurrentContext(), let geo = consoleGeometry else { return }

        ctx.saveGState()
        ctx.setAlpha(isEditingLayout ? max(buttonOpacity, 0.85) : buttonOpacity)

        drawDPad(ctx: ctx, geo: geo)
        drawABXY(ctx: ctx, geo: geo)
        drawCapsuleButton(ctx: ctx, frame: geo.lFrame, title: "L", active: (combinedMask & Self.bitL) != 0, fontSize: 13)
        drawCapsuleButton(ctx: ctx, frame: geo.rFrame, title: "R", active: (combinedMask & Self.bitR) != 0, fontSize: 13)
        drawCapsuleButton(ctx: ctx, frame: geo.selectFrame, title: "SELECT", active: (combinedMask & Self.bitSelect) != 0, fontSize: 9.5)
        drawCapsuleButton(ctx: ctx, frame: geo.startFrame, title: "START", active: (combinedMask & Self.bitStart) != 0, fontSize: 9.5)

        ctx.restoreGState()

        if isEditingLayout {
            drawEditModeGuides(ctx: ctx, geo: geo)
        }
    }

    private func drawDPad(ctx: CGContext, geo: ComputedConsoleGeometry) {
        let c = geo.dpadCenter
        let r = geo.dpadRadius
        let armThick = r * 0.64
        let halfArm = armThick * 0.5
        let corner: CGFloat = 10

        // Subtle circular recessed socket behind cross
        let socketRect = CGRect(x: c.x - r * 1.06, y: c.y - r * 1.06, width: r * 2.12, height: r * 2.12)
        ctx.setFillColor(UIColor.black.withAlphaComponent(0.28).cgColor)
        ctx.fillEllipse(in: socketRect)
        ctx.setStrokeColor(skin.padStrokeUIColor.withAlphaComponent(0.18).cgColor)
        ctx.setLineWidth(1.0)
        ctx.strokeEllipse(in: socketRect)

        // Combined Cross Path
        let hRect = CGRect(x: c.x - r, y: c.y - halfArm, width: r * 2, height: armThick)
        let vRect = CGRect(x: c.x - halfArm, y: c.y - r, width: armThick, height: r * 2)
        let hPath = UIBezierPath(roundedRect: hRect, cornerRadius: corner)
        let vPath = UIBezierPath(roundedRect: vRect, cornerRadius: corner)

        ctx.saveGState()
        ctx.setShadow(offset: CGSize(width: 0, height: 4), blur: 10, color: UIColor.black.withAlphaComponent(0.45).cgColor)
        ctx.setFillColor(skin.padFillUIColor.cgColor)
        hPath.fill()
        vPath.fill()
        ctx.restoreGState()

        ctx.setStrokeColor(skin.padStrokeUIColor.cgColor)
        ctx.setLineWidth(1.2)
        hPath.stroke()
        vPath.stroke()

        // Active directional glow segments
        let armLen = r - halfArm * 0.55
        let dirs: [(UInt32, CGRect, CGPoint, CGFloat)] = [
            (Self.bitUp, CGRect(x: c.x - halfArm + 3, y: c.y - r + 3, width: armThick - 6, height: armLen), CGPoint(x: c.x, y: c.y - r * 0.66), -.pi / 2),
            (Self.bitDown, CGRect(x: c.x - halfArm + 3, y: c.y + halfArm * 0.55 - 3, width: armThick - 6, height: armLen), CGPoint(x: c.x, y: c.y + r * 0.66), .pi / 2),
            (Self.bitLeft, CGRect(x: c.x - r + 3, y: c.y - halfArm + 3, width: armLen, height: armThick - 6), CGPoint(x: c.x - r * 0.66, y: c.y), .pi),
            (Self.bitRight, CGRect(x: c.x + halfArm * 0.55 - 3, y: c.y - halfArm + 3, width: armLen, height: armThick - 6), CGPoint(x: c.x + r * 0.66, y: c.y), 0),
        ]

        for (bit, segRect, arrowCenter, angle) in dirs {
            let active = (combinedMask & bit) != 0
            if active {
                let glowPath = UIBezierPath(roundedRect: segRect, cornerRadius: 7)
                ctx.setFillColor(skin.accentUIColor.withAlphaComponent(0.45).cgColor)
                glowPath.fill()
            }
            // Directional triangle chevron
            ctx.saveGState()
            ctx.translateBy(x: arrowCenter.x, y: arrowCenter.y)
            ctx.rotate(by: angle)
            let tri = UIBezierPath()
            let s: CGFloat = r * 0.12
            tri.move(to: CGPoint(x: s, y: 0))
            tri.addLine(to: CGPoint(x: -s * 0.7, y: -s * 0.85))
            tri.addLine(to: CGPoint(x: -s * 0.7, y: s * 0.85))
            tri.close()
            ctx.setFillColor((active ? UIColor.white : UIColor.white.withAlphaComponent(0.45)).cgColor)
            tri.fill()
            ctx.restoreGState()
        }

        // Center pivot dimple
        let pivotR = r * 0.18
        let pivotRect = CGRect(x: c.x - pivotR, y: c.y - pivotR, width: pivotR * 2, height: pivotR * 2)
        ctx.setFillColor(UIColor.black.withAlphaComponent(0.32).cgColor)
        ctx.fillEllipse(in: pivotRect)
    }

    private func drawABXY(ctx: CGContext, geo: ComputedConsoleGeometry) {
        let c = geo.abxyCenter
        let r = geo.abxyRadius
        // Soft diamond base ring
        let baseRect = CGRect(x: c.x - r * 1.06, y: c.y - r * 1.06, width: r * 2.12, height: r * 2.12)
        ctx.setFillColor(UIColor.black.withAlphaComponent(0.24).cgColor)
        ctx.fillEllipse(in: baseRect)
        ctx.setStrokeColor(skin.padStrokeUIColor.withAlphaComponent(0.16).cgColor)
        ctx.setLineWidth(1.0)
        ctx.strokeEllipse(in: baseRect)

        for fb in abxyCenters(geo: geo) {
            let active = (combinedMask & fb.bit) != 0
            let br = geo.abxyButtonRadius * (active ? 0.93 : 1.0)
            let rect = CGRect(x: fb.center.x - br, y: fb.center.y - br, width: br * 2, height: br * 2)

            ctx.saveGState()
            if active {
                ctx.setShadow(offset: .zero, blur: 14, color: fb.accent.withAlphaComponent(0.85).cgColor)
                ctx.setFillColor(fb.accent.withAlphaComponent(0.82).cgColor)
            } else {
                ctx.setShadow(offset: CGSize(width: 0, height: 3), blur: 8, color: UIColor.black.withAlphaComponent(0.45).cgColor)
                ctx.setFillColor(skin.padFillUIColor.cgColor)
            }
            ctx.fillEllipse(in: rect)
            ctx.restoreGState()

            ctx.setStrokeColor((active ? UIColor.white : fb.accent.withAlphaComponent(0.70)).cgColor)
            ctx.setLineWidth(active ? 2.0 : 1.5)
            ctx.strokeEllipse(in: rect.insetBy(dx: 0.75, dy: 0.75))

            let font = UIFont.systemFont(ofSize: max(13, br * 0.74), weight: .bold)
            let attrs: [NSAttributedString.Key: Any] = [
                .font: font,
                .foregroundColor: active ? UIColor.white : fb.accent,
            ]
            let ns = fb.label as NSString
            let sz = ns.size(withAttributes: attrs)
            ns.draw(at: CGPoint(x: fb.center.x - sz.width * 0.5, y: fb.center.y - sz.height * 0.5), withAttributes: attrs)
        }
    }

    private func drawCapsuleButton(ctx: CGContext, frame: CGRect, title: String, active: Bool, fontSize: CGFloat) {
        let drawRect = active ? frame.insetBy(dx: 1.5, dy: 1.0) : frame
        let path = UIBezierPath(roundedRect: drawRect, cornerRadius: drawRect.height * 0.5)

        ctx.saveGState()
        if active {
            ctx.setShadow(offset: .zero, blur: 12, color: skin.accentUIColor.withAlphaComponent(0.8).cgColor)
            ctx.setFillColor(skin.accentUIColor.withAlphaComponent(0.78).cgColor)
        } else {
            ctx.setShadow(offset: CGSize(width: 0, height: 2), blur: 6, color: UIColor.black.withAlphaComponent(0.38).cgColor)
            ctx.setFillColor(skin.padFillUIColor.cgColor)
        }
        path.fill()
        ctx.restoreGState()

        ctx.setStrokeColor((active ? UIColor.white : skin.padStrokeUIColor).cgColor)
        ctx.setLineWidth(active ? 1.6 : 1.1)
        path.stroke()

        let attrs: [NSAttributedString.Key: Any] = [
            .font: UIFont.systemFont(ofSize: fontSize, weight: .bold),
            .foregroundColor: active ? UIColor.white : UIColor.white.withAlphaComponent(0.88),
        ]
        let ns = title as NSString
        let sz = ns.size(withAttributes: attrs)
        ns.draw(
            at: CGPoint(x: drawRect.midX - sz.width * 0.5, y: drawRect.midY - sz.height * 0.5),
            withAttributes: attrs
        )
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
            let path = UIBezierPath(roundedRect: box.insetBy(dx: -3, dy: -3), cornerRadius: 10)
            ctx.saveGState()
            ctx.setStrokeColor(strokeColor.cgColor)
            ctx.setLineWidth(isSelected ? 2.4 : 1.6)
            ctx.setLineDash(phase: 0, lengths: [6, 4])
            path.stroke()
            ctx.restoreGState()

            let tag = "✥ \(elem.displayLabel)" as NSString
            let attrs: [NSAttributedString.Key: Any] = [
                .font: UIFont.systemFont(ofSize: 10, weight: .heavy),
                .foregroundColor: UIColor.white,
            ]
            let sz = tag.size(withAttributes: attrs)
            let badgeRect = CGRect(
                x: box.midX - (sz.width + 10) * 0.5,
                y: max(6, box.minY - sz.height - 8),
                width: sz.width + 10,
                height: sz.height + 4
            )
            let badgePath = UIBezierPath(roundedRect: badgeRect, cornerRadius: 6)
            ctx.setFillColor((isSelected ? UIColor.systemOrange : UIColor.black.withAlphaComponent(0.75)).cgColor)
            badgePath.fill()
            tag.draw(at: CGPoint(x: badgeRect.minX + 5, y: badgeRect.minY + 2), withAttributes: attrs)
        }
    }
}
