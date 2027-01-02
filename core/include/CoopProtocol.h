#pragma once

#include "LegendRomConstants.h"
#include "ShadowWorldManager.h"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace legend {

enum class CoopPacketType : uint8_t {
    Discover = 0x01,
    DiscoverReply = 0x02,
    Hello = 0x03,
    Welcome = 0x04,
    Ping = 0x05,
    Pong = 0x06,
    Goodbye = 0x07,
    Ack = 0x08,

    OverworldState = 0x10,
    EventWorkDelta = 0x11,
    WildSpawnSync = 0x12,
    WorldSnapshotChunk = 0x13,

    BattleInvite = 0x20,
    BattleJoin = 0x21,
    BattleTurnLockstep = 0x22,
    BattleEnd = 0x23,

    // Joined-World In-Game Partner Interaction & Live 220-Byte Gen 5 Trade
    InteractRequest = 0x24,
    InteractReply = 0x25,
    PartySummarySync = 0x26,
    TradeOffer = 0x27,
    TradeCommit = 0x28,
    TradeCompleteAck = 0x29,

    // Native Gen 5 OV[167] Co-op Multi-Battle (Wild/NPC/Gym/Story) & 1v1 PvP Lockstep
    NativeBattleInvite = 0x2A,
    NativeBattleMonChunk = 0x2B,
    NativeBattleReady = 0x2C,
    NativeBattleAction = 0x2D,
    NativeBattleCancel = 0x2E,

    RelayBind = 0x30,
    Dsr1RelayPacket = 0x31,
};

enum class CoopInteractKind : uint8_t {
    None = 0,
    Trade = 1,
    PvpBattle = 2,
    CoopMultiBattle = 3,
};

enum class PlatformKind : uint8_t {
    Unknown = 0,
    iOS = 1,
    Android = 2,
    Desktop = 3,
};

enum class CoopSessionPhase : uint8_t {
    Offline = 0,
    HostingWaiting = 1,
    Connecting = 2,
    ConnectedStandbyHostInBattle = 3, // Joined while Host is mid-battle/cutscene; syncs immediately when battle ends
    ConnectedOverworldSync = 4,
    InCoopBattle = 5,
    InBattleAiFailover = 6,           // Partner left/dropped mid-battle -> local Partner AI controls their 3 mons cleanly
};

enum class CoopBattleControlMode : uint8_t {
    None = 0,
    LivePartnerLockstep = 1,
    AiPartnerFailover = 2,
};

enum CoopPacketFlags : uint16_t {
    kFlagNone = 0x0000,
    kFlagReliable = 0x0001,
    kFlagAckOnly = 0x0002,
};

#pragma pack(push, 1)
struct PacketHeader {
    uint32_t magic;       // 0x4C424331 ("LBC1")
    uint8_t version;      // 1
    uint8_t type;         // CoopPacketType
    uint16_t flags;       // CoopPacketFlags
    uint32_t sessionId;
    uint32_t seq;
    uint32_t ack;
    uint16_t payloadLen;
    uint16_t reserved;
    uint32_t crc32;       // CRC32 over header (with crc32=0) + payload
};

struct CoopBattleMonSlot {
    uint16_t species;
    uint8_t level;
    uint8_t genderAndForm;     // bit0: gender, bits1..7: form
    uint16_t heldItem;
    uint16_t ability;
    uint16_t moves[4];
    uint16_t currentHp;
    uint16_t maxHp;
    uint16_t atk;
    uint16_t def;
    uint16_t spe;
    uint16_t spa;
    uint16_t spd;
};

struct CoopPartyMonSummary {
    uint16_t species;
    uint8_t level;
    uint8_t gender;            // 0=Male, 1=Female, 2=Genderless
    uint16_t heldItem;
    uint8_t ability;
    uint8_t nature;
    uint16_t moves[4];
    uint16_t currentHp;
    uint16_t maxHp;
    uint16_t atk;
    uint16_t def;
    uint16_t spe;
    uint16_t spa;
    uint16_t spd;
    char nickname[24];
    char otName[20];
};

struct DiscoverReplyPayload {
    uint8_t platform;          // PlatformKind
    uint8_t badgeCount;
    uint8_t hostLevelCap;
    uint8_t levelSyncEnabled;
    uint8_t playerCount;
    uint8_t maxPlayers;
    uint16_t hostUdpPort;
    uint8_t difficultyTier;    // CoopDifficultyTier
    uint8_t hostInBattle;      // 1 if Host is currently mid-battle
    uint8_t hostTrainerGender; // 0=Nate, 1=Rosa
    uint8_t hostAvatarClass;
    uint16_t hostAvatarGraphicId;
    char roomCode[8];          // 6 chars + NUL padding
    char hostTrainerName[20];  // UTF-8 NUL-terminated
    char romGameCode[4];       // "IREO"
};

