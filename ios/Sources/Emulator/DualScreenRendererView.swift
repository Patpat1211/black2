import SwiftUI
import UIKit

struct DualScreenRendererRepresentable: UIViewRepresentable {
    let bridge: LegendCoreBridge
    let onFrameTick: () -> Void

    func makeUIView(context: Context) -> DualScreenHostView {
        let view = DualScreenHostView(bridge: bridge, onFrameTick: onFrameTick)
        view.startDisplayLink()
        return view
    }

    func updateUIView(_ uiView: DualScreenHostView, context: Context) {}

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
        backgroundColor = .black
        for iv in [topImageView, bottomImageView] {
            iv.contentMode = .scaleAspectFit
            iv.layer.magnificationFilter = .nearest
            iv.layer.minificationFilter = .nearest
            addSubview(iv)
        }
        bottomImageView.isUserInteractionEnabled = true
    }

    override func layoutSubviews() {
        super.layoutSubviews()
        let isLandscape = bounds.width > bounds.height
        if isLandscape {
            let halfW = bounds.width * 0.5
            topImageView.frame = CGRect(x: 0, y: 0, width: halfW, height: bounds.height)
            bottomImageView.frame = CGRect(x: halfW, y: 0, width: halfW, height: bounds.height)
        } else {
            let halfH = bounds.height * 0.5
            topImageView.frame = CGRect(x: 0, y: 0, width: bounds.width, height: halfH)
            bottomImageView.frame = CGRect(x: 0, y: halfH, width: bounds.width, height: halfH)
        }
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
        // Drop display tick if previous frame is still emulating so main thread & touch UI never stall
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

    // Stylus Touch Screen Mapping on Bottom DS Screen (256x192)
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
        guard bottomImageView.bounds.contains(pt), bottomImageView.bounds.width > 0, bottomImageView.bounds.height > 0 else {
            return
        }
        let dsX = UInt16(max(0, min(255, Int((pt.x / bottomImageView.bounds.width) * 256.0))))
        let dsY = UInt16(max(0, min(191, Int((pt.y / bottomImageView.bounds.height) * 192.0))))
        bridge.touchScreenX(dsX, y: dsY)
    }
}
