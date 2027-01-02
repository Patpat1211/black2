#include "CoopMemoryBridge.h"
#include "MelonDSiOSBridge.h"
#include "ShadowWorldManager.h"

#include <cassert>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

using namespace legend;

namespace {

void WriteBmp24(const std::string& path, const uint32_t* bgraPixels, int width, int height) {
    const int rowStride = width * 3;
    const int imageSize = rowStride * height;
    const int fileSize = 54 + imageSize;
    uint8_t header[54] = {};
    header[0] = 'B';
    header[1] = 'M';
    std::memcpy(header + 2, &fileSize, 4);
    const int pixelOffset = 54;
    std::memcpy(header + 10, &pixelOffset, 4);
    const int dibSize = 40;
    std::memcpy(header + 14, &dibSize, 4);
    std::memcpy(header + 18, &width, 4);
    const int negHeight = -height; // top-down BMP
    std::memcpy(header + 22, &negHeight, 4);
    const uint16_t planes = 1;
    const uint16_t bpp = 24;
    std::memcpy(header + 26, &planes, 2);
    std::memcpy(header + 28, &bpp, 2);
    std::memcpy(header + 34, &imageSize, 4);

    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) return;
    out.write(reinterpret_cast<const char*>(header), sizeof(header));
    std::vector<uint8_t> row(static_cast<size_t>(rowStride));
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const uint32_t px = bgraPixels[y * width + x];
            row[x * 3 + 0] = static_cast<uint8_t>(px & 0xFFu);         // B
            row[x * 3 + 1] = static_cast<uint8_t>((px >> 8) & 0xFFu);  // G
            row[x * 3 + 2] = static_cast<uint8_t>((px >> 16) & 0xFFu); // R
        }
        out.write(reinterpret_cast<const char*>(row.data()), rowStride);
    }
}

void PumpBoth(CoopMemoryBridge& host, CoopMemoryBridge& guest, uint32_t& frame, int steps = 10) {
    for (int i = 0; i < steps; ++i) {
        ++frame;
        host.OnVBlankFrame(frame);
        guest.OnVBlankFrame(frame);
        std::this_thread::sleep_for(std::chrono::milliseconds(3));
    }
}

void TestCoop3Plus3AndDifficultyScaling() {
    // 1. 6-mon Host + 6-mon Ahead Guest fighting a 6-mon Gym Leader (Cap Lv.22) -> clipped to 3 + 3 = 6!
    std::vector<BattlePokemonSnapshot> hostFull(6);
    std::vector<BattlePokemonSnapshot> guestFull(6);
    for (uint8_t i = 0; i < 6; ++i) {
        hostFull[i] = {i, static_cast<uint16_t>(495 + i), 21, 60, 60, 45, 45, 45, 45, 45, false};
        guestFull[i] = {i, static_cast<uint16_t>(448 + i), 52, 150, 150, 140, 110, 130, 135, 110, false};
    }

    auto roster = ShadowWorldManager::BuildCoopMultiBattleRoster(
        hostFull, {0, 2, 5, 1}, // intentionally pass 4 -> must enforce max 3!
        guestFull, {1, 3, 4},
        22 // Host Gym Cap Lv.22
    );
    assert(roster.hostActive3.size() == 3);
    assert(roster.guestActive3.size() == 3);
    assert(roster.combinedCount == 6);
    assert(roster.hostActive3[0].slotIndex == 0 && roster.hostActive3[1].slotIndex == 2 && roster.hostActive3[2].slotIndex == 5);
    assert(roster.levelSyncApplied);
    for (const auto& m : roster.guestActive3) {
        assert(m.level == 22);
    }

    // 2. Anti-2v1 scaling for small Route Trainer (2 mons -> reinforced to 4 mons 2v2 AI 0x87)
    std::vector<EnemyTrainerMonSpec> routeTrainer = {
        {506, 11, 10, 100, false},
        {509, 11, 10, 100, true},
    };
    auto scaledTrainer = ShadowWorldManager::ScaleEnemyRosterForCoop2P(
        routeTrainer, 1, 13, CoopDifficultyTier::BalancedCoop2P
    );
    assert(scaledTrainer.promotedToDoubleMulti);
    assert(scaledTrainer.aiFlags == RomConstants::kGen5ExpertDoubleAiFlags);
    assert(scaledTrainer.scaledParty.size() == 4);
    assert(scaledTrainer.addedReinforcementCount == 2);
    for (const auto& m : scaledTrainer.scaledParty) {
        assert(m.level <= 14 && m.ivs >= 25);
    }

    // 3. 6-Pokémon Gym Leader HardLegendCoop2P scaling -> 6 mons 2v2 Expert AI, 31 IV, +15% HP Boss Shield
    std::vector<EnemyTrainerMonSpec> gym6 = {
        {507, 20, 20, 100, false}, {572, 20, 20, 100, false}, {531, 20, 20, 100, false},
        {216, 21, 20, 100, false}, {427, 21, 20, 100, false}, {508, 22, 24, 100, true},
    };
    auto scaledGym = ShadowWorldManager::ScaleEnemyRosterForCoop2P(
        gym6, 2, 22, CoopDifficultyTier::HardLegendCoop2P
    );
    assert(scaledGym.promotedToDoubleMulti);
    assert(scaledGym.aiFlags == 0x87);
    assert(scaledGym.scaledParty.size() == 6);
    for (const auto& m : scaledGym.scaledParty) {
        assert(m.ivs == 31);
        assert(m.hpPercentBoost == 115);
        assert(m.level <= 24);
    }
    std::cout << "[PASS] C++ 3+3=6 Party Rule & 2P Co-op Difficulty Scaling\n";
}

