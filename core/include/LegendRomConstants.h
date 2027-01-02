#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace legend {

// Verified constants from Pokemon.Legend.Black.2.Beta.4.0.2.nds (GameCode: IREO)
struct RomConstants {
    static constexpr const char* kExpectedGameCode = "IREO";
    static constexpr const char* kExpectedTitlePrefix = "LEGEND B2";
    static constexpr uint32_t kArm9FileOffset = 0x00004000;
    static constexpr uint32_t kArm9RamBase = 0x02004000;
    static constexpr uint32_t kArm9RawSize = 0x000D806C;
    static constexpr uint32_t kArm9PatchedSize = 0x000D8200; // Fits cleanly before ov9_off (0xDC200), zero FAT shift!
    static constexpr uint32_t kMainRamBase = 0x02000000;
    static constexpr uint32_t kMainRamSize4MB = 0x00400000;
    static constexpr uint32_t kMainRamSize16MB = 0x01000000;

    // Exact OS_GetInitArenaHi literal in ARM9 (arm9 + 0x77358 = VA 0x0207B358)
    static constexpr uint32_t kArenaHiArm9FileOffset = 0x00077358;
    static constexpr uint32_t kArenaHiRamAddr = 0x0207B358;
    static constexpr uint32_t kOriginalArenaHi = 0x023A83A0;
    static constexpr uint32_t kPatchedArenaHi = 0x023A83A0;  // Keep ArenaHi untouched so Gen 5 GFL_HeapInit keeps 100% of its master heap!

    // Dedicated ARM9 Co-op Runtime & LBC1 Mailbox Arena in the zero-ref 3 KB zone 0x02003400..0x02003FFF
    // (directly below arm9_ram 0x02004000, inside PU region 1 RWX, zero overlap with ARM7/heap/overlays!)
    static constexpr uint32_t kCoopScratchRamAddr = 0x02003400;  // 512 bytes runtime scratch/BSS
    static constexpr uint32_t kCoopCodeRamAddr = 0x02003600;     // Autoload[37]: 388 bytes ARM9 Thumb Co-op Engine
    static constexpr uint32_t kCoopCodeMaxSize = 0x00000184;     // 388 bytes
    static constexpr uint32_t kCoopHelperRamAddr = 0x023DAC14;   // 316B helper cave in Autoload[4] (arm9+0xB57D4)
    static constexpr uint32_t kCoopHelperArm9Off = 0x000B57D4;
    static constexpr uint32_t kCoopHelperMaxSize = 0x0000013C;   // 316 bytes
    static constexpr uint32_t kCoopMailboxRamAddr = 0x02003800;  // 2048 bytes shared LBC1 mailbox (0x02003800..0x02003FFF)
    static constexpr uint32_t kCoopMailboxSize = 0x00000800;
    static constexpr uint32_t kCoopMagic = 0x4C424331;           // "LBC1"

    // TwlMain 60Hz frame hook site (0x02005172 originally calls empty bx lr stub 0x02005668 every frame)
    static constexpr uint32_t kFrameHookArm9Off = 0x00001172;
    static constexpr uint32_t kFrameHookRamAddr = 0x02005172;
    static constexpr uint32_t kFrameHookOrigTarget = 0x02005668;

    // Live pointers & Field/MMdlSys signatures verified in melonDS 1.0 MainRAM
    static constexpr uint32_t kGlobalGameSysPtrAddr = 0x021410F4;
    static constexpr uint32_t kOv36SigAddr = 0x0217F600;
    static constexpr uint32_t kOv36SigValue = 0x1C0DB5F8;
    static constexpr uint32_t kOv12AddMmdlAddr = 0x02166874;
    static constexpr uint32_t kOv12AddMmdlSig = 0x2300B508;
    static constexpr uint32_t kOv12DeleteMmdlAddr = 0x02166940;
    static constexpr uint32_t kOv12SetDirAddr = 0x0216708C;
    static constexpr uint32_t kOv12SetDrawStatusAddr = 0x021670F4;
    static constexpr uint32_t kOv12SetPosAddr = 0x02167BCC;
    static constexpr uint32_t kArm9ZoneDataGetMatrixIdAddr = 0x02018894;
    static constexpr uint16_t kPartnerMmdlObjId = 0x00EE;         // Reserved Co-op Partner objId (0xFF=Player, 0xDF=Local Follower)
    static constexpr uint16_t kPartnerFollowerMmdlObjId = 0x00ED; // Reserved Co-op Partner's Following Pokemon objId
    static constexpr uint16_t kLocalFollowerMmdlObjId = 0x00DF;   // Legend Black 2 local Following Pokemon objId (verified live RAM!)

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

