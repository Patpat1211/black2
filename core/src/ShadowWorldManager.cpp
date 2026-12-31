#include "ShadowWorldManager.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace legend {

bool ShadowWorldManager::GetEventFlag(const uint8_t* eventWork, uint16_t flagId) {
    if (!eventWork || flagId >= RomConstants::kEventFlagsMaxCount) {
        return false;
    }
    const uint32_t byteIndex = RomConstants::kEventFlagsOffset + (flagId >> 3);
    const uint8_t bitMask = static_cast<uint8_t>(1u << (flagId & 7u));
    return (eventWork[byteIndex] & bitMask) != 0;
}

void ShadowWorldManager::SetEventFlag(uint8_t* eventWork, uint16_t flagId, bool value) {
    if (!eventWork || flagId >= RomConstants::kEventFlagsMaxCount) {
        return;
    }
    const uint32_t byteIndex = RomConstants::kEventFlagsOffset + (flagId >> 3);
    const uint8_t bitMask = static_cast<uint8_t>(1u << (flagId & 7u));
    if (value) {
        eventWork[byteIndex] |= bitMask;
    } else {
        eventWork[byteIndex] &= static_cast<uint8_t>(~bitMask);
    }
}

uint16_t ShadowWorldManager::GetWorkVar(const uint8_t* eventWork, uint16_t varId) {
    if (!eventWork || varId < RomConstants::kWorkVarBaseId) {
        return 0;
    }
    const uint32_t index = varId - RomConstants::kWorkVarBaseId;
    if (index >= RomConstants::kWorkVarsCount) {
        return 0;
    }
    const uint32_t off = RomConstants::kWorkVarsOffset + index * 2;
    return static_cast<uint16_t>(eventWork[off] | (static_cast<uint16_t>(eventWork[off + 1]) << 8));
}

void ShadowWorldManager::SetWorkVar(uint8_t* eventWork, uint16_t varId, uint16_t value) {
    if (!eventWork || varId < RomConstants::kWorkVarBaseId) {
        return;
    }
    const uint32_t index = varId - RomConstants::kWorkVarBaseId;
    if (index >= RomConstants::kWorkVarsCount) {
        return;
    }
    const uint32_t off = RomConstants::kWorkVarsOffset + index * 2;
    eventWork[off] = static_cast<uint8_t>(value & 0xFFu);
    eventWork[off + 1] = static_cast<uint8_t>((value >> 8) & 0xFFu);
}

uint8_t ShadowWorldManager::CountBadges(uint8_t badgeMask) {
    uint8_t count = 0;
    for (int i = 0; i < 8; ++i) {
        if ((badgeMask & (1u << i)) != 0) {
            ++count;
        }
    }
    return count;
}

LevelCapReport ShadowWorldManager::EvaluateLevelCap(
    uint16_t config0,
    uint8_t badgeMask,
    const uint8_t* eventWork
) {
    LevelCapReport report{};
    report.badgeCount = CountBadges(badgeMask);
    report.levelCapOptionOff = (config0 & RomConstants::kConfigLevelCapOffMask) != 0;
    report.kyuremCleared = GetEventFlag(eventWork, RomConstants::kFlagKyuremCleared);
    report.hallOfFameCleared = GetEventFlag(eventWork, RomConstants::kFlagHallOfFame);

    // Exact mirror of RAM 0x023BFC8C (arm9.bin + 0xBB008)
    if (report.levelCapOptionOff) {
        report.levelCap = RomConstants::kLevelCapHallOfFame;
        return report;
    }
    if (report.hallOfFameCleared) {
        report.levelCap = RomConstants::kLevelCapHallOfFame;
        return report;
    }
    if (report.badgeCount <= 7) {
        report.levelCap = RomConstants::kBadgeLevelCaps[report.badgeCount];
        return report;
    }
    report.levelCap = report.kyuremCleared
        ? RomConstants::kLevelCapPostKyurem
        : RomConstants::kLevelCap8Badges;
    return report;
}