void TestLiveUdpAvatarSyncJoinBusyAndAiFailover() {
    CoopMemoryBridge host(PlatformKind::iOS);
    CoopMemoryBridge guest(PlatformKind::Android);

    host.SetLocalTrainerName("HostNate");
    host.SetLocalCharacterProfile(0, 0x0007, 1); // Nate (Nam) + exact ROM MMdl graphicId 0x0007
    guest.SetLocalTrainerName("GuestRosa");
    guest.SetLocalCharacterProfile(1, 0x0042, 2); // Rosa (Nu) + exact ROM MMdl graphicId 0x0042

    // Host opens room while currently mid-solo-battle -> Guest must join in Standby without crashing Host!
    host.SetLocalInSoloBattle(true);
    assert(host.StartHost(0, "GYM3V3", true, true, CoopDifficultyTier::HardLegendCoop2P));
    const uint16_t hostPort = host.BoundUdpPort();
    assert(hostPort != 0);

    std::array<uint8_t, RomConstants::kEventWorkSize> guestEv{};
    ShadowWorldManager::SetEventFlag(guestEv.data(), RomConstants::kFlagKyuremCleared, true);
    ShadowWorldManager::SetEventFlag(guestEv.data(), 0x0250, true); // Ahead quest flag

    assert(guest.JoinRoom(PeerEndpoint{"127.0.0.1", hostPort}, guestEv.data(), 0xFF, 0));

    uint32_t frame = 200;
    PumpBoth(host, guest, frame, 12);

    auto hHud = host.GetHudStatus();
    auto gHud = guest.GetHudStatus();
    assert(hHud.connected && gHud.connected);
    // Exact chosen character & native ROM graphic ID synchronized both ways!
    assert(hHud.partnerTrainerGender == 1 && hHud.partnerAvatarGraphicId == 0x0042);
    assert(gHud.partnerTrainerGender == 0 && gHud.partnerAvatarGraphicId == 0x0007);
    // Guest joined while Host was busy -> Standby mode active!
    assert(gHud.standbyHostInBattle);
    assert(gHud.sessionPhase == CoopSessionPhase::ConnectedStandbyHostInBattle);
    assert(gHud.guestAheadShieldActive);

    // Host finishes solo battle -> Guest automatically enters ConnectedOverworldSync!
    host.SetLocalInSoloBattle(false);
    PumpBoth(host, guest, frame, 8);
    gHud = guest.GetHudStatus();
    assert(!gHud.standbyHostInBattle);
    assert(gHud.sessionPhase == CoopSessionPhase::ConnectedOverworldSync);

    // Now start a 3+3 Gym Multi-Battle with partner 3-mon snapshots exchanged!
    std::vector<CoopBattleMonSlot> host3(3), guest3(3);
    for (int i = 0; i < 3; ++i) {
        host3[i].species = static_cast<uint16_t>(495 + i);
        host3[i].level = 22;
        guest3[i].species = static_cast<uint16_t>(448 + i);
        guest3[i].level = 22;
    }
    host.SetLocalBattleRoster3(host3);
    guest.SetLocalBattleRoster3(guest3);

    host.SendBattleInvite(2, 101); // Gym Leader #101
    PumpBoth(host, guest, frame, 8);
    assert(guest.GetHudStatus().pendingBattleInvite);

    guest.AcceptPendingBattleInvite();
    PumpBoth(host, guest, frame, 8);
    assert(host.GetHudStatus().inCoopBattle && guest.GetHudStatus().inCoopBattle);
    assert(host.PartnerBattleRoster().size() == 3);
    assert(guest.PartnerBattleRoster().size() == 3);
    assert(host.PartnerBattleRoster()[0].species == 448);

    // Simulate Guest losing network abruptly mid-battle (Host runs past kCoopTurnTimeoutFrames with no Guest packets!)
    for (uint32_t i = 0; i < RomConstants::kCoopTurnTimeoutFrames + 15u; ++i) {
        ++frame;
        host.OnVBlankFrame(frame);
    }
    hHud = host.GetHudStatus();
    assert(hHud.inCoopBattle); // Battle did NOT cancel or softlock!
    assert(hHud.aiFailoverActive);
    assert(hHud.sessionPhase == CoopSessionPhase::InBattleAiFailover);
    assert(host.PartnerBattleRoster().size() == 3); // AI controls Guest's 3 snapshotted Pokémon!

    // Simulate Guest reconnecting within 30-second grace window!
    assert(guest.JoinRoom(PeerEndpoint{"127.0.0.1", hostPort}, guestEv.data(), 0xFF, 0, true));
    PumpBoth(host, guest, frame, 10);
    hHud = host.GetHudStatus();
    assert(hHud.connected && !hHud.aiFailoverActive && hHud.inCoopBattle);

    // End battle and clean leave -> verify Ahead Guest flags 0x0375 & 0x0250 preserved 100%!
    host.EndCoopBattle();
    PumpBoth(host, guest, frame, 6);
    std::array<uint8_t, RomConstants::kEventWorkSize> mergedOut{};
    guest.LeaveRoom(mergedOut.data());
    assert(ShadowWorldManager::GetEventFlag(mergedOut.data(), RomConstants::kFlagKyuremCleared));
    assert(ShadowWorldManager::GetEventFlag(mergedOut.data(), 0x0250));

    std::cout << "[PASS] C++ Live UDP Native Character Sync (Nate/Rosa MMdl), Join-Busy Standby, Mid-Battle AI Failover & 30s Reconnect\n";
}

