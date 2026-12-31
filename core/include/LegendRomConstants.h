#pragma once

#include <array>
#include <cstdint>

namespace legend {

// Verified constants from Pokemon.Legend.Black.2.Beta.4.0.2.nds (GameCode: IREO)
struct RomConstants {
    static constexpr const char* kExpectedGameCode = "IREO";
    static constexpr const char* kExpectedTitlePrefix = "LEGEND B2";
    static constexpr uint32_t kArm9FileOffset = 0x00004000;
    static constexpr uint32_t kArm9RamBase = 0x02004000;
    static constexpr uint32_t kArm9RawSize = 0x000D806C;
    static constexpr uint32_t kMainRamBase = 0x02000000;
    static constexpr uint32_t kMainRamSize4MB = 0x00400000;
    static constexpr uint32_t kMainRamSize16MB = 0x01000000;

    // Exact High-RAM Autoload delta (+0x2304C84) and OS_GetInitArenaHi literal
    static constexpr uint32_t kArenaHiArm9FileOffset = 0x00077358;
    static constexpr uint32_t kArenaHiRamAddr = 0x0207B358;
    static constexpr uint32_t kOriginalArenaHi = 0x023A83A0;

    // Dedicated LBC1 Real-Time Co-op Mailbox Arena (2976 bytes directly below Autoload[31])
    static constexpr uint32_t kCoopMailboxRamAddr = 0x023A7800;
    static constexpr uint32_t kCoopMailboxSize = 0x00000BA0; // 2976 bytes
    static constexpr uint32_t kCoopMagic = 0x4C424331;       // "LBC1"

    // Custom Legend Black 2 overlays
    static constexpr uint32_t kOverlay169RamAddr = 0x06898020; // VRAM Bank H code RAM
    static constexpr uint32_t kOverlay169Size = 0x00007950;
    static constexpr uint32_t kOverlay339RamAddr = 0x021FD080;
    static constexpr uint32_t kOverlay341RamAddr = 0x021922C0;

    // Exact disassembled GetCurrentLevelCap(GameData*) in TWL Autoload[7]
    static constexpr uint32_t kGetLevelCapArm9Offset = 0x000BB008;
    static constexpr uint32_t kGetLevelCapRamAddr = 0x023BFC8C;
    static constexpr uint32_t kLevelCapTableArm9Offset = 0x000BB190;
    static constexpr uint32_t kLevelCapTableRamAddr = 0x023BFE14;

    // Level Cap milestones verified directly from RAM 0x023BFC8C & 0x023BFE14
    static constexpr std::array<uint8_t, 8> kBadgeLevelCaps = {
        13, // 0 Badges (before Cheren)
        22, // 1 Badge  (Basic Badge - Cheren)
        30, // 2 Badges (Toxic Badge - Roxie)
        36, // 3 Badges (Insect Badge - Burgh)
        45, // 4 Badges (Bolt Badge - Elesa)
        52, // 5 Badges (Quake Badge - Clay)
        64, // 6 Badges (Jet Badge - Skyla)
        66  // 7 Badges (Legend Badge - Drayden)
    };
    static constexpr uint8_t kLevelCap8Badges = 69;     // Wave Badge (Marlon)
    static constexpr uint8_t kLevelCapPostKyurem = 79;  // EventFlag 0x0375 (885)
    static constexpr uint8_t kLevelCapHallOfFame = 100; // EventFlag 0x0960 (2400) or Options OFF

    // SaveData / Config / MiscSave / EventWork exact offsets & functions
    static constexpr uint32_t kSaveDataGetBlockFn = 0x02007448;
    static constexpr uint32_t kSaveDataGetConfigFn = 0x02008DDC;   // Block 0x1B
    static constexpr uint32_t kSaveDataGetMiscFn = 0x0200C838;     // Block 0x34
    static constexpr uint32_t kMiscGetBadgeCountFn = 0x0200C9A0;   // *(u32*)(misc + 0x04)
    static constexpr uint32_t kGameDataGetEventWorkFn = 0x02017394;// *(EventWork**)(gameData + 0x1AC)
    static constexpr uint32_t kGameDataGetSaveDataFn = 0x02017934; // *(SaveData**)(gameData + 0x00)
    static constexpr uint32_t kEventWorkCheckFlagFn = 0x020191AC;

    static constexpr uint16_t kConfigLevelCapOffMask = 0x4000; // Bit 14 of Config uint16[0]
    static constexpr uint16_t kFlagKyuremCleared = 0x0375;     // 885 decimal
    static constexpr uint16_t kFlagHallOfFame = 0x0960;        // 2400 decimal (SYS_FLAG_GAME_CLEAR)

    // EventWork persistent structure (0x04DE = 1246 bytes)
    static constexpr uint32_t kEventWorkSize = 0x04DE;
    static constexpr uint32_t kWorkVarsOffset = 0x0000;
    static constexpr uint32_t kWorkVarsCount = 431;            // 0x4000..0x41AE (862 bytes)
    static constexpr uint16_t kWorkVarBaseId = 0x4000;
    static constexpr uint32_t kEventFlagsOffset = 0x035E;
    static constexpr uint32_t kEventFlagsByteSize = 0x0180;    // 384 bytes = 3072 persistent flags
    static constexpr uint16_t kEventFlagsMaxCount = 3072;
    static constexpr uint32_t kTempFlagsRamAddr = 0x02141114;  // 8 bytes (64 temp zone flags)