void ShadowWorldManager::BeginGuestSession(
    const uint8_t* guestPersonalEventWork,
    uint8_t guestBadgeMask,
    uint16_t guestConfig0,
    const uint8_t* hostWorldEventWork,
    uint8_t hostBadgeMask,
    uint16_t hostConfig0,
    bool enableLevelSync
) {
    guestSessionActive_ = true;
    levelSyncEnabled_ = enableLevelSync;
    guestBadgeMask_ = guestBadgeMask;
    guestConfig0_ = guestConfig0;
    sessionDeltas_.clear();
    preBattlePartyBackup_.clear();

    if (guestPersonalEventWork) {
        std::memcpy(personalBaselineEventWork_.data(), guestPersonalEventWork, RomConstants::kEventWorkSize);
    } else {
        personalBaselineEventWork_.fill(0);
    }

    if (hostWorldEventWork) {
        std::memcpy(activeRamEventWork_.data(), hostWorldEventWork, RomConstants::kEventWorkSize);
    } else {
        activeRamEventWork_ = personalBaselineEventWork_;
    }

    personalCap_ = EvaluateLevelCap(guestConfig0, guestBadgeMask, personalBaselineEventWork_.data());
    hostCap_ = EvaluateLevelCap(hostConfig0, hostBadgeMask, activeRamEventWork_.data());

    // Determine whether Guest is ahead of Host (either more badges or higher cap milestone)
    guestAheadOfHost_ =
        (personalCap_.badgeCount > hostCap_.badgeCount) ||
        (personalCap_.levelCap > hostCap_.levelCap) ||
        (personalCap_.hallOfFameCleared && !hostCap_.hallOfFameCleared) ||
        (personalCap_.kyuremCleared && !hostCap_.kyuremCleared);

    // Level Cap Isolation Guard:
    // Prevent a behind Guest from getting premature Lv.79 (0x0375) or Lv.100 (0x0960) unlock
    // merely by standing in an end-game Host's world!
    if (!personalCap_.kyuremCleared) {
        SetEventFlag(activeRamEventWork_.data(), RomConstants::kFlagKyuremCleared, false);
    }
    if (!personalCap_.hallOfFameCleared) {
        SetEventFlag(activeRamEventWork_.data(), RomConstants::kFlagHallOfFame, false);
    }
}

void ShadowWorldManager::ApplySessionDelta(const EventDelta& delta) {
    if (!guestSessionActive_) {
        return;
    }

    switch (delta.kind) {
        case EventDeltaKind::FlagSet:
        case EventDeltaKind::TrainerDefeat:
            // Do not allow premature Lv.79/100 unlock in active RAM if Guest lacks prerequisites
            if (delta.id == RomConstants::kFlagKyuremCleared && personalCap_.badgeCount < 8) {
                sessionDeltas_.push_back(delta);
                return;
            }
            if (delta.id == RomConstants::kFlagHallOfFame &&
                (personalCap_.badgeCount < 8 || !personalCap_.kyuremCleared)) {
                sessionDeltas_.push_back(delta);
                return;
            }
            SetEventFlag(activeRamEventWork_.data(), delta.id, true);
            break;
        case EventDeltaKind::FlagClear:
            SetEventFlag(activeRamEventWork_.data(), delta.id, false);
            break;
        case EventDeltaKind::WorkVarSet:
            SetWorkVar(activeRamEventWork_.data(), delta.id, delta.value);
            break;
    }
    sessionDeltas_.push_back(delta);
}

GuestMergeStats ShadowWorldManager::CommitToPersonalSave(uint8_t* outGuestPersonalEventWork) const {
    GuestMergeStats stats{};
    if (!outGuestPersonalEventWork) {
        return stats;
    }

    // Start from the immutable PersonalBaseline so an Ahead Player NEVER loses quest flags!
    std::memcpy(outGuestPersonalEventWork, personalBaselineEventWork_.data(), RomConstants::kEventWorkSize);

    if (!guestSessionActive_) {
        return stats;
    }

    // Count ahead flags that Host didn't have, which our baseline protected from regression
    for (uint16_t fid = 0; fid < RomConstants::kEventFlagsMaxCount; ++fid) {
        const bool hadBefore = GetEventFlag(personalBaselineEventWork_.data(), fid);
        const bool inHostRam = GetEventFlag(activeRamEventWork_.data(), fid);
        if (hadBefore && !inHostRam) {
            ++stats.preservedAheadFlags;
        }
    }

    // Monotonically merge only deltas genuinely earned during the co-op session
    for (const auto& delta : sessionDeltas_) {
        if (delta.kind == EventDeltaKind::FlagSet || delta.kind == EventDeltaKind::TrainerDefeat) {
            if (delta.id >= RomConstants::kEventFlagsMaxCount) {
                continue;
            }
            // Prerequisite guard for Level Cap milestone flags
            if (delta.id == RomConstants::kFlagKyuremCleared && personalCap_.badgeCount < 8) {
                ++stats.blockedPrematureCapFlags;
                continue;
            }
            if (delta.id == RomConstants::kFlagHallOfFame &&
                (personalCap_.badgeCount < 8 ||
                 !GetEventFlag(outGuestPersonalEventWork, RomConstants::kFlagKyuremCleared))) {
                ++stats.blockedPrematureCapFlags;
                continue;
            }
            if (!GetEventFlag(outGuestPersonalEventWork, delta.id)) {
                SetEventFlag(outGuestPersonalEventWork, delta.id, true);
                ++stats.appliedSafeNewFlags;
            }
        } else if (delta.kind == EventDeltaKind::FlagClear) {
            // Never regress a flag that the player already completed in their own save!
            if (GetEventFlag(personalBaselineEventWork_.data(), delta.id)) {
                ++stats.preservedAheadFlags;
            }
        } else if (delta.kind == EventDeltaKind::WorkVarSet) {
            const uint16_t baselineVal = GetWorkVar(personalBaselineEventWork_.data(), delta.id);
            if (delta.value < baselineVal) {
                // Protect ahead story work variable from regressing to behind Host's stage
                ++stats.preservedAheadWorkVars;
            } else if (delta.value > baselineVal && !guestAheadOfHost_) {
                SetWorkVar(outGuestPersonalEventWork, delta.id, delta.value);
                ++stats.appliedSafeWorkVars;
            }
        }
    }

    return stats;
}