    // Verified live SaveBuf offsets relative to saveBufBase (= eventWorkPtr - 0x1FF00)
    static constexpr uint32_t kSaveOffPokeParty = 0x18E00; // Block 26: max(u32), count(u32), 6*220B PartyPokemon
    static constexpr uint32_t kSaveOffMyStatus  = 0x19400; // Block 27: Name(+0x04), TID(+0x14), SID(+0x16), Avatar(+0x20), Gender(+0x21)
    static constexpr uint32_t kSaveOffLocation  = 0x19500; // Block 28: ZoneId, Dir, Coords
    static constexpr uint32_t kSaveOffMmdlSave  = 0x1E200; // Block 41: MMdlSave
    static constexpr uint32_t kSaveOffEventWork = 0x1FF00; // Block 45: EventWork (0x04DE bytes)
    static constexpr uint32_t kSaveOffMiscSave  = 0x21100; // Block 52: Money(+0x00), Badges(+0x04)
    static constexpr uint32_t kSaveOffZukan     = 0x21400; // Block 54: Pokedex (0xBEEFCAFE header)

    // SaveData / Config / EventWork ARM9 functions
    static constexpr uint32_t kSaveDataGetBlockFn = 0x02007448;
    static constexpr uint32_t kSaveDataGetConfigFn = 0x02008DDC;
    static constexpr uint32_t kGameDataGetEventWorkFn = 0x02017394;
    static constexpr uint32_t kGameDataGetSaveDataFn = 0x02017934;
    static constexpr uint32_t kEventWorkCheckFlagFn = 0x020191AC;

    static constexpr uint32_t kMyStatusAvatarClassOffset = 0x20;
    static constexpr uint32_t kMyStatusGenderOffset = 0x21; // 0 = Nate (Nam), 1 = Rosa (Nu)

    // Verified live Gen 5 Legend Black 2 MMdl protagonist overworld objCodes (from melonDS MainRAM)
    static constexpr uint16_t kDefaultMaleOverworldGraphicId = 0x00E7;   // Nate (Hero Male outdoor walk/stand)
    static constexpr uint16_t kDefaultFemaleOverworldGraphicId = 0x00F0; // Rosa (Heroine Female outdoor walk/stand)

    // 2-Player Co-op Multi-Battle & Network Failover Rules
    static constexpr uint8_t kMaxCoopPartyPerPlayer = 3;      // 3 Host + 3 Guest = 6 total vs 6-mon Gym/Boss
    static constexpr uint8_t kMaxCombinedCoopParty = 6;
    static constexpr uint8_t kGen5ExpertDoubleAiFlags = 0x87; // CHECK_BAD_MOVE | TRY_TO_FAINT | CHECK_VIABILITY | DOUBLE_BATTLE
    static constexpr uint32_t kCoopBootRamGuardFrames = 180;  // Never write LBC1 RAM during first 3s boot if unpatched
    static constexpr uint32_t kCoopTurnTimeoutFrames = 360;   // 6.0s silence in battle -> seamless AI Partner failover (explicit LeaveRoom is instant 0ms!)
    static constexpr uint32_t kCoopReconnectWindowFrames = 1800; // 30s grace window to reconnect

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

    // Main 64-bit Gen 5 LCG PRNG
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

struct CoopBattleActionSlot {
    uint16_t seq;
    uint16_t cmd;
    uint16_t size;
    uint16_t pad;
    uint8_t  data[32];
};

// Per-client RX ring buffer for scalable N-player battles (seats 0..3: 1v1, 2v2 Co-op, 3v3/4v4 Multi/PvP!)
struct CoopBattleSeatRx {
    uint32_t writeIdx;
    uint32_t readIdx;
    uint16_t lastSeq;
    uint16_t expectedSeq;
    CoopBattleActionSlot slots[4]; // 4 * 40 = 160 bytes -> 172 bytes total per seat
};

// Shared RAM mailbox at 0x02003800 (2048 bytes max) accessed directly by both ARM9 Co-op Engine and melonDS host
struct CoopRamMailbox {
    uint32_t magic;                // +0x00: 0x4C424331 ("LBC1")
    uint32_t protocolVersion;      // +0x04: 3 (live MMdl partner actor + fx32 smooth walk + A-interact + live Trade/Battle)
    uint32_t hostHeartbeatFrame;   // +0x08: Incremented by emulator every VBlank
    uint32_t romHeartbeatFrame;    // +0x0C: Incremented by ARM9 Co-op hook every frame
    uint32_t flags;                // +0x10: Bit 0: connected, Bit 1: isHost, Bit 2: levelSync, Bit 3: inCoopBattle, Bit 4: aiFailover, Bit 5: standbyHostBusy

