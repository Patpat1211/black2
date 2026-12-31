#pragma once

#include "CoopMemoryBridge.h"
#include "LegendRomConstants.h"

#include <cstdint>
#include <memory>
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

// Unified iOS/Android C++ facade wrapping melonDS (ENABLE_JIT=OFF Cached Interpreter) + CoopMemoryBridge
class MelonDSiOSBridge {
public:
    static constexpr int kScreenWidth = 256;
    static constexpr int kScreenHeight = 192;
    static constexpr int kAudioSampleRate = 32768;

    explicit MelonDSiOSBridge(PlatformKind platform = PlatformKind::iOS);
    ~MelonDSiOSBridge();

    RomVerificationInfo InspectRomFile(const std::string& romPath) const;

    // Loads ROM into melonDS core; if applyInMemoryCoopHook is true, patches ArenaHi (0x023A83A0 -> 0x023A7800)
    // in memory ONLY without modifying the user's .nds file on disk.
    bool LoadRom(const std::string& romPath, const std::string& savePath, bool applyInMemoryCoopHook);
    void UnloadRom();
    bool IsRunning() const { return romLoaded_; }

    // Runs 1 frame (or N frames when fast-forward is enabled) and invokes CoopMemoryBridge::OnVBlankFrame().
    void RunFrame();

    // Dual-screen RGBA8888 buffers (256x192 each) for Metal / CoreGraphics rendering
    const uint32_t* TopScreenBuffer() const { return topFramebuffer_.data(); }
    const uint32_t* BottomScreenBuffer() const { return bottomFramebuffer_.data(); }

    // Audio output (interleaved 16-bit stereo PCM)
    size_t ReadAudioSamples(int16_t* outInterleavedStereo, size_t maxFrames);

    // Input controls
    void SetButtonMask(uint32_t pressedMask);
    void TouchScreen(uint16_t x, uint16_t y);
    void ReleaseTouch();
    void SetFastForwardMultiplier(int multiplier); // 1, 2, or 3

    // Save & Save State management (Save States auto-locked while Co-op/Online is active)
    bool FlushBatterySave();
    bool SaveStateToFile(const std::string& statePath, std::string& outError);
    bool LoadStateFromFile(const std::string& statePath, std::string& outError);
    bool IsSaveStateAllowed() const;

    // Real-time Co-op API
    CoopMemoryBridge& Coop() { return coopBridge_; }
    const CoopMemoryBridge& Coop() const { return coopBridge_; }

private:
    struct MelonImpl;
    std::unique_ptr<MelonImpl> impl_;

    PlatformKind platform_;
    CoopMemoryBridge coopBridge_;
    bool romLoaded_ = false;
    bool inMemoryCoopHookApplied_ = false;
    uint32_t frameCounter_ = 0;
    uint32_t buttonMask_ = 0;
    int fastForwardMultiplier_ = 1;
    std::string savePath_;

    std::vector<uint32_t> topFramebuffer_;
    std::vector<uint32_t> bottomFramebuffer_;
};

} // namespace legend