void ShadowWorldManager::EndSession() {
    guestSessionActive_ = false;
    guestAheadOfHost_ = false;
    sessionDeltas_.clear();
    preBattlePartyBackup_.clear();
}

uint8_t ShadowWorldManager::EffectiveExpLevelCap() const {
    if (!guestSessionActive_) {
        return personalCap_.levelCap;
    }
    if (personalCap_.levelCapOptionOff) {
        return RomConstants::kLevelCapHallOfFame;
    }
    // Always respect the player's own story milestone so behind guests can't bypass lvcap
    return personalCap_.levelCap;
}

uint8_t ShadowWorldManager::EffectiveBattleSyncCap() const {
    if (!guestSessionActive_ || !levelSyncEnabled_) {
        return 0;
    }
    if (hostCap_.levelCapOptionOff) {
        return 0;
    }
    // Down-scale over-leveled Ahead Guest during Host's Gyms/Bosses/Routes
    if (personalCap_.levelCap > hostCap_.levelCap) {
        return hostCap_.levelCap;
    }
    return 0;
}

std::vector<BattlePokemonSnapshot> ShadowWorldManager::ScalePartyForCoopBattle(
    const std::vector<BattlePokemonSnapshot>& originalParty,
    uint8_t battleSyncCap
) {
    std::vector<BattlePokemonSnapshot> scaled = originalParty;
    if (battleSyncCap == 0 || battleSyncCap >= 100) {
        return scaled;
    }

    for (auto& mon : scaled) {
        if (mon.level <= battleSyncCap) {
            continue;
        }
        const double ratio = static_cast<double>(battleSyncCap) / static_cast<double>(mon.level);
        const auto scaleStat = [ratio](uint16_t val, uint16_t minVal) -> uint16_t {
            const double s = std::floor(static_cast<double>(val) * ratio);
            return static_cast<uint16_t>(std::max<double>(minVal, s));
        };

        const double hpPct = mon.maxHp > 0
            ? static_cast<double>(mon.currentHp) / static_cast<double>(mon.maxHp)
            : 0.0;

        mon.level = battleSyncCap;
        mon.maxHp = scaleStat(mon.maxHp, 12);
        mon.currentHp = mon.currentHp == 0
            ? 0
            : static_cast<uint16_t>(std::max<double>(1.0, std::floor(mon.maxHp * hpPct)));
        mon.atk = scaleStat(mon.atk, 5);
        mon.def = scaleStat(mon.def, 5);
        mon.spe = scaleStat(mon.spe, 5);
        mon.spa = scaleStat(mon.spa, 5);
        mon.spd = scaleStat(mon.spd, 5);
    }
    return scaled;
}

void ShadowWorldManager::SavePreBattleParty(const std::vector<BattlePokemonSnapshot>& originalParty) {
    preBattlePartyBackup_ = originalParty;
}

const std::vector<BattlePokemonSnapshot>& ShadowWorldManager::RestorePostBattleParty() {
    return preBattlePartyBackup_;
}

} // namespace legend
