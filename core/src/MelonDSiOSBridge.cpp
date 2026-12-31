#include "MelonDSiOSBridge.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <sstream>

#ifdef LEGEND_WITH_MELONDS
#include "Args.h"
#include "FreeBIOS.h"
#include "GPU.h"
#include "GPU3D_Soft.h"
#include "NDS.h"
#include "NDSCart.h"
#include "Platform.h"
#include "Savestate.h"
#include "SPI.h"
#include "SPU.h"
#endif

namespace legend {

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
    std::ifstream file(romPath, std::ios::binary);
    if (!file) {
        info.errorMessage = "Không thể mở file ROM (.nds).";
        return info;
    }

    uint8_t header[512] = {};
    file.read(reinterpret_cast<char*>(header), sizeof(header));
    if (file.gcount() < 256) {
        info.errorMessage = "File ROM quá nhỏ hoặc không hợp lệ.";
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

    uint32_t arm9Off = 0;
    std::memcpy(&arm9Off, header + 0x20, sizeof(uint32_t));
    file.seekg(static_cast<std::streamoff>(arm9Off + RomConstants::kArenaHiArm9FileOffset), std::ios::beg);
    uint32_t arenaHi = 0;
    file.read(reinterpret_cast<char*>(&arenaHi), sizeof(uint32_t));
    info.hasArenaHiPatch = (arenaHi == RomConstants::kCoopMailboxRamAddr);
    info.valid = (info.gameCode == RomConstants::kExpectedGameCode);
    if (!info.valid) {
        info.errorMessage = "ROM không phải mã IREO (Pokémon Black 2 USA / Legend Black 2).";
    }
    return info;
}

bool MelonDSiOSBridge::LoadRom(const std::string& romPath, const std::string& savePath, bool applyInMemoryCoopHook) {
    UnloadRom();
    savePath_ = savePath;

    std::ifstream file(romPath, std::ios::binary | std::ios::ate);
    if (!file) {
        return false;
    }
    const std::streamsize fileSize = file.tellg();
    if (fileSize < 512) {
        return false;
    }
    file.seekg(0, std::ios::beg);

    std::vector<uint8_t> romBytes(static_cast<size_t>(fileSize));
    if (!file.read(reinterpret_cast<char*>(romBytes.data()), fileSize)) {
        return false;
    }

    // Non-destructive in-memory Co-op ArenaHi patch: reserves 0x023A7800..0x023A839F for LBC1
    inMemoryCoopHookApplied_ = false;
    if (applyInMemoryCoopHook && romBytes.size() > RomConstants::kArm9FileOffset + RomConstants::kArenaHiArm9FileOffset + 4) {
        uint32_t arm9Off = 0;
        std::memcpy(&arm9Off, romBytes.data() + 0x20, sizeof(uint32_t));
        const size_t patchPos = static_cast<size_t>(arm9Off) + RomConstants::kArenaHiArm9FileOffset;
        if (patchPos + 4 <= romBytes.size()) {
            uint32_t currentVal = 0;
            std::memcpy(&currentVal, romBytes.data() + patchPos, sizeof(uint32_t));
            if (currentVal == RomConstants::kOriginalArenaHi) {
                const uint32_t newArenaHi = RomConstants::kCoopMailboxRamAddr;
                std::memcpy(romBytes.data() + patchPos, &newArenaHi, sizeof(uint32_t));
                inMemoryCoopHookApplied_ = true;
            }
        }
    }

    std::string gameCode(reinterpret_cast<const char*>(romBytes.data() + 12), 4);
    std::array<uint8_t, 8> romTag{};
    std::memcpy(romTag.data(), romBytes.data(), 8);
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

    auto cart = melonDS::NDSCart::ParseROM(
        romBytes.data(),
        static_cast<melonDS::u32>(romBytes.size()),
        this,
        std::move(cartArgs)
    );
    if (!cart) {
        return false;
    }

    // melonDS 1.0 NDSArgs defaults to FreeBIOS + generated Firmware + SoftRenderer (No JIT required on iOS)
    melonDS::NDSArgs args{};
    args.JIT = std::nullopt;
    args.GDB = std::nullopt;
    args.Renderer3D = std::make_unique<melonDS::SoftRenderer>();

    impl_->nds = std::make_unique<melonDS::NDS>(std::move(args), this);
    impl_->nds->SetNDSCart(std::move(cart));
    impl_->nds->Reset();
    impl_->nds->SetupDirectBoot("legend.nds");
    impl_->nds->Start();
    coopBridge_.AttachMainRam(impl_->nds->MainRAM, impl_->nds->MainRAMMaxSize);
#else
    impl_->simulatedMainRam.assign(RomConstants::kMainRamSize4MB, 0);
    coopBridge_.AttachMainRam(impl_->simulatedMainRam.data(), impl_->simulatedMainRam.size());
#endif

    romLoaded_ = true;
    frameCounter_ = 0;
    return true;
}

void MelonDSiOSBridge::UnloadRom() {
    if (!romLoaded_) {
        return;
    }
    FlushBatterySave();
    coopBridge_.AttachMainRam(nullptr, 0);
#ifdef LEGEND_WITH_MELONDS
    if (impl_->nds) {
        impl_->nds->Stop();
        impl_->nds.reset();
    }
#else
    impl_->simulatedMainRam.clear();
#endif
    romLoaded_ = false;
}

void MelonDSiOSBridge::RunFrame() {
    if (!romLoaded_) {
        return;
    }
    const int steps = std::clamp(fastForwardMultiplier_, 1, 3);
    for (int i = 0; i < steps; ++i) {
#ifdef LEGEND_WITH_MELONDS
        if (impl_->nds) {
            impl_->nds->SetKeyMask(~buttonMask_);
            impl_->nds->RunFrame();
        }
#endif
        ++frameCounter_;
        coopBridge_.OnVBlankFrame(frameCounter_);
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

size_t MelonDSiOSBridge::ReadAudioSamples(int16_t* outInterleavedStereo, size_t maxFrames) {
    if (!romLoaded_ || !outInterleavedStereo || maxFrames == 0) {
        return 0;
    }
#ifdef LEGEND_WITH_MELONDS
    if (impl_->nds) {
        return static_cast<size_t>(
            impl_->nds->SPU.ReadOutput(outInterleavedStereo, static_cast<int>(maxFrames))
        );
    }
#endif
    std::memset(outInterleavedStereo, 0, maxFrames * 2 * sizeof(int16_t));
    return maxFrames;
}

void MelonDSiOSBridge::SetButtonMask(uint32_t pressedMask) {
    buttonMask_ = pressedMask;
}

void MelonDSiOSBridge::TouchScreen(uint16_t x, uint16_t y) {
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
#ifdef LEGEND_WITH_MELONDS
    if (impl_->nds) {
        impl_->nds->ReleaseScreen();
    }
#endif
}

void MelonDSiOSBridge::SetFastForwardMultiplier(int multiplier) {
    fastForwardMultiplier_ = std::clamp(multiplier, 1, 3);
}

bool MelonDSiOSBridge::FlushBatterySave() {
    if (!romLoaded_ || savePath_.empty()) {
        return false;
    }
#ifdef LEGEND_WITH_MELONDS
    if (impl_->nds) {
        const auto* cart = impl_->nds->GetNDSCart();
        if (cart && cart->GetSaveMemory() && cart->GetSaveMemoryLength() > 0) {
            std::ofstream out(savePath_, std::ios::binary | std::ios::trunc);
            if (!out) return false;
            out.write(
                reinterpret_cast<const char*>(cart->GetSaveMemory()),
                static_cast<std::streamsize>(cart->GetSaveMemoryLength())
            );
            return out.good();
        }
    }
#endif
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

} // namespace legend
