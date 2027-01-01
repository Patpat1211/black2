#pragma once

#include "LegendRomConstants.h"

#include <array>
#include <cstdint>
#include <vector>

namespace legend {

enum class EventDeltaKind : uint8_t {
    FlagSet = 1,
    FlagClear = 2,
    WorkVarSet = 3,
    TrainerDefeat = 4,
};

enum class CoopDifficultyTier : uint8_t {
    StandardRom = 0,      // Giữ nguyên độ khó gốc của ROM
    BalancedCoop2P = 1,   // Tự cân bằng 2v2: chống 2v1, +1..2 Lv, Expert Double AI
    HardLegendCoop2P = 2, // Chế độ Co-op Khó: Full 31 IV, +2..3 Lv, +15% HP Boss Gym/Story, Expert Double AI
};

struct EventDelta {
    EventDeltaKind kind = EventDeltaKind::FlagSet;
    uint16_t id = 0;
    uint16_t value = 0;
};

struct BattlePokemonSnapshot {
    uint8_t slotIndex = 0;
    uint16_t species = 0;
    uint8_t level = 1;
    uint16_t currentHp = 1;
    uint16_t maxHp = 1;
    uint16_t atk = 1;
    uint16_t def = 1;
    uint16_t spe = 1;
    uint16_t spa = 1;
    uint16_t spd = 1;
    bool isEgg = false;
};

struct EnemyTrainerMonSpec {
    uint16_t species = 0;
    uint8_t level = 1;
    uint8_t ivs = 0;
    uint16_t hpPercentBoost = 100; // 100 = 1.0x, 115 = +15% Boss HP
    bool isAce = false;
};

struct CoopEnemyScalingResult {
    std::vector<EnemyTrainerMonSpec> scaledParty;
    bool promotedToDoubleMulti = false;
    uint8_t aiFlags = 0x07;
    uint8_t addedReinforcementCount = 0;
};

struct CoopMultiBattleRoster {
    std::vector<BattlePokemonSnapshot> hostActive3;  // Max 3 eligible Pokémon
    std::vector<BattlePokemonSnapshot> guestActive3; // Max 3 eligible Pokémon
    uint8_t combinedCount = 0;                       // Always <= 6
    bool levelSyncApplied = false;
};

struct LevelCapReport {
    uint8_t badgeCount = 0;
    uint8_t levelCap = 100;
    bool levelCapOptionOff = false;
    bool kyuremCleared = false;
    bool hallOfFameCleared = false;
};

struct GuestMergeStats {
    uint32_t preservedAheadFlags = 0;
    uint32_t appliedSafeNewFlags = 0;
    uint32_t blockedPrematureCapFlags = 0;
    uint32_t preservedAheadWorkVars = 0;
    uint32_t appliedSafeWorkVars = 0;
};

class ShadowWorldManager {
public:
    static bool GetEventFlag(const uint8_t* eventWork, uint16_t flagId);
    static void SetEventFlag(uint8_t* eventWork, uint16_t flagId, bool value);
    static uint16_t GetWorkVar(const uint8_t* eventWork, uint16_t varId);
    static void SetWorkVar(uint8_t* eventWork, uint16_t varId, uint16_t value);
    static uint8_t CountBadges(uint8_t badgeMask);

    // 1:1 implementation of disassembled GetCurrentLevelCap(GameData*) at RAM 0x023BFC8C
    static LevelCapReport EvaluateLevelCap(
        uint16_t config0,
        uint8_t badgeMask,
        const uint8_t* eventWork
    );

    // Starts a protected Guest Co-op session: snapshots local progress before loading Host EventWork.
    void BeginGuestSession(
        const uint8_t* guestPersonalEventWork,
        uint8_t guestBadgeMask,
        uint16_t guestConfig0,
        const uint8_t* hostWorldEventWork,
        uint8_t hostBadgeMask,
        uint16_t hostConfig0,
        bool enableLevelSync
    );

    // Applies an incoming EventDelta during an active session.
    void ApplySessionDelta(const EventDelta& delta);

    // Safely merges session progress back into Guest's personal EventWork without regressing ahead flags
    // or prematurely unlocking Lv.79/Lv.100 cap flags for behind guests.
    GuestMergeStats CommitToPersonalSave(uint8_t* outGuestPersonalEventWork) const;

    void EndSession();

    bool IsGuestSessionActive() const { return guestSessionActive_; }
    bool IsGuestAheadOfHost() const { return guestAheadOfHost_; }
    bool IsLevelSyncEnabled() const { return levelSyncEnabled_; }

    const std::array<uint8_t, RomConstants::kEventWorkSize>& ActiveRamEventWork() const {
        return activeRamEventWork_;
    }
    const std::array<uint8_t, RomConstants::kEventWorkSize>& PersonalBaselineEventWork() const {
        return personalBaselineEventWork_;
    }

    LevelCapReport PersonalCap() const { return personalCap_; }
    LevelCapReport HostCap() const { return hostCap_; }

    // Effective EXP cap enforced for the local player during Co-op (prevents premature cap bypass).
    uint8_t EffectiveExpLevelCap() const;

    // Effective Battle Level Sync cap (0 if no down-scaling is needed).
    uint8_t EffectiveBattleSyncCap() const;

    // Temporarily down-scales over-leveled party Pokémon for balanced Co-op battles.
    static std::vector<BattlePokemonSnapshot> ScalePartyForCoopBattle(
        const std::vector<BattlePokemonSnapshot>& originalParty,
        uint8_t battleSyncCap
    );

    // Selects up to 3 battle-eligible Pokémon (non-fainted, non-egg) per player according to preferred slot indices.
    static std::vector<BattlePokemonSnapshot> SelectCoopParty3(
        const std::vector<BattlePokemonSnapshot>& fullParty,
        const std::vector<uint8_t>& preferredSlotIndices = {}
    );

    // Builds the 3+3=6 Gen 5 Multi-Battle roster for Gym / Boss / Trainer Co-op battles.
    static CoopMultiBattleRoster BuildCoopMultiBattleRoster(
        const std::vector<BattlePokemonSnapshot>& hostFullParty,
        const std::vector<uint8_t>& hostSelectedSlots,
        const std::vector<BattlePokemonSnapshot>& guestFullParty,
        const std::vector<uint8_t>& guestSelectedSlots,
        uint8_t hostBattleSyncCap
    );

    // Scales NPC Trainer / Gym Leader / Story Boss roster & AI for fair 2-player (3+3) challenge.
    static CoopEnemyScalingResult ScaleEnemyRosterForCoop2P(
        const std::vector<EnemyTrainerMonSpec>& baseEnemyParty,
        uint8_t battleKind,
        uint8_t hostLevelCap,
        CoopDifficultyTier difficultyTier
    );

    void SavePreBattleParty(const std::vector<BattlePokemonSnapshot>& originalParty);
    const std::vector<BattlePokemonSnapshot>& RestorePostBattleParty();

private:
    bool guestSessionActive_ = false;
    bool guestAheadOfHost_ = false;
    bool levelSyncEnabled_ = true;

    uint8_t guestBadgeMask_ = 0;
    uint16_t guestConfig0_ = 0;
    LevelCapReport personalCap_{};
    LevelCapReport hostCap_{};

    std::array<uint8_t, RomConstants::kEventWorkSize> personalBaselineEventWork_{};
    std::array<uint8_t, RomConstants::kEventWorkSize> activeRamEventWork_{};
    std::vector<EventDelta> sessionDeltas_;
    std::vector<BattlePokemonSnapshot> preBattlePartyBackup_;
};

} // namespace legend