#ifdef LEGEND_WITH_MELONDS
int TestRealRomHeadlessBoot(const std::string& romPath, const std::string& dumpDir) {
    MelonDSiOSBridge bridge(PlatformKind::Desktop);
    bridge.SetThreaded3D(false); // deterministic single-thread software 3D for headless test

    const auto info = bridge.InspectRomFile(romPath);
    std::cout << "[BOOT] Inspect ROM: title='" << info.title << "' gameCode='" << info.gameCode
              << "' valid=" << info.valid << " isLegendB2=" << info.isLegendBlack2 << "\n";
    if (!info.valid) {
        std::cerr << "[FAIL] Invalid ROM: " << info.errorMessage << "\n";
        return 1;
    }

    const std::string tempSave = dumpDir.empty() ? "headless_boot_test.sav" : (dumpDir + "/headless_boot_test.sav");
    std::remove(tempSave.c_str());

    std::cout << "[BOOT] Loading ROM into melonDS 1.0 (applyInMemoryCoopHook=false)...\n";
    const auto t0 = std::chrono::steady_clock::now();
    if (!bridge.LoadRom(romPath, tempSave, false)) {
        std::cerr << "[FAIL] LoadRom returned false!\n";
        return 1;
    }
    const auto loadMs = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - t0
    ).count();
    std::cout << "[BOOT] LoadRom succeeded in " << loadMs << " ms\n";

    // Sub-frame micro-tap & multi-touch chord verification against actual DS KeyInput hardware register!
    // 1. Sub-frame micro-tap: press A+X+Up and immediately release before RunFrame() -> must stay active-low for 2 frames!
    bridge.SetButtonMask(kBtnA | kBtnX | kBtnUp);
    bridge.SetButtonMask(0);
    bridge.RunFrame();
    {
        const auto d1 = bridge.GetBootDiagnostics();
        assert((d1.keyInputReg & (1u << 0)) == 0);   // A active-low
        assert((d1.keyInputReg & (1u << 6)) == 0);   // Up active-low
        assert((d1.keyInputReg & (1u << 16)) == 0);  // X active-low (bit 16 in melonDS KeyInput)
        assert((d1.keyInputReg & (1u << 1)) != 0);   // B released (high)
    }
    bridge.RunFrame();
    {
        const auto d2 = bridge.GetBootDiagnostics();
        assert((d2.keyInputReg & (1u << 0)) == 0);   // Still held on 2nd VBlank frame!
    }
    bridge.RunFrame();
    {
        const auto d3 = bridge.GetBootDiagnostics();
        assert((d3.keyInputReg & 0x3FFu) == 0x3FFu); // All 10 standard buttons released
        assert(((d3.keyInputReg >> 16) & 0x3u) == 0x3u); // X and Y released
    }
    std::cout << "[PASS] C++ DS KeyInput 2-frame sub-frame tap latch & X/Y EXTKEYIN mapping verified!\n";

    bool passedWhiteScreen = false;
    uint32_t firstNonWhiteFrame = 0;

    for (uint32_t f = 4; f <= 420; ++f) {
        // Lightly tap A around frame 240..250 in case ROM waits on copyright/intro
        if (f >= 240 && f <= 250) {
            bridge.SetButtonMask(kBtnA);
        } else {
            bridge.SetButtonMask(0);
        }
        bridge.RunFrame();

        if (f == 1 || f == 60 || f == 120 || f == 180 || f == 240 || f == 300 || f == 360 || f == 420) {
            const auto d = bridge.GetBootDiagnostics();
            std::printf(
                "[BOOT] Frame %3u: ARM9=0x%08X ARM7=0x%08X POWCNT=0x%04X TopNonWhite=%5u (%u cols) BotNonWhite=%5u (%u cols) SaveNotifs=%u DiskFlushes=%u\n",
                d.frameCounter, d.arm9Pc, d.arm7Pc, d.powerControl9,
                d.topNonWhitePixels, d.topDistinctColors,
                d.bottomNonWhitePixels, d.bottomDistinctColors,
                d.saveWriteNotifications, d.saveDiskFlushes
            );
            std::fflush(stdout);
        }

        if (!passedWhiteScreen && (f % 15 == 0)) {
            const auto d = bridge.GetBootDiagnostics();
            if ((d.topNonWhitePixels > 2000 && d.topDistinctColors >= 3) ||
                (d.bottomNonWhitePixels > 2000 && d.bottomDistinctColors >= 3)) {
                passedWhiteScreen = true;
                firstNonWhiteFrame = f;
            }
        }

        if (!dumpDir.empty() && (f == 180 || f == 360 || f == 420)) {
            WriteBmp24(dumpDir + "/boot_top_f" + std::to_string(f) + ".bmp", bridge.TopScreenBuffer(), 256, 192);
            WriteBmp24(dumpDir + "/boot_bot_f" + std::to_string(f) + ".bmp", bridge.BottomScreenBuffer(), 256, 192);
        }
    }

    const auto finalDiag = bridge.GetBootDiagnostics();
    bridge.UnloadRom();
    std::remove(tempSave.c_str());

    // Verify debounced save flush did NOT spam disk writes
    if (finalDiag.saveDiskFlushes > 4) {
        std::cerr << "[FAIL] Save disk flush storm detected: " << finalDiag.saveDiskFlushes << " flushes!\n";
        return 1;
    }

    if (!passedWhiteScreen) {
        std::cerr << "[FAIL] WHITE SCREEN STILL PRESENT after 420 frames! ARM9=0x"
                  << std::hex << finalDiag.arm9Pc << " ARM7=0x" << finalDiag.arm7Pc << std::dec << "\n";
        return 1;
    }

    std::cout << "[PASS] REAL ROM BOOT VERIFIED! Passed white screen at frame " << firstNonWhiteFrame
              << " (TopNonWhite=" << finalDiag.topNonWhitePixels
              << ", BotNonWhite=" << finalDiag.bottomNonWhitePixels
              << ", SaveNotifs=" << finalDiag.saveWriteNotifications
              << ", DiskFlushes=" << finalDiag.saveDiskFlushes << ")\n";
    return 0;
}
#endif

} // namespace

int main(int argc, char** argv) {
    TestCoop3Plus3AndDifficultyScaling();
    TestLiveUdpAvatarSyncJoinBusyAndAiFailover();

    if (argc >= 2) {
#ifdef LEGEND_WITH_MELONDS
        const std::string romPath = argv[1];
        const std::string dumpDir = (argc >= 3) ? argv[2] : "";
        return TestRealRomHeadlessBoot(romPath, dumpDir);
#else
        std::cerr << "[WARN] Built without LEGEND_WITH_MELONDS; skipping real ROM boot.\n";
#endif
    }
    return 0;
}
