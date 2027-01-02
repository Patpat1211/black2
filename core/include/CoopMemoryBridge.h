#pragma once

#include "CoopProtocol.h"
#include "CoopTransportSocket.h"
#include "Gen5PartyCrypto.h"
#include "LegendRomConstants.h"
#include "ShadowWorldManager.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace legend {

struct CoopHudStatus {
    bool connected = false;
    bool isHost = false;
    bool inCoopBattle = false;
    bool standbyHostInBattle = false;
    bool aiFailoverActive = false;
    bool guestAheadShieldActive = false;
    bool battleLevelSyncActive = false;
    bool saveStateLocked = false;
    bool romHookActive = false;
    bool localInOverworld = false;
    bool sameMapAsPartner = false;
    bool partnerMmdlVisible = false;
    bool partnerFollowerVisible = false;
    uint16_t localFollowerObjCode = 0;
    uint16_t partnerFollowerObjCode = 0;
    bool autoInviteBattles = true;
    CoopSessionPhase sessionPhase = CoopSessionPhase::Offline;
    CoopDifficultyTier difficultyTier = CoopDifficultyTier::BalancedCoop2P;
    uint8_t maxPartyPerPlayer = RomConstants::kMaxCoopPartyPerPlayer;
    uint8_t partnerPartyCount = 0;
    uint32_t rttMs = 0;
    uint16_t localMapId = 0;
    uint16_t partnerMapId = 0;
    uint16_t localMatrixId = 0xFFFF;
    uint16_t partnerMatrixId = 0xFFFF;
    int16_t localX = 0;
    int16_t localY = 0;
    int16_t partnerX = 0;
    int16_t partnerY = 0;
    uint8_t localTrainerGender = 0;       // 0=Nate (Nam), 1=Rosa (Nu)
    uint16_t localAvatarGraphicId = 0;    // Exact native ROM MMdl objCode
    uint8_t partnerTrainerGender = 0;     // Exact character gender chosen by partner
    uint8_t partnerTrainerAvatarClass = 0;
    uint16_t partnerAvatarGraphicId = 0;  // Exact native ROM MMdl objCode of partner
    uint8_t personalLevelCap = 13;
    uint8_t hostLevelCap = 13;
    uint8_t effectiveBattleCap = 0;
    bool pendingBattleInvite = false;
    uint8_t pendingBattleKind = 0;
    bool outgoingBattleInvitePending = false;
    uint8_t outgoingBattleKind = 0;
    bool nativeBattleLockstepActive = false;
    bool nativeBattleIsPvp = false;

    // Joined-world Partner Interaction & Live Trade state
    uint8_t pendingInteractKind = 0;      // CoopInteractKind received from partner
    uint8_t outgoingInteractKind = 0;     // CoopInteractKind awaiting partner reply
    bool tradeSessionActive = false;
    int32_t localTradeSlot = -1;
    int32_t partnerTradeSlot = -1;
    bool localTradeConfirmed = false;
    bool partnerTradeConfirmed = false;
    CoopPartyMonSummary partnerTradeOffer{};
    std::string tradeCompletedNotice;
    std::string lastErrorMessage;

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

    // Synchronizes the player's actual chosen character (0=Nate/Nam, 1=Rosa/Nu) & native ROM MMdl graphic ID
    // (0x00E7 Nate / 0x00F0 Rosa). When ARM9 hook is active, live MainRAM MyStatus/MMdl overrides this automatically.
    void SetLocalCharacterProfile(uint8_t trainerGender, uint16_t avatarGraphicId, uint8_t trainerAvatarClass = 0);

    // Sets local player's active 1..3 Pokémon snapshot for 3+3=6 Co-op Multi-Battles & mid-battle AI failover
    void SetLocalBattleRoster3(const std::vector<CoopBattleMonSlot>& selectedUpTo3);

    // Host/Join session controls (always-on background 120 Hz network pump works even on Home Screen!)
    bool StartHost(
        uint16_t udpPort,
        const std::string& roomCode,
        bool enableLevelSync,
        bool enableWildSync,
        CoopDifficultyTier difficultyTier = CoopDifficultyTier::BalancedCoop2P
    );
    std::vector<DiscoveredRoom> DiscoverLanRooms(uint16_t udpPort, uint32_t timeoutMs = 450);
    bool JoinRoom(
        const PeerEndpoint& hostEndpoint,
        const uint8_t* guestEventWork,
        uint8_t guestBadgeMask,
        uint16_t guestConfig0,
        bool isReconnect = false
    );
    GuestMergeStats LeaveRoom(uint8_t* outGuestPersonalEventWork);