    // Dynamic pointers resolved every frame by ARM9 Co-op hook
    uint32_t gameDataPtr;          // +0x14: GameData*
    uint32_t eventWorkPtr;         // +0x18: EventWork* (0x04DE bytes)
    uint32_t fieldSystemPtr;       // +0x1C: FieldSystem*
    uint32_t pokePartyPtr;         // +0x20: Live PokeParty* (max, count, 6*220B PartyPokemon)
    uint32_t myStatusPtr;          // +0x24: Live MyStatus*
    uint32_t zukanPtr;             // +0x28: Live Zukan* (Pokedex)
    uint32_t partnerMmdlPtr;       // +0x2C: Live Partner MMdl* (objId=0x00FE, 0 if not spawned)

    // Local Player Telemetry (written by ARM9 Co-op hook, read by emulator)
    uint16_t localMapId;           // +0x30
    int16_t localX;                // +0x32
    int16_t localY;                // +0x34 (2D map Z)
    int16_t localZ;                // +0x36 (tile elevation Y)
    int32_t localFxX;              // +0x38 (exact fx32 world X)
    int32_t localFxY;              // +0x3C (exact fx32 world Z = 2D Y)
    int32_t localFxZ;              // +0x40 (exact fx32 elevation Y)
    uint8_t localDir;              // +0x44 (0=Up, 1=Down, 2=Left, 3=Right)
    uint8_t localMoveAnim;         // +0x45
    uint8_t localMovementMode;     // +0x46
    uint8_t localBadgeMask;        // +0x47
    uint16_t localConfig0;         // +0x48
    uint16_t localLeadSpecies;     // +0x4A
    uint8_t localTrainerGender;    // +0x4C (0=Nate, 1=Rosa)
    uint8_t localTrainerAvatarClass; // +0x4D
    uint16_t localAvatarGraphicId; // +0x4E (exact live Player MMdl objCode: 0x00E7 Nate / 0x00F0 Rosa / Run / Bike)
    uint8_t localInOverworld;      // +0x50 (1 when active in Field Overlay 36 with live MMdlSys)
    uint8_t partnerInteractDir;    // +0x51 (direction player was facing when pressing A on partner)
    uint16_t partnerInteractSeq;   // +0x52 (incremented by ARM9 hook on fresh A-button press facing Partner MMdl!)

    // Remote Partner State (written by emulator from UDP packets, spawned & moved natively by ARM9 MMdlSys!)
    uint8_t partnerPresent;        // +0x54
    uint8_t partnerDir;            // +0x55
    uint8_t partnerMoveAnim;       // +0x56
    uint8_t partnerMovementMode;   // +0x57
    uint16_t partnerMapId;         // +0x58
    int16_t partnerX;              // +0x5A
    int16_t partnerY;              // +0x5C
    int16_t partnerZ;              // +0x5E
    int32_t partnerFxX;            // +0x60
    int32_t partnerFxY;            // +0x64
    int32_t partnerFxZ;            // +0x68
    uint16_t partnerLeadSpecies;   // +0x6C
    uint8_t partnerBadgeCount;     // +0x6E
    uint8_t partnerLevelCap;       // +0x6F
    uint8_t partnerTrainerGender;  // +0x70
    uint8_t partnerTrainerAvatarClass; // +0x71
    uint16_t partnerAvatarGraphicId;   // +0x72 (exact native ROM MMdl objCode spawned in MMdlSys!)

    // Wild Encounter & Phenomenon Sync (Host-Authoritative)
    uint64_t syncedLcgSeed;        // +0x74
    uint16_t syncedPhenomMapId;    // +0x7C
    int16_t syncedPhenomX;         // +0x7E
    int16_t syncedPhenomY;         // +0x80
    uint8_t syncedPhenomActive;    // +0x82
    uint8_t syncedPhenomType;      // +0x83
    uint16_t syncedWildSpecies;    // +0x84
    uint8_t syncedWildLevel;       // +0x86
    uint8_t effectiveLevelCap;     // +0x87
    uint8_t coopDifficultyTier;    // +0x88
    uint8_t battleAiFailoverActive;// +0x89
    uint16_t reservedPad;          // +0x8A
    uint32_t syncedWildPid;        // +0x8C

