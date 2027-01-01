import SwiftUI
import UIKit

struct DualScreenRendererRepresentable: UIViewRepresentable {
    let bridge: LegendCoreBridge
    let topScreenFrame: CGRect
    let bottomScreenFrame: CGRect
    let pixelFilterNearest: Bool
    let accentColor: UIColor
    let onFrameTick: () -> Void

    func makeUIView(context: Context) -> DualScreenHostView {
        let view = DualScreenHostView(bridge: bridge, onFrameTick: onFrameTick)
        view.applyScreenFrames(
            top: topScreenFrame,
            bottom: bottomScreenFrame,
            nearest: pixelFilterNearest,
            accentColor: accentColor
        )
        view.startDisplayLink()
        return view
    }

    func updateUIView(_ uiView: DualScreenHostView, context: Context) {
        uiView.applyScreenFrames(
            top: topScreenFrame,
            bottom: bottomScreenFrame,
            nearest: pixelFilterNearest,
            accentColor: accentColor
        )
    }

    static func dismantleUIView(_ uiView: DualScreenHostView, coordinator: ()) {
        uiView.stopDisplayLink()
    }
}

final class DualScreenHostView: UIView {
    private let bridge: LegendCoreBridge
    private let onFrameTick: () -> Void
    private let topImageView = UIImageView()
    private let bottomImageView = UIImageView()
    private let audioSpeaker = CoreAudioSpeaker()
    private let emuQueue = DispatchQueue(label: "com.patpat.legendblack2.emu", qos: .userInteractive)
    private let frameSemaphore = DispatchSemaphore(value: 1)
    private var displayLink: CADisplayLink?
    private var frameCounter: Int = 0
    private let colorSpace = CGColorSpaceCreateDeviceRGB()

    init(bridge: LegendCoreBridge, onFrameTick: @escaping () -> Void) {
        self.bridge = bridge
        self.onFrameTick = onFrameTick
        super.init(frame: .zero)
        setupViews()
    }

    required init?(coder: NSCoder) {
        fatalError("init(coder:) has not been implemented")
    }

    private func setupViews() {
        backgroundColor = .clear
        isOpaque = false
        for iv in [topImageView, bottomImageView] {
            iv.contentMode = .scaleToFill // Frame is already exact 4:3 (256x192) -> 100% accurate stylus mapping!
            iv.backgroundColor = .black
            iv.layer.cornerRadius = 8
            iv.layer.masksToBounds = true
            iv.layer.borderWidth = 1.0
            iv.layer.borderColor = UIColor.white.withAlphaComponent(0.16).cgColor
            addSubview(iv)
        }
        bottomImageView.isUserInteractionEnabled = false
        topImageView.isUserInteractionEnabled = false
    }

    func applyScreenFrames(top: CGRect, bottom: CGRect, nearest: Bool, accentColor: UIColor) {
        topImageView.frame = top
        bottomImageView.frame = bottom
        let filter: CALayerContentsFilter = nearest ? .nearest : .linear
        topImageView.layer.magnificationFilter = filter
        topImageView.layer.minificationFilter = filter
        bottomImageView.layer.magnificationFilter = filter
        bottomImageView.layer.minificationFilter = filter
        topImageView.layer.borderColor = accentColor.withAlphaComponent(0.28).cgColor
        bottomImageView.layer.borderColor = accentColor.withAlphaComponent(0.28).cgColor
    }

    func startDisplayLink() {
        stopDisplayLink()
        audioSpeaker.start(bridge: bridge)
        let link = CADisplayLink(target: self, selector: #selector(handleFrame))
        link.preferredFramesPerSecond = 60
        link.add(to: .main, forMode: .common)
        displayLink = link
    }

    func stopDisplayLink() {
        displayLink?.invalidate()
        displayLink = nil
        audioSpeaker.stop()
    }

    @objc private func handleFrame() {
        guard bridge.isRunning() else { return }
        guard frameSemaphore.wait(timeout: .now()) == .success else { return }

        emuQueue.async { [weak self] in
            guard let self = self else { return }
            defer { self.frameSemaphore.signal() }
            guard self.bridge.isRunning() else { return }

            self.bridge.runFrame()
            let topImg = self.makeImage(from: self.bridge.topScreenPixels())
            let botImg = self.makeImage(from: self.bridge.bottomScreenPixels())

            DispatchQueue.main.async {
                self.topImageView.image = topImg
                self.bottomImageView.image = botImg
                self.frameCounter += 1
                if self.frameCounter % 15 == 0 {
                    self.onFrameTick()
                }
            }
        }
    }

    private func makeImage(from pixels: UnsafePointer<UInt32>) -> UIImage? {
        let width = 256
        let height = 192
        let bytesPerRow = width * 4
        let data = Data(bytes: pixels, count: bytesPerRow * height)
        guard let provider = CGDataProvider(data: data as CFData) else { return nil }
        let bitmapInfo = CGBitmapInfo(rawValue: CGImageAlphaInfo.noneSkipFirst.rawValue | CGBitmapInfo.byteOrder32Little.rawValue)
        guard let cg = CGImage(
            width: width,
            height: height,
            bitsPerComponent: 8,
            bitsPerPixel: 32,
            bytesPerRow: bytesPerRow,
            space: colorSpace,
            bitmapInfo: bitmapInfo,
            provider: provider,
            decode: nil,
            shouldInterpolate: false,
            intent: .defaultIntent
        ) else { return nil }
        return UIImage(cgImage: cg)
    }

    // Pixel-exact DS Stylus Touch Screen Mapping on Bottom 256x192 Screen
    override func touchesBegan(_ touches: Set<UITouch>, with event: UIEvent?) {
        forwardTouch(touches.first)
    }

    override func touchesMoved(_ touches: Set<UITouch>, with event: UIEvent?) {
        forwardTouch(touches.first)
    }

    override func touchesEnded(_ touches: Set<UITouch>, with event: UIEvent?) {
        bridge.releaseTouch()
    }

    override func touchesCancelled(_ touches: Set<UITouch>, with event: UIEvent?) {
        bridge.releaseTouch()
    }

    private func forwardTouch(_ touch: UITouch?) {
        guard let touch = touch else { return }
        let pt = touch.location(in: bottomImageView)
        guard bottomImageView.bounds.contains(pt),
              bottomImageView.bounds.width > 0,
              bottomImageView.bounds.height > 0 else {
            return
        }
        let dsX = UInt16(max(0, min(255, Int((pt.x / bottomImageView.bounds.width) * 256.0))))
        let dsY = UInt16(max(0, min(191, Int((pt.y / bottomImageView.bounds.height) * 192.0))))
        bridge.touchScreenX(dsX, y: dsY)
    }
}