    // Called every VBlank (60 Hz) from melonDS::NDS::RunFrame() — 0-delay local rendering
    void OnVBlankFrame(uint32_t frameCounter);

    // Called from MelonDSiOSBridge::RunFrame() on newly pressed DS buttons to detect A-button facing partner!
    void NotifyLocalButtonRisingEdge(uint32_t newlyPressedMask);

    // Live DS RAM Party & Joined-World Partner Interaction (A-button facing Partner MMdl!)
    bool ConsumeInGamePartnerInteractTrigger();
    std::vector<CoopPartyMonSummary> GetLocalLiveParty() const;
    std::vector<CoopPartyMonSummary> GetPartnerLiveParty() const;

    void SendInteractRequest(CoopInteractKind kind);
    void RespondToPendingInteract(bool accept);
    void SelectTradeSlot(int32_t slotIndex, bool confirmed);
    void CancelActiveTrade();
    void ClearTradeCompletedNotice();

    // Battle & Event triggers invoked by UI or ARM9 hook
    void SetLocalInSoloBattle(bool inSoloBattle);
    void SetAutoInviteBattles(bool enabled);
    void SendBattleInvite(uint8_t battleKind, uint16_t trainerOrSpeciesId);
    void AcceptPendingBattleInvite();
    void DeclinePendingBattleInvite();
    void SoloOverridePendingBattle();
    void SubmitBattleTurnAction(uint8_t actionType, uint16_t moveOrItemId, uint8_t targetSlot);
    void EndCoopBattle();
    void BroadcastEventDelta(const EventDelta& delta);
    void BroadcastWildPhenomenon(uint16_t mapId, int16_t x, int16_t y, uint8_t phenomType, uint16_t species, uint8_t level, uint32_t pid);

    // Inspect partner's snapshotted 3-Pokémon roster (used by 2v2 setup & AI Partner failover)
    std::vector<CoopBattleMonSlot> PartnerBattleRoster() const;
    uint16_t BoundUdpPort() const;

    bool IsSaveStateAllowed() const;
    uint32_t DebugReadRam32(uint32_t addr) const { std::lock_guard<std::mutex> lock(mutex_); return ReadRam32(addr); }
    CoopHudStatus GetHudStatus() const;
    ShadowWorldManager& ShadowWorld() { return shadowWorld_; }

private:
    struct PendingReliablePacket {
        uint32_t seq = 0;
        PeerEndpoint dest{};
        std::vector<uint8_t> bytes;
        int64_t lastSentMs = 0;
        uint32_t retries = 0;
    };

    void StartNetworkThreadLocked();
    void StopNetworkThread();
    void NetworkThreadLoop();

    void SendReliableLocked(const PeerEndpoint& dest, CoopPacketType type, const void* payload, size_t payloadLen);
    void PumpReliableOutboxLocked(int64_t nowMs);
    bool IsDuplicateReliableSeqLocked(uint32_t seq);

    void ServiceLbc1Mailbox(uint32_t frameCounter);
    void ServiceNativeBattleEngineLocked(CoopRamMailbox& box, uint32_t frameCounter);
    void InstallDynamicBattleHooksLocked();
    void StartPvpBattleAsHostLocked();
    void BeginInitiatorCoopInterceptLocked(CoopRamMailbox& box, uint32_t frameCounter);
    void CompleteInitiatorCoopFillLocked(CoopRamMailbox& box);
    void CompleteRemoteBattleFillLocked(CoopRamMailbox& box);
    void HandleNativeBattleEndedLocked(CoopRamMailbox& box);
    void ResetNativeBattleStateLocked();
    void WriteTrainerDataToRamLocked(
        uint32_t tdPtr,
        uint32_t trId,
        uint32_t trType,
        uint32_t aiBit,
        const uint16_t items[4],
        const uint16_t nameUtf16[16]
    );
    void ReadTrainerDataFromRamLocked(
        uint32_t tdPtr,
        uint32_t& outTrId,
        uint32_t& outTrType,
        uint32_t& outAiBit,
        uint16_t outItems[4],
        uint16_t outNameUtf16[16]
    ) const;
    void ReadLocalMyStatusGenderAndNameLocked(uint8_t& outGender, std::string& outName) const;
    void ServiceDsr1LegacyMailbox(uint32_t frameCounter);
    void RefreshLocalLivePartyLocked();
    void TryCommitTradeLocked();
    void ApplyIncomingTradePokemonLocked(uint8_t localSlot, const uint8_t raw220[220]);
    void ScanAndBroadcastEventDeltasLocked();