struct HelloPayload {
    uint8_t platform;
    uint8_t badgeMask;
    uint16_t config0;
    uint8_t personalLevelCap;
    uint8_t trainerGender;     // 0=Nate (Nam), 1=Rosa (Nu)
    uint8_t trainerAvatarClass;
    uint8_t isReconnect;       // 1 if reconnecting within 30s grace window
    uint16_t avatarGraphicId;  // Exact native ROM MMdl objCode (0x00E7 Nate / 0x00F0 Rosa)
    uint16_t reserved;
    char romGameCode[4];
    uint8_t romSha256Prefix[8];
    char trainerName[20];
};

struct WelcomePayload {
    uint8_t accepted;          // 1 = ok, 0 = rejected
    uint8_t rejectReason;      // 0 = none, 1 = rom_mismatch, 2 = room_full
    uint8_t hostBadgeMask;
    uint8_t hostLevelCap;
    uint16_t hostConfig0;
    uint8_t levelSyncEnabled;
    uint8_t wildSyncEnabled;
    uint8_t difficultyTier;    // CoopDifficultyTier
    uint8_t hostInBattle;      // 1 = Guest joins in Standby until Host's current battle ends
    uint8_t hostTrainerGender; // 0=Nate, 1=Rosa
    uint8_t hostAvatarClass;
    uint16_t hostAvatarGraphicId;
    uint16_t reserved;
    uint64_t initialWorldLcgSeed;
    char hostTrainerName[20];
};

struct OverworldStatePayload {
    uint16_t mapId;
    int16_t x;
    int16_t y;
    int16_t z;
    uint8_t dir;
    uint8_t moveAnim;
    uint8_t movementMode;      // 0=walk, 1=run, 2=bike, 3=surf, 4=fish
    uint8_t badgeCount;
    uint16_t leadSpecies;
    uint8_t personalLevelCap;
    uint8_t inBattle;
    uint8_t trainerGender;     // Exact chosen character (0=Nate, 1=Rosa)
    uint8_t trainerAvatarClass;
    uint16_t avatarGraphicId;  // Exact native ROM MMdl sprite ID (never fake UI overlay!)
    // Extended smooth sub-tile world fx32 coordinates + Matrix ID (backwards-compatible tail v4!)
    int32_t fxX;
    int32_t fxY;
    int32_t fxZ;
    uint16_t matrixId;
    // Extended Following Pokemon live state (backwards-compatible tail v5: +20 bytes!)
    uint8_t followerPresent;
    uint8_t followerDir;
    uint16_t followerObjCode;
    uint16_t followerParam0;
    uint16_t followerDrawStatus;
    int32_t followerFxX;
    int32_t followerFxY;
    int32_t followerFxZ;
};

struct EventDeltaPayload {
    uint8_t kind;              // EventDeltaKind
    uint8_t reserved;
    uint16_t id;
    uint16_t value;
};

struct WildSpawnSyncPayload {
    uint16_t mapId;
    uint8_t phenomenonActive;
    uint8_t phenomenonType;
    int16_t phenomX;
    int16_t phenomY;
    uint64_t lcgSeed;
    uint16_t lockedSpecies;
    uint8_t lockedLevel;
    uint8_t reserved;
    uint32_t lockedPid;
};

struct BattleInvitePayload {
    uint8_t battleKind;        // 0=wild, 1=trainer, 2=gym, 3=story_boss, 4=pvp
    uint8_t effectiveLevelCap;
    uint16_t mapId;
    uint16_t trainerOrSpeciesId;
    uint8_t difficultyTier;    // CoopDifficultyTier
    uint8_t maxPartyPerPlayer; // 3 for Co-op Multi, up to 6 for PvP
    uint64_t initialBattleSeed;
    uint8_t senderPartyCount;  // 1..3
    uint8_t senderTrainerGender;
    uint8_t senderAvatarClass;
    uint8_t reserved;
    CoopBattleMonSlot senderParty[RomConstants::kMaxCoopPartyPerPlayer];
};

struct BattleJoinPayload {
    uint8_t accepted;          // 1 = joined battle
    uint8_t joinerPartyCount;  // 1..3
    uint8_t joinerTrainerGender;
    uint8_t joinerAvatarClass;
    uint64_t echoedBattleSeed;
    CoopBattleMonSlot joinerParty[RomConstants::kMaxCoopPartyPerPlayer];
};

struct BattleTurnLockstepPayload {
    uint16_t turnNumber;
    uint8_t playerSlot;        // 1=host, 2=guest
    uint8_t actionType;        // 0=move, 1=switch, 2=bag_item, 3=pokeball, 4=run
    uint16_t moveOrItemId;
    uint8_t targetSlot;
    uint8_t ballMutexGranted;  // Host sets 1 for the single player allowed to throw Poké Ball this turn
    uint64_t turnRngSeed;
};

