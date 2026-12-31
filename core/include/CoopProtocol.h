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

    OverworldState = 0x10,
    EventWorkDelta = 0x11,
    WildSpawnSync = 0x12,
    WorldSnapshotChunk = 0x13,

    BattleInvite = 0x20,
    BattleJoin = 0x21,
    BattleTurnLockstep = 0x22,
    BattleEnd = 0x23,

    RelayBind = 0x30,
};

enum class PlatformKind : uint8_t {
    Unknown = 0,
    iOS = 1,
    Android = 2,
    Desktop = 3,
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

struct DiscoverReplyPayload {
    uint8_t platform;          // PlatformKind
    uint8_t badgeCount;
    uint8_t hostLevelCap;
    uint8_t levelSyncEnabled;
    uint8_t playerCount;
    uint8_t maxPlayers;
    uint16_t hostUdpPort;
    char roomCode[8];          // 6 chars + NUL padding
    char hostTrainerName[20];  // UTF-8 NUL-terminated
    char romGameCode[4];       // "IREO"
};

struct HelloPayload {
    uint8_t platform;
    uint8_t badgeMask;
    uint16_t config0;
    uint8_t personalLevelCap;
    uint8_t reserved[3];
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
    uint8_t movementMode;
    uint8_t badgeCount;
    uint16_t leadSpecies;
    uint8_t personalLevelCap;
    uint8_t inBattle;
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
    uint8_t battleKind;        // 0=wild, 1=trainer, 2=gym, 3=story_boss
    uint8_t effectiveLevelCap;
    uint16_t mapId;
    uint16_t trainerOrSpeciesId;
    uint16_t reserved;
    uint64_t initialBattleSeed;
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
