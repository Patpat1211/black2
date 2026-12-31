import AVFoundation
import Foundation

final class CoreAudioSpeaker {
    private let engine = AVAudioEngine()
    private var sourceNode: AVAudioSourceNode?
    private weak var bridge: LegendCoreBridge?
    private var scratchBuffer = [Int16](repeating: 0, count: 4096)

    func start(bridge: LegendCoreBridge) {
        stop()
        self.bridge = bridge

        let session = AVAudioSession.sharedInstance()
        try? session.setCategory(.playback, mode: .gameChat, options: [.mixWithOthers])
        try? session.setActive(true)

        guard let format = AVAudioFormat(commonFormat: .pcmFormatFloat32, sampleRate: 32768.0, channels: 2, interleaved: false) else {
            return
        }

        let node = AVAudioSourceNode(format: format) { [weak self] _, _, frameCount, audioBufferList -> OSStatus in
            guard let self = self, let bridge = self.bridge else { return noErr }
            let frames = Int(frameCount)
            if self.scratchBuffer.count < frames * 2 {
                self.scratchBuffer = [Int16](repeating: 0, count: frames * 2)
            }
            let readFrames = Int(self.scratchBuffer.withUnsafeMutableBufferPointer { ptr -> Int32 in
                guard let base = ptr.baseAddress else { return 0 }
                return bridge.readAudioSamples(base, maxFrames: Int32(frames))
            })

            let abl = UnsafeMutableAudioBufferListPointer(audioBufferList)
            guard abl.count >= 2,
                  let left = abl[0].mData?.assumingMemoryBound(to: Float.self),
                  let right = abl[1].mData?.assumingMemoryBound(to: Float.self) else {
                return noErr
            }
            let scale: Float = 1.0 / 32768.0
            for i in 0..<frames {
                if i < readFrames {
                    left[i] = Float(self.scratchBuffer[i * 2]) * scale
                    right[i] = Float(self.scratchBuffer[i * 2 + 1]) * scale
                } else {
                    left[i] = 0
                    right[i] = 0
                }
            }
            return noErr
        }

        sourceNode = node
        engine.attach(node)
        engine.connect(node, to: engine.mainMixerNode, format: format)
        try? engine.start()
    }

    func stop() {
        engine.stop()
        if let node = sourceNode {
            engine.detach(node)
            sourceNode = nil
        }
        bridge = nil
    }
}