    // Main 64-bit Gen 5 LCG PRNG (0x0201135C..0x02011378)
    static constexpr uint64_t kGen5LcgMult = 0x5D588B656C078965ULL;
    static constexpr uint64_t kGen5LcgAdd = 0x0000000000269EC3ULL;

    // Legacy DSR1 Socket Mailbox compatibility from PokemonLegendBlack2-Android.apk
    static constexpr uint32_t kDsr1Magic = 0x44535231; // "DSR1"
    static constexpr uint32_t kDsr1Capacity = 1536;
    static constexpr uint32_t kDsr1Stride = kDsr1Capacity + 20;
    static constexpr std::array<uint32_t, 2> kDsr1KnownMagicAddrs = {
        0x023BBB80,
        0x023B85E0
    };
    static constexpr const char* kDefaultWfcRelayIp = "160.250.180.113";
    static constexpr const char* kCloudSaveBaseUrl = "https://save.duongle.dev";
    static constexpr uint16_t kDefaultCoopUdpPort = 39452;
};

#pragma pack(push, 1)
struct Dsr1ChannelRam {
    uint32_t ticket;
    uint32_t operation;   // 1=connect, 2=send, 3=recv, 4=close
    uint32_t size;
    uint32_t ackTicket;
    int32_t result;
    uint8_t payload[RomConstants::kDsr1Capacity];
};

// Shared RAM mailbox at 0x023A7800 (2976 bytes max) accessed directly by both ARM9 hooks and melonDS host
struct CoopRamMailbox {
    uint32_t magic;                // 0x4C424331 ("LBC1")
    uint32_t protocolVersion;      // 1
    uint32_t hostHeartbeatFrame;   // Incremented by emulator every VBlank
    uint32_t romHeartbeatFrame;    // Incremented by ARM9 hook if active
    uint32_t flags;                // Bit 0: coopConnected, Bit 1: isHost, Bit 2: levelSyncEnabled, Bit 3: inCoopBattle

    // Dynamic pointers resolved by ARM9 hook (0 if unpatched/not yet in field)
    uint32_t gameDataPtr;          // GameData* in MainRAM
    uint32_t eventWorkPtr;         // EventWork* (0x04DE bytes)
    uint32_t fieldSystemPtr;       // FieldSystem*
    uint32_t mainRngSeedAddr;      // Address of active 64-bit PRNG seed

    // Local Player Telemetry (written by ARM9 hook or RAM scanner, read by emulator)
    uint16_t localMapId;
    int16_t localX;
    int16_t localY;
    int16_t localZ;
    uint8_t localDir;
    uint8_t localMoveAnim;
    uint8_t localMovementMode;     // 0=walk, 1=run, 2=bike, 3=surf
    uint8_t localBadgeMask;
    uint16_t localConfig0;
    uint16_t localLeadSpecies;

    // Remote Partner State (written by emulator from UDP packets, rendered by ARM9 Overworld Actor hook)
    uint8_t partnerPresent;
    uint8_t partnerDir;
    uint8_t partnerMoveAnim;
    uint8_t partnerMovementMode;
    uint16_t partnerMapId;
    int16_t partnerX;
    int16_t partnerY;
    int16_t partnerZ;
    uint16_t partnerLeadSpecies;
    uint8_t partnerBadgeCount;
    uint8_t partnerLevelCap;

    // Wild Encounter & Phenomenon Sync (Host-Authoritative)
    uint64_t syncedLcgSeed;
    uint16_t syncedPhenomMapId;
    int16_t syncedPhenomX;
    int16_t syncedPhenomY;
    uint8_t syncedPhenomActive;
    uint8_t syncedPhenomType;      // 1=shaking grass, 2=dust cloud, 3=bridge shadow, 4=water ripple
    uint16_t syncedWildSpecies;
    uint8_t syncedWildLevel;
    uint8_t effectiveLevelCap;     // Enforced cap during Co-op (protects behind guests & scales ahead battles)
    uint16_t reservedAlign;
    uint32_t syncedWildPid;

    // Co-op Multi Battle Turn-Lockstep Slot
    uint8_t battleState;           // 0=none, 1=invited, 2=active, 3=waiting_turn, 4=turn_ready
    uint8_t battleKind;            // 0=wild, 1=trainer, 2=gym, 3=story_boss
    uint16_t battleTurnNumber;
    uint64_t battleTurnSeed;
    uint8_t localBattleAction[12];
    uint8_t partnerBattleAction[12];
    uint8_t ballThrowOwner;        // 0=none, 1=host, 2=guest (prevents duplicate wild capture)
    uint8_t battleLevelSyncCap;    // Effective battle cap (0 = disabled)
    uint16_t reservedEnd;
};
#pragma pack(pop)

static_assert(sizeof(Dsr1ChannelRam) == RomConstants::kDsr1Stride, "DSR1 channel stride must match 1556 bytes");
static_assert(sizeof(CoopRamMailbox) <= RomConstants::kCoopMailboxSize, "CoopRamMailbox must fit inside 0xBA0 arena");

} // namespace legend
