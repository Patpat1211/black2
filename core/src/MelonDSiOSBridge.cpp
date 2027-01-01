#include "MelonDSiOSBridge.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>
#include <ctime>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <unordered_set>

#ifdef LEGEND_WITH_MELONDS
#include "Args.h"
#include "FreeBIOS.h"
#include "GPU.h"
#include "GPU3D_Soft.h"
#include "NDS.h"
#include "NDSCart.h"
#include "Platform.h"
#include "RTC.h"
#include "Savestate.h"
#include "SPI.h"
#include "SPI_Firmware.h"
#include "SPU.h"
#endif

namespace legend {

namespace {

uint32_t NextPowerOfTwo(uint32_t v) {
    if (v <= 0x20000u) return 0x20000u;
    v--;
    v |= v >> 1;
    v |= v >> 2;
    v |= v >> 4;
    v |= v >> 8;
    v |= v >> 16;
    return v + 1;
}

void GetCurrentLocalDateTime(int& year, int& month, int& day, int& hour, int& minute, int& second) {
    const std::time_t now = std::time(nullptr);
    std::tm localTm{};
#if defined(_WIN32)
    localtime_s(&localTm, &now);
#else
    localtime_r(&now, &localTm);
#endif
    year = localTm.tm_year + 1900;
    if (year < 2000 || year > 2099) {
        year = 2026;
    }
    month = std::clamp(localTm.tm_mon + 1, 1, 12);
    day = std::clamp(localTm.tm_mday, 1, 31);
    hour = std::clamp(localTm.tm_hour, 0, 23);
    minute = std::clamp(localTm.tm_min, 0, 59);
    second = std::clamp(localTm.tm_sec, 0, 59);
}

} // namespace

struct MelonDSiOSBridge::MelonImpl {
#ifdef LEGEND_WITH_MELONDS
    std::unique_ptr<melonDS::NDS> nds;
#else
    std::vector<uint8_t> simulatedMainRam;
#endif
};

MelonDSiOSBridge::MelonDSiOSBridge(PlatformKind platform)
    : impl_(std::make_unique<MelonImpl>()),
      platform_(platform),
      coopBridge_(platform),
      topFramebuffer_(kScreenWidth * kScreenHeight, 0xFF000000u),
      bottomFramebuffer_(kScreenWidth * kScreenHeight, 0xFF000000u) {}

MelonDSiOSBridge::~MelonDSiOSBridge() {
    UnloadRom();
}

RomVerificationInfo MelonDSiOSBridge::InspectRomFile(const std::string& romPath) const {
    RomVerificationInfo info{};
    std::ifstream file(romPath, std::ios::binary | std::ios::ate);
    if (!file) {
        info.errorMessage = "Không thể mở file ROM (.nds).";
        return info;
    }

    const std::streamsize rawSize = file.tellg();
    if (rawSize < 512) {
        info.errorMessage = "File ROM quá nhỏ hoặc không hợp lệ.";
        return info;
    }
    file.seekg(0, std::ios::beg);

    uint8_t header[512] = {};
    file.read(reinterpret_cast<char*>(header), sizeof(header));
    if (file.gcount() < 256) {
        info.errorMessage = "Không thể đọc phần đầu file ROM (.nds).";
        return info;
    }

    // Detect common compressed archive headers so users get a clear Vietnamese hint
    if ((header[0] == 'P' && header[1] == 'K' && header[2] == 0x03 && header[3] == 0x04) ||
        (header[0] == 'R' && header[1] == 'a' && header[2] == 'r' && header[3] == '!') ||
        (header[0] == '7' && header[1] == 'z' && header[2] == 0xBC && header[3] == 0xAF)) {
        info.errorMessage = "File đang ở dạng nén (.zip/.rar/.7z). Hãy giải nén ra file .nds trong ứng dụng Tệp (Files) rồi chọn lại.";
        return info;
    }

    if (rawSize < 512 * 1024) {
        info.errorMessage = "File quá nhỏ, không phải file ROM Nintendo DS (.nds).";
        return info;
    }

    uint32_t arm9Off = 0;
    uint32_t arm9Size = 0;
    std::memcpy(&arm9Off, header + 0x20, sizeof(uint32_t));
    std::memcpy(&arm9Size, header + 0x2C, sizeof(uint32_t));
    if (arm9Off < 0x4000u || arm9Size == 0 || static_cast<uint64_t>(arm9Off) + arm9Size > static_cast<uint64_t>(rawSize)) {
        info.errorMessage = "Header file không phải ROM Nintendo DS (.nds) hợp lệ.";
        return info;
    }

    info.title = std::string(reinterpret_cast<const char*>(header), 12);
    while (!info.title.empty() && (info.title.back() == '\0' || info.title.back() == ' ')) {
        info.title.pop_back();
    }
    info.gameCode = std::string(reinterpret_cast<const char*>(header + 12), 4);
    info.isLegendBlack2 =
        (info.gameCode == RomConstants::kExpectedGameCode) &&
        (info.title.find("LEGEND") != std::string::npos);

    const uint64_t arenaPos = static_cast<uint64_t>(arm9Off) + RomConstants::kArenaHiArm9FileOffset;
    if (arenaPos + 4 <= static_cast<uint64_t>(rawSize)) {
        file.seekg(static_cast<std::streamoff>(arenaPos), std::ios::beg);
        uint32_t arenaHi = 0;
        file.read(reinterpret_cast<char*>(&arenaHi), sizeof(uint32_t));
        info.hasArenaHiPatch = (arenaHi == RomConstants::kCoopMailboxRamAddr);
    }

    info.valid = true;
    return info;
}

bool MelonDSiOSBridge::LoadRom(const std::string& romPath, const std::string& savePath, bool applyInMemoryCoopHook) {
    UnloadRom();

    std::lock_guard<std::mutex> lock(emuMutex_);
    savePath_ = savePath;
    saveDirty_.store(false, std::memory_order_relaxed);
    lastSaveWriteFrame_.store(0, std::memory_order_relaxed);
    saveWriteNotifications_.store(0, std::memory_order_relaxed);
    saveDiskFlushes_.store(0, std::memory_order_relaxed);

    {
        std::lock_guard<std::mutex> audioLock(audioMutex_);
        audioReadPos_ = 0;
        audioWritePos_ = 0;
        audioBufferedFrames_ = 0;
    }

    std::ifstream file(romPath, std::ios::binary | std::ios::ate);
    if (!file) {
        return false;
    }
    const std::streamsize rawSize = file.tellg();
    if (rawSize < 512 || rawSize > 0x40000000LL) {
        return false;
    }
    file.seekg(0, std::ios::beg);

    const uint32_t fileSize = static_cast<uint32_t>(rawSize);
    const uint32_t paddedSize = NextPowerOfTwo(fileSize);

    // Single allocation directly sized to a power of 2 (512 MB for 469 MB ROM)
    // so melonDS::NDSCart::ParseROM(unique_ptr&&) does ZERO extra copies or reallocations!
    auto romBuffer = std::make_unique<uint8_t[]>(paddedSize);
    constexpr size_t kChunkSize = 4 * 1024 * 1024;
    size_t remaining = fileSize;
    size_t offset = 0;
    while (remaining > 0) {
        const size_t toRead = std::min(kChunkSize, remaining);
        if (!file.read(reinterpret_cast<char*>(romBuffer.get() + offset), static_cast<std::streamsize>(toRead))) {
            return false;
        }
        offset += toRead;
        remaining -= toRead;
    }
    if (paddedSize > fileSize) {
        std::memset(romBuffer.get() + fileSize, 0xFF, paddedSize - fileSize);
    }

    // Optional non-destructive in-memory Co-op ArenaHi patch (OFF by default for 100% pure boot)
    inMemoryCoopHookApplied_ = false;
    if (applyInMemoryCoopHook && fileSize > RomConstants::kArm9FileOffset + RomConstants::kArenaHiArm9FileOffset + 4) {
        uint32_t arm9Off = 0;
        std::memcpy(&arm9Off, romBuffer.get() + 0x20, sizeof(uint32_t));
        const size_t patchPos = static_cast<size_t>(arm9Off) + RomConstants::kArenaHiArm9FileOffset;
        if (patchPos + 4 <= fileSize) {
            uint32_t currentVal = 0;
            std::memcpy(&currentVal, romBuffer.get() + patchPos, sizeof(uint32_t));
            if (currentVal == RomConstants::kOriginalArenaHi) {
                const uint32_t newArenaHi = RomConstants::kCoopMailboxRamAddr;
                std::memcpy(romBuffer.get() + patchPos, &newArenaHi, sizeof(uint32_t));
                inMemoryCoopHookApplied_ = true;
            }
        }
    }

    std::string gameCode(reinterpret_cast<const char*>(romBuffer.get() + 12), 4);
    std::array<uint8_t, 8> romTag{};
    std::memcpy(romTag.data(), romBuffer.get(), 8);
    coopBridge_.SetRomIdentity(gameCode, romTag);

#ifdef LEGEND_WITH_MELONDS
    // Prepare optional battery save (.sav) via melonDS 1.0 NDSCartArgs
    std::optional<melonDS::NDSCart::NDSCartArgs> cartArgs = std::nullopt;
    if (!savePath.empty()) {
        std::ifstream sf(savePath, std::ios::binary | std::ios::ate);
        if (sf) {
            const auto sz = sf.tellg();
            if (sz > 0) {
                melonDS::NDSCart::NDSCartArgs cargs{};
                cargs.SRAMLength = static_cast<melonDS::u32>(sz);
                cargs.SRAM = std::make_unique<melonDS::u8[]>(cargs.SRAMLength);
                sf.seekg(0, std::ios::beg);
                sf.read(reinterpret_cast<char*>(cargs.SRAM.get()), sz);
                cartArgs = std::move(cargs);
            }
        }
    }

    // Move ownership directly into melonDS (zero extra 469 MB + 512 MB copies!)
    auto cart = melonDS::NDSCart::ParseROM(
        std::move(romBuffer),
        static_cast<melonDS::u32>(paddedSize),
        this,
        std::move(cartArgs)
    );
    if (!cart) {
        return false;
    }

    // Configure generated NDS firmware with clean English user profile & valid CRC16 checksums
    melonDS::Firmware firmware(0);
    {
        auto& userData = firmware.GetEffectiveUserData();
        const char16_t nick[] = u"LEGEND";
        userData.NameLength = 6;
        std::memset(userData.Nickname, 0, sizeof(userData.Nickname));
        std::memcpy(userData.Nickname, nick, 6 * sizeof(char16_t));
        userData.Settings &= ~static_cast<melonDS::u16>(melonDS::Firmware::Language::Reserved);
        userData.Settings |= static_cast<melonDS::u16>(melonDS::Firmware::Language::English);
        userData.BirthdayMonth = 1;
        userData.BirthdayDay = 1;
        firmware.UpdateChecksums();
    }

    auto softRenderer = std::make_unique<melonDS::SoftRenderer>();
    auto* softRendererRaw = softRenderer.get();

    // melonDS 1.0 NDSArgs: FreeBIOS + valid Firmware + SoftRenderer (No JIT required on iOS)
    melonDS::NDSArgs args{};
    args.Firmware = std::move(firmware);
    args.JIT = std::nullopt;
    args.GDB = std::nullopt;
    args.Renderer3D = std::move(softRenderer);

    // Match official melonDS EmuInstance::updateConsole() + EmuInstance::reset() exact boot order!
    impl_->nds = std::make_unique<melonDS::NDS>(std::move(args), this);
    if (enableThreaded3D_) {
        softRendererRaw->SetThreaded(true, impl_->nds->GPU);
    }

    impl_->nds->SetNDSCart(std::move(cart));
    impl_->nds->Reset();
    impl_->nds->SPI.GetPowerMan()->SetBatteryLevelOkay(true);

    int year = 2026, month = 1, day = 1, hour = 12, minute = 0, second = 0;
    GetCurrentLocalDateTime(year, month, day, hour, minute, second);
    impl_->nds->RTC.SetDateTime(year, month, day, hour, minute, second);

    impl_->nds->SetupDirectBoot("legend.nds");
    impl_->nds->Start();

    coopBridge_.AttachMainRam(impl_->nds->MainRAM, impl_->nds->MainRAMMaxSize);
#else
    impl_->simulatedMainRam.assign(RomConstants::kMainRamSize4MB, 0);
    coopBridge_.AttachMainRam(impl_->simulatedMainRam.data(), impl_->simulatedMainRam.size());
#endif

    std::fill(topFramebuffer_.begin(), topFramebuffer_.end(), 0xFF000000u);
    std::fill(bottomFramebuffer_.begin(), bottomFramebuffer_.end(), 0xFF000000u);
    buttonMask_.store(0, std::memory_order_relaxed);
    latchedPressMask_.store(0, std::memory_order_relaxed);
    minHoldFrames_.fill(0);
    frameCounter_ = 0;
    romLoaded_.store(true, std::memory_order_release);
    return true;
}

void MelonDSiOSBridge::UnloadRom() {
    std::lock_guard<std::mutex> lock(emuMutex_);
    if (!romLoaded_.load(std::memory_order_acquire)) {
        return;
    }
    FlushBatterySaveLocked();
    coopBridge_.AttachMainRam(nullptr, 0);
#ifdef LEGEND_WITH_MELONDS
    if (impl_->nds) {
        impl_->nds->Stop();
        impl_->nds.reset();
    }
#else
    impl_->simulatedMainRam.clear();
#endif
    romLoaded_.store(false, std::memory_order_release);
}

void MelonDSiOSBridge::RunFrame() {
    std::lock_guard<std::mutex> lock(emuMutex_);
    if (!romLoaded_.load(std::memory_order_acquire)) {
        return;
    }

    const int steps = std::clamp(fastForwardMultiplier_.load(std::memory_order_relaxed), 1, 3);
    for (int i = 0; i < steps; ++i) {
        const uint32_t newlyLatched = latchedPressMask_.exchange(0, std::memory_order_acq_rel);
        for (int b = 0; b < 12; ++b) {
            if ((newlyLatched & (1u << b)) != 0) {
                minHoldFrames_[b] = std::max<uint8_t>(minHoldFrames_[b], 2);
            }
        }
        uint32_t effectiveMask = buttonMask_.load(std::memory_order_acquire) & 0xFFFu;
        for (int b = 0; b < 12; ++b) {
            if (minHoldFrames_[b] > 0) {
                effectiveMask |= (1u << b);
                --minHoldFrames_[b];
            }
        }
#ifdef LEGEND_WITH_MELONDS
        if (impl_->nds) {
            impl_->nds->SetKeyMask((~effectiveMask) & 0xFFFu);
            impl_->nds->RunFrame();
            DrainAudioLocked();
        }
#endif
        ++frameCounter_;
        coopBridge_.OnVBlankFrame(frameCounter_);
    }

    // Debounced battery save flush: wait 90 quiet frames (~1.5s) after last SPI FLASH write
    // so Pokémon Black 2's 2048-page boot format does ONE 512 KB flush instead of 1.07 GB!
    if (saveDirty_.load(std::memory_order_acquire)) {
        const uint32_t lastWrite = lastSaveWriteFrame_.load(std::memory_order_relaxed);
        if (frameCounter_ >= lastWrite + kSaveFlushDebounceFrames) {
            FlushBatterySaveLocked();
        }
    }

#ifdef LEGEND_WITH_MELONDS
    if (impl_->nds) {
        const int frontBuf = impl_->nds->GPU.FrontBuffer;
        const uint32_t* topSrc = impl_->nds->GPU.Framebuffer[frontBuf][0].get();
        const uint32_t* botSrc = impl_->nds->GPU.Framebuffer[frontBuf][1].get();
        if (topSrc) {
            std::memcpy(topFramebuffer_.data(), topSrc, topFramebuffer_.size() * sizeof(uint32_t));
        }
        if (botSrc) {
            std::memcpy(bottomFramebuffer_.data(), botSrc, bottomFramebuffer_.size() * sizeof(uint32_t));
        }
    }
#endif
}

void MelonDSiOSBridge::DrainAudioLocked() {
#ifdef LEGEND_WITH_MELONDS
    if (!impl_->nds) {
        return;
    }
    int16_t tempBuf[2048 * 2];
    const int avail = impl_->nds->SPU.ReadOutput(tempBuf, 2048);
    if (avail <= 0) {
        return;
    }
    std::lock_guard<std::mutex> audioLock(audioMutex_);
    for (int i = 0; i < avail; ++i) {
        if (audioBufferedFrames_ >= kAudioRingFrames) {
            audioReadPos_ = (audioReadPos_ + 1) % kAudioRingFrames;
            --audioBufferedFrames_;
        }
        audioRing_[audioWritePos_ * 2] = tempBuf[i * 2];
        audioRing_[audioWritePos_ * 2 + 1] = tempBuf[i * 2 + 1];
        audioWritePos_ = (audioWritePos_ + 1) % kAudioRingFrames;
        ++audioBufferedFrames_;
    }
#endif
}

size_t MelonDSiOSBridge::ReadAudioSamples(int16_t* outInterleavedStereo, size_t maxFrames) {
    if (!romLoaded_.load(std::memory_order_acquire) || !outInterleavedStereo || maxFrames == 0) {
        return 0;
    }
    std::lock_guard<std::mutex> audioLock(audioMutex_);
    const size_t toCopy = std::min(maxFrames, audioBufferedFrames_);
    for (size_t i = 0; i < toCopy; ++i) {
        outInterleavedStereo[i * 2] = audioRing_[audioReadPos_ * 2];
        outInterleavedStereo[i * 2 + 1] = audioRing_[audioReadPos_ * 2 + 1];
        audioReadPos_ = (audioReadPos_ + 1) % kAudioRingFrames;
    }
    audioBufferedFrames_ -= toCopy;
    return toCopy;
}

void MelonDSiOSBridge::SetButtonMask(uint32_t pressedMask) {
    const uint32_t clean = pressedMask & 0xFFFu;
    const uint32_t prev = buttonMask_.exchange(clean, std::memory_order_acq_rel);
    const uint32_t newlyPressed = clean & ~prev;
    if (newlyPressed != 0) {
        latchedPressMask_.fetch_or(newlyPressed, std::memory_order_acq_rel);
    }
}

void MelonDSiOSBridge::TouchScreen(uint16_t x, uint16_t y) {
    std::lock_guard<std::mutex> lock(emuMutex_);
#ifdef LEGEND_WITH_MELONDS
    if (impl_->nds) {
        impl_->nds->TouchScreen(
            static_cast<uint16_t>(std::min<uint16_t>(x, kScreenWidth - 1)),
            static_cast<uint16_t>(std::min<uint16_t>(y, kScreenHeight - 1))
        );
    }
#else
    (void)x;
    (void)y;
#endif
}

void MelonDSiOSBridge::ReleaseTouch() {
    std::lock_guard<std::mutex> lock(emuMutex_);
#ifdef LEGEND_WITH_MELONDS
    if (impl_->nds) {
        impl_->nds->ReleaseScreen();
    }
#endif
}

void MelonDSiOSBridge::SetFastForwardMultiplier(int multiplier) {
    fastForwardMultiplier_.store(std::clamp(multiplier, 1, 3), std::memory_order_relaxed);
}

void MelonDSiOSBridge::SetThreaded3D(bool enabled) {
    std::lock_guard<std::mutex> lock(emuMutex_);
    enableThreaded3D_ = enabled;
}

void MelonDSiOSBridge::NotifySaveWritten() {
    saveWriteNotifications_.fetch_add(1, std::memory_order_relaxed);
    lastSaveWriteFrame_.store(frameCounter_, std::memory_order_relaxed);
    saveDirty_.store(true, std::memory_order_release);
}

bool MelonDSiOSBridge::FlushBatterySave() {
    std::lock_guard<std::mutex> lock(emuMutex_);
    return FlushBatterySaveLocked();
}

bool MelonDSiOSBridge::FlushBatterySaveLocked() {
    if (!romLoaded_.load(std::memory_order_acquire) || savePath_.empty()) {
        return false;
    }
#ifdef LEGEND_WITH_MELONDS
    if (impl_->nds) {
        const auto* cart = impl_->nds->GetNDSCart();
        if (cart && cart->GetSaveMemory() && cart->GetSaveMemoryLength() > 0) {
            const std::string tmpPath = savePath_ + ".tmp";
            {
                std::ofstream out(tmpPath, std::ios::binary | std::ios::trunc);
                if (!out) return false;
                out.write(
                    reinterpret_cast<const char*>(cart->GetSaveMemory()),
                    static_cast<std::streamsize>(cart->GetSaveMemoryLength())
                );
                if (!out.good()) return false;
            }
            std::remove(savePath_.c_str());
            if (std::rename(tmpPath.c_str(), savePath_.c_str()) != 0) {
                // Fallback direct write if atomic rename fails across paths
                std::ofstream direct(savePath_, std::ios::binary | std::ios::trunc);
                if (!direct) return false;
                direct.write(
                    reinterpret_cast<const char*>(cart->GetSaveMemory()),
                    static_cast<std::streamsize>(cart->GetSaveMemoryLength())
                );
                if (!direct.good()) return false;
            }
            saveDirty_.store(false, std::memory_order_release);
            saveDiskFlushes_.fetch_add(1, std::memory_order_relaxed);
            return true;
        }
    }
#endif
    saveDirty_.store(false, std::memory_order_release);
    return true;
}

bool MelonDSiOSBridge::IsSaveStateAllowed() const {
    return coopBridge_.IsSaveStateAllowed();
}

bool MelonDSiOSBridge::SaveStateToFile(const std::string& statePath, std::string& outError) {
    if (!IsSaveStateAllowed()) {
        outError = "Hãy thoát phiên Co-op/Online để dùng trạng thái lưu.";
        return false;
    }
    std::lock_guard<std::mutex> lock(emuMutex_);
#ifdef LEGEND_WITH_MELONDS
    if (!impl_->nds) {
        outError = "Game chưa được khởi chạy.";
        return false;
    }
    melonDS::Savestate state;
    if (!impl_->nds->DoSavestate(&state) || state.Error) {
        outError = "Không thể tạo trạng thái lưu melonDS.";
        return false;
    }
    std::ofstream out(statePath, std::ios::binary | std::ios::trunc);
    if (!out) {
        outError = "Không thể ghi file trạng thái lưu.";
        return false;
    }
    out.write(reinterpret_cast<const char*>(state.Buffer()), static_cast<std::streamsize>(state.Length()));
    return out.good();
#else
    (void)statePath;
    outError = "Build core-only không hỗ trợ SaveState.";
    return false;
#endif
}

bool MelonDSiOSBridge::LoadStateFromFile(const std::string& statePath, std::string& outError) {
    if (!IsSaveStateAllowed()) {
        outError = "Hãy thoát phiên Co-op/Online để dùng trạng thái lưu.";
        return false;
    }
    std::lock_guard<std::mutex> lock(emuMutex_);
#ifdef LEGEND_WITH_MELONDS
    if (!impl_->nds) {
        outError = "Game chưa được khởi chạy.";
        return false;
    }
    std::ifstream in(statePath, std::ios::binary | std::ios::ate);
    if (!in) {
        outError = "Không tìm thấy file trạng thái lưu.";
        return false;
    }
    const auto sz = in.tellg();
    in.seekg(0, std::ios::beg);
    std::vector<uint8_t> buf(static_cast<size_t>(sz));
    if (!in.read(reinterpret_cast<char*>(buf.data()), sz)) {
        outError = "Không thể đọc file trạng thái lưu.";
        return false;
    }
    melonDS::Savestate state(buf.data(), static_cast<uint32_t>(buf.size()), false);
    if (!impl_->nds->DoSavestate(&state) || state.Error) {
        outError = "File trạng thái lưu không khớp phiên bản.";
        return false;
    }
    return true;
#else
    (void)statePath;
    outError = "Build core-only không hỗ trợ LoadState.";
    return false;
#endif
}

BootDiagnostics MelonDSiOSBridge::GetBootDiagnostics() const {
    std::lock_guard<std::mutex> lock(emuMutex_);
    BootDiagnostics diag{};
    diag.frameCounter = frameCounter_;
    diag.saveWriteNotifications = saveWriteNotifications_.load(std::memory_order_relaxed);
    diag.saveDiskFlushes = saveDiskFlushes_.load(std::memory_order_relaxed);

    auto inspectScreen = [](const std::vector<uint32_t>& fb, uint32_t& nonWhite, uint32_t& distinctColors) {
        std::unordered_set<uint32_t> colors;
        colors.reserve(256);
        nonWhite = 0;
        for (uint32_t px : fb) {
            const uint32_t rgb = px & 0x00FFFFFFu;
            if (rgb != 0x00FFFFFFu) {
                ++nonWhite;
            }
            if (colors.size() < 4096) {
                colors.insert(rgb);
            }
        }
        distinctColors = static_cast<uint32_t>(colors.size());
    };

    inspectScreen(topFramebuffer_, diag.topNonWhitePixels, diag.topDistinctColors);
    inspectScreen(bottomFramebuffer_, diag.bottomNonWhitePixels, diag.bottomDistinctColors);

#ifdef LEGEND_WITH_MELONDS
    if (impl_->nds) {
        diag.arm9Pc = impl_->nds->ARM9.R[15];
        diag.arm7Pc = impl_->nds->ARM7.R[15];
        diag.powerControl9 = impl_->nds->PowerControl9;
        diag.keyInputReg = impl_->nds->KeyInput;
        diag.ndsRunning = romLoaded_.load(std::memory_order_acquire);
    }
#endif
    return diag;
}

} // namespace legend