    // Co-op Multi Battle Turn-Lockstep Slot (3+3 = 6 max combined party)
    uint8_t battleState;           // +0x90: 0=none, 1=invited, 2=active, 3=waiting_turn, 4=turn_ready, 5=ai_failover
    uint8_t battleKind;            // +0x91: 0=wild, 1=trainer, 2=gym, 3=story_boss, 4=pvp
    uint16_t battleTurnNumber;     // +0x92
    uint64_t battleTurnSeed;       // +0x94
    uint8_t localBattleAction[12]; // +0x9C
    uint8_t partnerBattleAction[12]; // +0xA8
    uint8_t ballThrowOwner;        // +0xB4
    uint8_t battleLevelSyncCap;    // +0xB5
    uint8_t maxPartyPerPlayer;     // +0xB6
    uint8_t enemyDoubleAiFlags;    // +0xB7

    // Universal Seamless Matrix Telemetry (v4: works across all 600+ maps & seamless Unova borders!)
    uint16_t localMatrixId;        // +0xB8 (written by ARM9 via ZoneData_GetMatrixID)
    uint16_t partnerMatrixId;      // +0xBA (written by emulator from partner OverworldState)
    uint32_t reservedBC;           // +0xBC

    // Native Gen 5 Battle Lockstep & Multi-Battle / PvP Control Block (+0xC0..+0x16F)
    // Exact byte-for-byte mirror of CoopBattleMailbox in tools/arm9_coop_battle.c!
    uint8_t  battleLockstepActive; // +0xC0: 1 while native OV[167] lockstep is active
    uint8_t  battleLockstepMode;   // +0xC1: 0=none, 1=coop_initiator, 2=remote_launched
    uint8_t  localBattleClientId;  // +0xC2: 0=Host, 2=Guest Co-op, 1=Guest PvP
    uint8_t  partnerBattleClientId;// +0xC3: 2=Guest Co-op, 0=Host, 1=Guest PvP
    uint8_t  battleHookState;      // +0xC4: 0=idle, 1=wait_partner, 2=alloc_partner, 3=solo, 4=fill_partner, 5=launch_coop, 6=in_battle
    uint8_t  remoteBattleLaunchReq;// +0xC5: 0=idle, 1=alloc_setup, 2=fill_parties, 3=start_event
    uint8_t  launchCompetitor;     // +0xC6: 0=Wild, 1=Trainer
    uint8_t  launchRule;           // +0xC7: 0=Single, 1=Double
    uint8_t  launchMultiMode;      // +0xC8: 0=Single/Double, 1=PP_AA, 5=PP_A
    uint8_t  launchMyClientId;     // +0xC9: 0=Host, 2=Guest Co-op, 1=Guest PvP
    uint8_t  launchPartyMask;      // +0xCA: bitmask of party[0..3] to allocate in Heap 4
    uint8_t  launchTrainerMask;    // +0xCB: bitmask of trainerData[0..3] to allocate in Heap 4
    uint16_t launchBgmId;          // +0xCC
    uint16_t launchWinBgmId;       // +0xCE
    uint32_t capturedBtlSetupPtr;  // +0xD0: Initiator's intercepted BtlSetup*
    uint32_t allocBtlSetupPtr;     // +0xD4: Guest/PvP allocated BtlSetup*
    uint32_t allocPartyPtr[4];     // +0xD8..+0xE7
    uint32_t allocTrainerPtr[4];   // +0xE8..+0xF7
    uint8_t  launchFieldSit[16];   // +0xF8..+0x107
    uint32_t battlePrngSeed[6];    // +0x108..+0x11F (exact 24-byte BattleRandomContext)
    uint16_t txActionSeq;          // +0x120
    uint16_t txActionCmd;          // +0x122
    uint16_t txActionSize;         // +0x124
    uint16_t rxActionSeq;          // +0x126
    uint16_t expectedRxActionSeq;  // +0x128
    uint16_t rxActionSize;         // +0x12A
    uint8_t  txActionBuf[32];      // +0x12C..+0x14B
    uint8_t  rxActionBuf[32];      // +0x14C..+0x16B
    uint16_t battleEndedSeq;       // +0x16C (incremented by ARM9 on EventBattle_Main exit)
    uint8_t  launchNoExp;          // +0x16E (1 for PvP, 0 for Co-op)
    uint8_t  autoInviteBattles;    // +0x16F (1 to auto-intercept Wild/NPC/Gym/Story/E4 battles for Co-op)