    void PumpNetworkReceive(uint32_t frameCounter);
    void HandlePacket(const PeerEndpoint& sender, const PacketHeader& hdr, const std::vector<uint8_t>& payload, uint32_t frameCounter);
    void SendWorldSnapshotToPeer(const PeerEndpoint& dest);
    void SendPartySummaryLocked();
    void TriggerMidBattleAiFailoverLocked(uint32_t frameCounter);
    void ResetTradeStateLocked();

    uint32_t ReadRam32(uint32_t addr) const;
    void WriteRam32(uint32_t addr, uint32_t val);
    bool ReadRamBytes(uint32_t addr, void* outBuf, size_t len) const;
    bool WriteRamBytes(uint32_t addr, const void* inBuf, size_t len);
    static int64_t NowMs();

    PlatformKind localPlatform_;
    mutable std::mutex mutex_;

    std::atomic<bool> netThreadStop_{false};
    std::thread networkThread_;

    uint8_t* mainRam_ = nullptr;
    size_t mainRamSize_ = 0;

    std::string romGameCode_ = "IREO";
    std::array<uint8_t, 8> romShaPrefix_{};
    std::string localTrainerName_ = "Trainer";

    CoopTransportSocket socket_;
    ShadowWorldManager shadowWorld_;

    bool isHost_ = false;
    bool connected_ = false;
    bool standbyHostInBattle_ = false;
    bool localInSoloBattle_ = false;
    bool levelSyncEnabled_ = true;
    bool wildSyncEnabled_ = true;
    bool dsr1OnlineActive_ = false;
    bool romHookActive_ = false;
    bool localInOverworld_ = false;
    bool partnerMmdlVisible_ = false;
    int32_t lastPartnerFxX_ = 0;
    int32_t lastPartnerFxY_ = 0;
    uint32_t partnerMotionHoldFrames_ = 0;
    uint8_t partnerLastAnimCode_ = 0;
    CoopDifficultyTier difficultyTier_ = CoopDifficultyTier::BalancedCoop2P;

    uint32_t sessionId_ = 0;
    uint32_t nextSeq_ = 1;
    uint32_t lastAckedSeq_ = 0;
    uint32_t lastPingSentFrame_ = 0;
    int64_t lastPingSentMs_ = 0;
    uint32_t lastPeerRxFrame_ = 0;
    uint32_t lastFrameCounter_ = 0;
    uint32_t rttMs_ = 0;

    // Reliable delivery outbox + deduplication window
    std::vector<PendingReliablePacket> reliableOutbox_;
    std::deque<uint32_t> seenPeerReliableSeqs_;

    // Live ARM9 RAM pointers discovered by CoopArm9_OnFrame
    uint32_t livePokePartyPtr_ = 0;
    uint32_t liveMyStatusPtr_ = 0;
    uint32_t liveZukanPtr_ = 0;
    uint32_t liveEventWorkPtr_ = 0;
    uint16_t lastSeenInteractSeq_ = 0;
    bool inGameInteractPending_ = false;

    // 30-second reconnect grace window if a player drops mid-session / mid-battle
    uint32_t reconnectWindowUntilFrame_ = 0;
    std::string droppedPartnerName_;

    std::string roomCode_;
    PeerEndpoint peerEndpoint_{};
    std::string partnerName_;
    PlatformKind partnerPlatform_ = PlatformKind::Unknown;
    std::string lastErrorMessage_;

    // Local/Host state cache
    std::array<uint8_t, RomConstants::kEventWorkSize> hostEventWorkCache_{};
    std::array<uint8_t, RomConstants::kEventWorkSize> prevLiveEventWork_{};
    bool hasPrevLiveEventWork_ = false;
    std::array<uint8_t, RomConstants::kEventWorkSize> incomingWorldSnapshot_{};
    uint32_t receivedSnapshotBytes_ = 0;
    uint8_t localBadgeMask_ = 0;
    uint16_t localConfig0_ = 0;
    uint64_t worldLcgSeed_ = 0x123456789ABCDEF0ULL;

