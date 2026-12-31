import SwiftUI

struct TouchControllerOverlay: View {
    let onMaskChanged: (UInt32) -> Void
    let onToggleFastForward: () -> Void
    let fastForwardActive: Bool

    @State private var activeMask: UInt32 = 0

    // Bit positions match legend::DsButtonBit in MelonDSiOSBridge.h
    private let bitA: UInt32      = 1 << 0
    private let bitB: UInt32      = 1 << 1
    private let bitSelect: UInt32 = 1 << 2
    private let bitStart: UInt32  = 1 << 3
    private let bitRight: UInt32  = 1 << 4
    private let bitLeft: UInt32   = 1 << 5
    private let bitUp: UInt32     = 1 << 6
    private let bitDown: UInt32   = 1 << 7
    private let bitR: UInt32      = 1 << 8
    private let bitL: UInt32      = 1 << 9
    private let bitX: UInt32      = 1 << 10
    private let bitY: UInt32      = 1 << 11

    var body: some View {
        VStack(spacing: 6) {
            HStack {
                shoulderButton("L", bit: bitL)
                Spacer()
                Button(action: onToggleFastForward) {
                    Label(fastForwardActive ? "FF ON" : "FF", systemImage: "forward.fill")
                        .font(.caption.bold())
                        .padding(.horizontal, 12)
                        .padding(.vertical, 6)
                        .background(fastForwardActive ? Color.orange : Color.white.opacity(0.14), in: Capsule())
                }
                Spacer()
                shoulderButton("R", bit: bitR)
            }
            .padding(.horizontal, 14)

            HStack {
                // D-Pad
                VStack(spacing: 4) {
                    padButton("▲", bit: bitUp)
                    HStack(spacing: 34) {
                        padButton("◀", bit: bitLeft)
                        padButton("▶", bit: bitRight)
                    }
                    padButton("▼", bit: bitDown)
                }

                Spacer()

                VStack(spacing: 8) {
                    smallPillButton("SELECT", bit: bitSelect)
                    smallPillButton("START", bit: bitStart)
                }

                Spacer()

                // Face Buttons (X / Y / A / B)
                VStack(spacing: 4) {
                    faceButton("X", bit: bitX, tint: .blue)
                    HStack(spacing: 34) {
                        faceButton("Y", bit: bitY, tint: .green)
                        faceButton("A", bit: bitA, tint: .red)
                    }
                    faceButton("B", bit: bitB, tint: .yellow)
                }
            }
            .padding(.horizontal, 18)
        }
        .foregroundStyle(.white)
    }

    private func setBit(_ bit: UInt32, pressed: Bool) {
        let updated = pressed ? (activeMask | bit) : (activeMask & ~bit)
        if updated != activeMask {
            activeMask = updated
            onMaskChanged(updated)
        }
    }

    private func padButton(_ title: String, bit: UInt32) -> some View {
        Text(title)
            .font(.headline)
            .frame(width: 40, height: 38)
            .background((activeMask & bit) != 0 ? Color.cyan.opacity(0.55) : Color.white.opacity(0.14), in: RoundedRectangle(cornerRadius: 8))
            .gesture(
                DragGesture(minimumDistance: 0)
                    .onChanged { _ in setBit(bit, pressed: true) }
                    .onEnded { _ in setBit(bit, pressed: false) }
            )
    }

    private func faceButton(_ title: String, bit: UInt32, tint: Color) -> some View {
        Text(title)
            .font(.headline.bold())
            .frame(width: 42, height: 40)
            .background((activeMask & bit) != 0 ? tint.opacity(0.75) : tint.opacity(0.28), in: Circle())
            .gesture(
                DragGesture(minimumDistance: 0)
                    .onChanged { _ in setBit(bit, pressed: true) }
                    .onEnded { _ in setBit(bit, pressed: false) }
            )
    }

    private func shoulderButton(_ title: String, bit: UInt32) -> some View {
        Text(title)
            .font(.caption.bold())
            .frame(width: 58, height: 26)
            .background((activeMask & bit) != 0 ? Color.cyan.opacity(0.55) : Color.white.opacity(0.14), in: Capsule())
            .gesture(
                DragGesture(minimumDistance: 0)
                    .onChanged { _ in setBit(bit, pressed: true) }
                    .onEnded { _ in setBit(bit, pressed: false) }
            )
    }

    private func smallPillButton(_ title: String, bit: UInt32) -> some View {
        Text(title)
            .font(.caption2.bold())
            .frame(width: 62, height: 24)
            .background((activeMask & bit) != 0 ? Color.cyan.opacity(0.55) : Color.white.opacity(0.12), in: Capsule())
            .gesture(
                DragGesture(minimumDistance: 0)
                    .onChanged { _ in setBit(bit, pressed: true) }
                    .onEnded { _ in setBit(bit, pressed: false) }
            )
    }
}