    // Lossless 8-slot TX Ring + 4-Seat Multi-Client RX Rings (+0x170..+0x57F)
    // Scales cleanly from 2P (1v1 PvP / 2v2 Co-op) to 3P/4P (3v3 / 4-player 2v2 Multi-Battle)!
    uint32_t txRingWriteIdx;       // +0x170 (ARM9 increments after writing txRing[idx & 7])
    uint32_t txRingReadIdx;        // +0x174 (C++ increments after sending via UDP)
    uint32_t reserved178;          // +0x178
    uint32_t reserved17C;          // +0x17C
    CoopBattleActionSlot txRing[8];// +0x180..+0x2BF (320 bytes)
    CoopBattleSeatRx rxSeats[4];   // +0x2C0..+0x56F (4 * 172 = 688 bytes)

    // Multi-Seat Lockstep & Launch Control Flags (+0x570..+0x57F)
    uint8_t  remoteClientMask;     // +0x570: bitmask of remote human BTL_CLIENT seats (bits 0..3)
    uint8_t  remoteAiFailoverMask; // +0x571: bitmask of disconnected remote seats currently driven by native AI
    uint8_t  launchIsPvp;          // +0x572: 1 for PvP (sets wk+0x28 |= 4 so Trainer flags never mutate)
    uint8_t  reserved573;          // +0x573
    uint32_t reserved574[3];       // +0x574..+0x57F

    // Following Pokemon Sync Block (+0x580..+0x5AF) — renders Partner's real bouncing Following Pokemon (0x00ED)!
    uint8_t  localFollowerPresent;     // +0x580 (written by ARM9 from local 0x00FE MMdl)
    uint8_t  localFollowerDir;         // +0x581
    uint16_t localFollowerObjCode;     // +0x582
    uint16_t localFollowerParam0;      // +0x584 (shiny/form/size param at MMdl+0x14)
    uint16_t localFollowerDrawStatus;  // +0x586 (bounce/walk animation at MMdl+0x2A)
    int32_t  localFollowerFxX;         // +0x588
    int32_t  localFollowerFxY;         // +0x58C
    int32_t  localFollowerFxZ;         // +0x590
    uint32_t localFollowerMmdlPtr;     // +0x594

    uint8_t  partnerFollowerPresent;    // +0x598 (written by C++ from UDP OverworldStatePayload)
    uint8_t  partnerFollowerDir;        // +0x599
    uint16_t partnerFollowerObjCode;    // +0x59A
    uint16_t partnerFollowerParam0;     // +0x59C
    uint16_t partnerFollowerDrawStatus; // +0x59E
    int32_t  partnerFollowerFxX;        // +0x5A0
    int32_t  partnerFollowerFxY;        // +0x5A4
    int32_t  partnerFollowerFxZ;        // +0x5A8
    uint32_t partnerFollowerMmdlPtr;    // +0x5AC (written by ARM9: live 0x00ED MMdl*)
};
#pragma pack(pop)

static_assert(sizeof(Dsr1ChannelRam) == RomConstants::kDsr1Stride, "DSR1 channel stride must match 1556 bytes");
static_assert(sizeof(CoopBattleActionSlot) == 40, "CoopBattleActionSlot must be 40 bytes");
static_assert(sizeof(CoopBattleSeatRx) == 172, "CoopBattleSeatRx must be 172 bytes");
static_assert(sizeof(CoopRamMailbox) <= RomConstants::kCoopMailboxSize, "CoopRamMailbox must fit inside 0x800 arena");
static_assert(offsetof(CoopRamMailbox, battleLockstepActive) == 0xC0, "battleLockstepActive must be at +0xC0");
static_assert(offsetof(CoopRamMailbox, txActionSeq) == 0x120, "txActionSeq must be at +0x120");
static_assert(offsetof(CoopRamMailbox, autoInviteBattles) == 0x16F, "autoInviteBattles must be at +0x16F");
static_assert(offsetof(CoopRamMailbox, txRingWriteIdx) == 0x170, "txRingWriteIdx must be at +0x170");
static_assert(offsetof(CoopRamMailbox, txRing) == 0x180, "txRing must be at +0x180");
static_assert(offsetof(CoopRamMailbox, rxSeats) == 0x2C0, "rxSeats must be at +0x2C0");
static_assert(offsetof(CoopRamMailbox, remoteClientMask) == 0x570, "remoteClientMask must be at +0x570");
static_assert(offsetof(CoopRamMailbox, localFollowerPresent) == 0x580, "localFollowerPresent must be at +0x580");
static_assert(offsetof(CoopRamMailbox, partnerFollowerPresent) == 0x598, "partnerFollowerPresent must be at +0x598");

} // namespace legend