    OverworldStatePayload localOverworld_{};
    OverworldStatePayload partnerOverworld_{};
    WildSpawnSyncPayload activeWildSync_{};

    // Live Party & Trade state
    std::vector<CoopPartyMonSummary> localLiveParty_;
    std::vector<CoopPartyMonSummary> partnerLiveParty_;
    CoopInteractKind pendingInteractKind_ = CoopInteractKind::None;
    CoopInteractKind outgoingInteractKind_ = CoopInteractKind::None;

    bool tradeSessionActive_ = false;
    int32_t localTradeSlot_ = -1;
    int32_t partnerTradeSlot_ = -1;
    bool localTradeConfirmed_ = false;
    bool partnerTradeConfirmed_ = false;
    CoopPartyMonSummary partnerTradeOffer_{};
    uint32_t activeTradeId_ = 0;
    bool localTradeCommitSent_ = false;
    bool partnerTradeCommitReceived_ = false;
    std::array<uint8_t, 220> pendingIncomingTradeMon_{};
    std::string tradeCompletedNotice_;

    // 3+3 = 6 Battle Roster Snapshots (always max 3 per player)
    uint8_t localBattleRosterCount_ = 0;
    std::array<CoopBattleMonSlot, RomConstants::kMaxCoopPartyPerPlayer> localBattleRoster_{};
    uint8_t partnerBattleRosterCount_ = 0;
    std::array<CoopBattleMonSlot, RomConstants::kMaxCoopPartyPerPlayer> partnerBattleRoster_{};

    bool pendingBattleInvite_ = false;
    BattleInvitePayload lastBattleInvite_{};
    bool inCoopBattle_ = false;
    CoopBattleControlMode battleControlMode_ = CoopBattleControlMode::None;
    uint16_t battleTurnNumber_ = 0;
    uint8_t currentTurnBallOwner_ = 0;

    // Native Gen 5 OV[167] Battle Lockstep & Multi-Battle / PvP State
    struct PendingNativeBattleData {
        NativeBattleInvitePayload invite{};
        bool hasInvite = false;
        uint8_t slotReceivedMask[4] = {0, 0, 0, 0};
        std::array<std::array<uint8_t, 220>, 6> slotMons[4]{};
        bool readyReceived = false;
        NativeBattleReadyPayload ready{};
    };

    bool autoInviteBattles_ = true;
    bool nativeBattleActive_ = false;
    bool nativeBattleIsPvp_ = false;
    bool nativeBattleIsInitiator_ = false;
    bool outgoingNativeBattlePending_ = false;
    bool pendingPartnerAcceptLaunch_ = false;
    uint32_t activeNativeBattleId_ = 0;
    uint32_t nativeBattleInviteSentFrame_ = 0;
    uint32_t remoteLaunchStartFrame_ = 0;
    uint8_t nativeBattleLocalClientId_ = 0;
    uint8_t nativeBattlePartnerClientId_ = 2;
    uint8_t remoteClientMask_ = 0;
    uint8_t remoteAiFailoverMask_ = 0;
    uint16_t lastForwardedTxActionSeq_ = 0;
    std::array<uint16_t, 4> nextRxSeatPushSeq_{1, 1, 1, 1};
    uint16_t lastSeenBattleEndedSeq_ = 0;
    uint8_t desiredBattleHookState_ = 0;
    uint8_t desiredRemoteLaunchReq_ = 0;
    PendingNativeBattleData nativeBattleData_{};
    std::array<std::deque<NativeBattleActionPayload>, 4> rxSeatQueues_{};

    // Post-battle party preservation (protects slots #4..#6 in 3+3 Co-op & saves Guest EXP/HP/Caught Wild!)
    uint32_t origLivePartyCount_ = 0;
    std::array<std::array<uint8_t, 220>, 6> origLivePartyRaw_{};
    bool hasOrigLivePartySnapshot_ = false;
    uint32_t guestBattlePartyMonCount_ = 0;
    std::array<uint8_t, 3> guestBattleSourceSlots_{0, 1, 2};
    std::array<std::array<uint8_t, 220>, 3> guestBattlePartyMirror_{};
    bool hasGuestBattlePartyMirror_ = false;
    std::array<uint8_t, 220> guestCaughtMonRaw_{};
    bool hasGuestCaughtMon_ = false;
    bool partnerFollowerVisible_ = false;
};

} // namespace legend
