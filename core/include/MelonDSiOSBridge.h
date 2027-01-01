#pragma once

#include "CoopMemoryBridge.h"
#include "LegendRomConstants.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace legend {

enum DsButtonBit : uint32_t {
    kBtnA      = 1u << 0,
    kBtnB      = 1u << 1,
    kBtnSelect = 1u << 2,
    kBtnStart  = 1u << 3,
    kBtnRight  = 1u << 4,
    kBtnLeft   = 1u << 5,
    kBtnUp     = 1u << 6,
    kBtnDown   = 1u << 7,
    kBtnR      = 1u << 8,
    kBtnL      = 1u << 9,
    kBtnX      = 1u << 10,
    kBtnY      = 1u << 11,
};

struct RomVerificationInfo {
    bool valid = false;
    std::string title;
    std::string gameCode;
    std::string sha256Hex;
    bool isLegendBlack2 = false;
    bool hasArenaHiPatch = false;
    std::string errorMessage;
};

struct BootDiagnostics {
    uint32_t frameCounter = 0;
    uint32_t arm9Pc = 0;
    uint32_t arm7Pc = 0;
    uint32_t topNonWhitePixels = 0;
    uint32_t bottomNonWhitePixels = 0;
    uint32_t topDistinctColors = 0;
    uint32_t bottomDistinctColors = 0;
    uint32_t saveWriteNotifications = 0;
    uint32_t saveDiskFlushes = 0;
    uint16_t powerControl9 = 0;
    uint32_t keyInputReg = 0x007F03FF;
    bool ndsRunning = false;
};

// Unified iOS/Android C++ facade wrapping melonDS (ENABLE_JIT=OFF Cached Interpreter) + CoopMemoryBridge
class MelonDSiOSBridge {
public:
    static constexpr int kScreenWidth = 256;
    static constexpr int kScreenHeight = 192;
    static constexpr int kAudioSampleRate = 32768;
    static constexpr uint32_t kSaveFlushDebounceFrames = 90; // ~1.5s at 60 FPS

    explicit MelonDSiOSBridge(PlatformKind platform = PlatformKind::iOS);
    ~MelonDSiOSBridge();

    RomVerificationInfo InspectRomFile(const std::string& romPath) const;

    // Loads ROM into melonDS core using a single power-of-2 allocation (512 MB instead of 1.48 GB peak).
    // applyInMemoryCoopHook defaults to true so both original and patched Legend Black 2 ROMs run live ARM9 Co-op!
    bool LoadRom(const std::string& romPath, const std::string& savePath, bool applyInMemoryCoopHook = true);
    void UnloadRom();
    bool IsRunning() const { return romLoaded_.load(std::memory_order_acquire); }

    // Runs 1 frame (or N frames when fast-forward is enabled) and invokes CoopMemoryBridge::OnVBlankFrame().
    void RunFrame();

    // Dual-screen BGRA8888 buffers (256x192 each) for Metal / CoreGraphics rendering
    const uint32_t* TopScreenBuffer() const { return topFramebuffer_.data(); }
    const uint32_t* BottomScreenBuffer() const { return bottomFramebuffer_.data(); }

    // Thread-safe audio output (interleaved 16-bit stereo PCM read from ringbuffer)
    size_t ReadAudioSamples(int16_t* outInterleavedStereo, size_t maxFrames);

    // Input controls
    void SetButtonMask(uint32_t pressedMask);
    void TouchScreen(uint16_t x, uint16_t y);
    void ReleaseTouch();
    void SetFastForwardMultiplier(int multiplier); // 1, 2, or 3
    void SetThreaded3D(bool enabled);

    // Save & Save State management (Save States auto-locked while Co-op/Online is active)
    void NotifySaveWritten(); // Called by Platform::WriteNDSSave — O(1), never blocks boot/main thread!
    bool FlushBatterySave();
    bool SaveStateToFile(const std::string& statePath, std::string& outError);
    bool LoadStateFromFile(const std::string& statePath, std::string& outError);
    bool IsSaveStateAllowed() const;

    // Diagnostics for headless boot & regression verification
    BootDiagnostics GetBootDiagnostics() const;

    // Real-time Co-op API
    CoopMemoryBridge& Coop() { return coopBridge_; }
    const CoopMemoryBridge& Coop() const { return coopBridge_; }

private:
    bool FlushBatterySaveLocked();
    void DrainAudioLocked();

    struct MelonImpl;
    std::unique_ptr<MelonImpl> impl_;

    mutable std::mutex emuMutex_;
    mutable std::mutex audioMutex_;

    PlatformKind platform_;
    CoopMemoryBridge coopBridge_;
    std::atomic<bool> romLoaded_{false};
    bool inMemoryCoopHookApplied_ = false;
    bool enableThreaded3D_ = true;
    uint32_t frameCounter_ = 0;
    std::atomic<uint32_t> buttonMask_{0};
    std::atomic<uint32_t> latchedPressMask_{0};
    std::array<uint8_t, 12> minHoldFrames_{};
    std::atomic<int> fastForwardMultiplier_{1};
    std::string savePath_;

    // Debounced battery save state (prevents 2048 synchronous 512KB rewrites during Gen 5 SPI FLASH init)
    std::atomic<bool> saveDirty_{false};
    std::atomic<uint32_t> lastSaveWriteFrame_{0};
    std::atomic<uint32_t> saveWriteNotifications_{0};
    std::atomic<uint32_t> saveDiskFlushes_{0};

    std::vector<uint32_t> topFramebuffer_;
    std::vector<uint32_t> bottomFramebuffer_;

    // Thread-safe stereo PCM ringbuffer decoupling CoreAudio real-time thread from melonDS::SPU
    static constexpr size_t kAudioRingFrames = 8192;
    std::array<int16_t, kAudioRingFrames * 2> audioRing_{};
    size_t audioReadPos_ = 0;
    size_t audioWritePos_ = 0;
    size_t audioBufferedFrames_ = 0;
};

} // namespace legend