struct InteractRequestPayload {
    uint8_t kind;              // CoopInteractKind: 1=Trade, 2=PvpBattle, 3=CoopMultiBattle
    uint8_t senderGender;      // 0=Nate, 1=Rosa
    uint16_t mapId;
    char senderName[20];
};

struct InteractReplyPayload {
    uint8_t kind;              // CoopInteractKind
    uint8_t accepted;          // 1=yes, 0=no
    uint16_t reserved;
};

struct PartySummarySyncPayload {
    uint8_t count;             // 0..6
    uint8_t reserved[3];
    CoopPartyMonSummary mons[6];
};

struct TradeOfferPayload {
    uint8_t selectedSlot;      // 0..5, or 0xFF if none selected
    uint8_t confirmed;         // 1 if player locked/confirmed trade
    uint8_t cancelled;         // 1 if player closed/cancelled trade
    uint8_t reserved;
    CoopPartyMonSummary summary;
};

struct TradeCommitPayload {
    uint32_t tradeId;
    uint8_t slotIndex;
    uint8_t reserved[3];
    uint8_t rawPartyPokemon220[220];
};

struct TradeCompleteAckPayload {
    uint32_t tradeId;
};

struct NativeBattleInvitePayload {
    uint32_t battleId;
    uint8_t mode;                  // 1 = Co-op 2v2 Multi-Battle, 2 = 1v1 PvP
    uint8_t battleKind;            // 0 = Wild, 1 = Trainer, 2 = Gym, 3 = Story, 4 = PvP
    uint8_t competitor;            // 0 = Wild, 1 = Trainer
    uint8_t rule;                  // 0 = Single (PvP), 1 = Double (Co-op 2v2)
    uint8_t multiMode;             // 0 = Single/Double, 1 = PP_AA (2v2), 5 = PP_A (2v1)
    uint8_t initiatorGender;       // 0 = Nate, 1 = Rosa
    uint16_t mapId;
    uint16_t bgmId;
    uint16_t winBgmId;
    uint8_t fieldSit[16];
    uint32_t prngSeed[6];          // Exact 24-byte BattleRandomContext
    uint8_t partyCount[4];         // [0]=Initiator, [1]=Enemy1, [2]=Partner(0 on invite), [3]=Enemy2
    uint32_t trainerTrId[4];
    uint32_t trainerTrType[4];
    uint32_t trainerAiBit[4];
    uint16_t trainerItems[4][4];
    uint16_t trainerNameUtf16[4][16];
    char initiatorName[20];
};

struct NativeBattleMonChunkPayload {
    uint32_t battleId;
    uint8_t partySlot;             // 0=Initiator, 1=Enemy1, 2=Partner, 3=Enemy2
    uint8_t monIndex;              // 0..5
    uint8_t totalInSlot;           // 1..6
    uint8_t reserved;
    uint8_t rawPartyPokemon220[220];
};

struct NativeBattleReadyPayload {
    uint32_t battleId;
    uint8_t accepted;              // 1 = joined, 0 = declined
    uint8_t joinerGender;          // 0 = Nate, 1 = Rosa
    uint8_t joinerPartyCount;      // 1..3 (Co-op) or 1..6 (PvP)
    uint8_t reserved;
    char joinerName[20];
};

struct NativeBattleActionPayload {
    uint32_t battleId;
    uint16_t actionSeq;            // 1, 2, 3, ...
    uint16_t cmd;                  // BTL_ADAPTER command code (0x02/0x03/0x05/0x06)
    uint16_t size;                 // 1..32
    uint8_t senderClientId;        // BTL_CLIENT seat 0..3 (scalable for 2P / 3P / 4P!)
    uint8_t reserved;
    uint8_t rawBytes[32];
};

struct NativeBattleCancelPayload {
    uint32_t battleId;
    uint8_t reason;                // 0 = initiator went solo, 1 = partner declined, 2 = battle ended
    uint8_t reserved[3];
};

struct WorldSnapshotChunkPayload {
    uint16_t offset;
    uint16_t length;
    uint16_t totalSize;
    uint16_t reserved;
    uint8_t data[256];
};
#pragma pack(pop)

static_assert(sizeof(PacketHeader) == 28, "PacketHeader must be 28 bytes packed");

uint32_t ComputeCrc32(const uint8_t* data, size_t len);
uint64_t StepGen5Lcg(uint64_t& seed);

std::vector<uint8_t> EncodePacket(
    CoopPacketType type,
    uint32_t sessionId,
    uint32_t seq,
    uint32_t ack,
    uint16_t flags,
    const void* payload,
    size_t payloadLen
);

bool DecodePacket(
    const uint8_t* rawBytes,
    size_t rawLen,
    PacketHeader& outHeader,
    std::vector<uint8_t>& outPayload
);

} // namespace legend
