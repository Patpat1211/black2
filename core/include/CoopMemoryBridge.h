#pragma once

#include "CoopProtocol.h"
#include "CoopTransportSocket.h"
#include "LegendRomConstants.h"
#include "ShadowWorldManager.h"

#include <array>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

namespace legend {

struct CoopHudStatus {
    bool connected = false;
    bool isHost = false;
    bool inCoopBattle = false;
    bool guestAheadShieldActive = false;
    bool battleLevelSyncActive = false;
    bool saveStateLocked = false;
    uint32_t rttMs = 0;
    uint16_t localMapId = 0;
    uint16_t partnerMapId = 0;
    int16_t partnerX = 0;
    int16_t partnerY = 0;
    uint8_t personalLevelCap = 13;
    uint8_t hostLevelCap = 13;
    uint8_t effectiveBattleCap = 0;
    bool pendingBattleInvite = false;
    uint8_t pendingBattleKind = 0;
    std::string roomCode;
    std::string partnerName;
    PlatformKind partnerPlatform = PlatformKind::Unknown;
};

class CoopMemoryBridge {
public:
    explicit CoopMemoryBridge(PlatformKind localPlatform);
    ~CoopMemoryBridge();

    void AttachMainRam(uint8_t* mainRam, size_t ramSize);
    void SetRomIdentity(const std::string& gameCode, const std::array<uint8_t, 8>& sha256Prefix);
    void SetLocalTrainerName(const std::string& name);

    // Host/Join session controls (cross-platform iOS <-> Android)
    bool StartHost(uint16_t udpPort, const std::string& roomCode, bool enableLevelSync, bool enableWildSync);
    std::vector<DiscoveredRoom> DiscoverLanRooms(uint16_t udpPort, uint32_t timeoutMs = 400);
    bool JoinRoom(const PeerEndpoint& hostEndpoint, const uint8_t* guestEventWork, uint8_t guestBadgeMask, uint16_t guestConfig0);
    GuestMergeStats LeaveRoom(uint8_t* outGuestPersonalEventWork);

    // Called every VBlank (60 Hz) from melonDS::NDS::RunFrame() — 0-delay local rendering
    void OnVBlankFrame(uint32_t frameCounter);

    // Battle & Event triggers invoked by UI or ARM9 hook
    void SendBattleInvite(uint8_t battleKind, uint16_t trainerOrSpeciesId);
    void AcceptPendingBattleInvite();
    void SubmitBattleTurnAction(uint8_t actionType, uint16_t moveOrItemId, uint8_t targetSlot);
    void EndCoopBattle();
    void BroadcastEventDelta(const EventDelta& delta);
    void BroadcastWildPhenomenon(uint16_t mapId, int16_t x, int16_t y, uint8_t phenomType, uint16_t species, uint8_t level, uint32_t pid);

    bool IsSaveStateAllowed() const;
    CoopHudStatus GetHudStatus() const;
    ShadowWorldManager& ShadowWorld() { return shadowWorld_; }

private:
    void ServiceLbc1Mailbox(uint32_t frameCounter);
    void ServiceDsr1LegacyMailbox(uint32_t frameCounter);
    void PumpNetworkReceive(uint32_t frameCounter);
    void HandlePacket(const PeerEndpoint& sender, const PacketHeader& hdr, const std::vector<uint8_t>& payload);
    void SendWorldSnapshotToPeer(const PeerEndpoint& dest);

    uint32_t ReadRam32(uint32_t addr) const;
    void WriteRam32(uint32_t addr, uint32_t val);
    bool ReadRamBytes(uint32_t addr, void* outBuf, size_t len) const;
    bool WriteRamBytes(uint32_t addr, const void* inBuf, size_t len);

    PlatformKind localPlatform_;
    mutable std::mutex mutex_;

    uint8_t* mainRam_ = nullptr;
    size_t mainRamSize_ = 0;

    std::string romGameCode_ = "IREO";
    std::array<uint8_t, 8> romShaPrefix_{};
    std::string localTrainerName_ = "Trainer";

    CoopTransportSocket socket_;
    ShadowWorldManager shadowWorld_;

    bool isHost_ = false;
    bool connected_ = false;
    bool levelSyncEnabled_ = true;
    bool wildSyncEnabled_ = true;
    bool dsr1OnlineActive_ = false;

    uint32_t sessionId_ = 0;
    uint32_t nextSeq_ = 1;
    uint32_t lastAckedSeq_ = 0;
    uint32_t lastPingSentFrame_ = 0;
    uint32_t rttMs_ = 0;

    std::string roomCode_;
    PeerEndpoint peerEndpoint_{};
    std::string partnerName_;
    PlatformKind partnerPlatform_ = PlatformKind::Unknown;

    // Local/Host state cache
    std::array<uint8_t, RomConstants::kEventWorkSize> hostEventWorkCache_{};
    std::array<uint8_t, RomConstants::kEventWorkSize> incomingWorldSnapshot_{};
    uint32_t receivedSnapshotBytes_ = 0;
    uint8_t localBadgeMask_ = 0;
    uint16_t localConfig0_ = 0;
    uint64_t worldLcgSeed_ = 0x123456789ABCDEF0ULL;

    OverworldStatePayload localOverworld_{};
    OverworldStatePayload partnerOverworld_{};
    WildSpawnSyncPayload activeWildSync_{};

    bool pendingBattleInvite_ = false;
    BattleInvitePayload lastBattleInvite_{};
    bool inCoopBattle_ = false;
    uint16_t battleTurnNumber_ = 0;
    uint8_t currentTurnBallOwner_ = 0;
};

} // namespace legend
