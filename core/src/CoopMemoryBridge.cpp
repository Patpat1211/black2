#include "CoopMemoryBridge.h"
#include "CoopBattleArm9Blob.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <thread>

namespace legend {

namespace {

constexpr int64_t kReliableRetransmitMs = 120;
constexpr uint32_t kMaxReliableRetries = 30;
constexpr size_t kSeenReliableWindow = 64;

constexpr uint32_t kOv12EventBattleMainOrigPtr = 0x02168BADu;
constexpr uint32_t kCoopEventBattleMainHookPtr = 0x02002801u;
constexpr std::array<uint32_t, 6> kOv12EventBattleMainPtrSlots = {
    0x02168640u, 0x02168818u, 0x0216885Cu,
    0x0216891Cu, 0x02168960u, 0x02168ABCu
};

constexpr uint32_t kOv167SeedCallAddr       = 0x02199A66u;
constexpr uint32_t kOv167SeedCallOrig       = 0xFB17F6AAu; // bl 0x02044098
constexpr uint32_t kOv167AdapterCallAddr    = 0x021B1B14u;
constexpr uint32_t kOv167AdapterCallOrig    = 0xF890F023u; // bl 0x021D4C38 (site 1)
constexpr uint32_t kOv167AdapterCall2Addr   = 0x021B1B3Eu;
constexpr uint32_t kOv167AdapterCall2Orig   = 0xF87BF023u; // bl 0x021D4C38 (site 2)
constexpr uint32_t kOv167AdapterCall3Addr   = 0x021B1CAEu;
constexpr uint32_t kOv167AdapterCall3Orig   = 0xFFC3F022u; // bl 0x021D4C38 (site 3: Multi-Battle / Human!)
constexpr uint32_t kOv167AttachViewBeqAddr  = 0x0219A26Au;
constexpr uint16_t kOv167AttachViewBeqOrig  = 0xD005u;     // beq 0x0219A278
constexpr uint16_t kThumbNop                = 0x46C0u;
constexpr uint32_t kOv167SingleTrInitBneAddr = 0x0219A1F4u;
constexpr uint16_t kOv167SingleTrInitBneOrig = 0xD10Du;    // bne 0x0219A212 (skips ClientIDToViewPos when commMode==0)
constexpr uint16_t kOv167SingleTrInitBAlways = 0xE00Du;    // b   0x0219A212 (always init Single trainerData[0..1] via ViewPos!)
constexpr uint32_t kOv167SetModeAddr         = 0x02199AD4u;
constexpr uint16_t kOv167SetModeOrig         = 0x2100u;    // mov r1, #0 (CONFIG_GetBattleStyle: 0=SHIFT)
constexpr uint16_t kOv167SetModeForced       = 0x2101u;    // mov r1, #1 (Force SET mode in PvP/Co-op so cmd 0x04 never desyncs!)
constexpr uint32_t kOv167MultiCmpAddr       = 0x0219A75Eu;
constexpr uint16_t kOv167MultiCmpOrig       = 0x2D00u;     // cmp r5, #0
constexpr uint16_t kOv167MultiCmpClient2    = 0x2D02u;     // cmp r5, #2
constexpr uint32_t kOv167PvpClient0AiAddr   = 0x0219A346u;
constexpr uint16_t kOv167PvpClient0AiOrig   = 0x2000u;     // mov r0, #0 (Human)
constexpr uint16_t kOv167PvpClient0AiSet    = 0x2001u;     // mov r0, #1 (AI/Lockstep)
constexpr uint32_t kOv167PvpClient1CallAddr = 0x0219A39Cu;
constexpr uint32_t kOv167PvpClient1CallOrig = 0xF96AF017u; // bl 0x021B1674

uint32_t EncodeThumbBl(uint32_t fromVa, uint32_t targetVa) {
    const int32_t off = static_cast<int32_t>(targetVa - (fromVa + 4u));
    const uint16_t hi = static_cast<uint16_t>(0xF000u | ((off >> 12) & 0x07FFu));
    const uint16_t lo = static_cast<uint16_t>(0xF800u | ((off >> 1) & 0x07FFu));
    return static_cast<uint32_t>(hi) | (static_cast<uint32_t>(lo) << 16);
}

void AsciiToGen5Utf16(const std::string& name, uint16_t out[16]) {
    const size_t n = std::min<size_t>(name.size(), 15u);
    for (size_t i = 0; i < n; ++i) {
        out[i] = static_cast<uint8_t>(name[i]);
    }
    out[n] = 0xFFFFu;
    for (size_t i = n + 1; i < 16u; ++i) {
        out[i] = 0xFFFFu;
    }
}

bool IsValidMainRamPtr(uint32_t p) {
    return (p & 0xFFC00003u) == 0x02000000u;
}

} // namespace

CoopMemoryBridge::CoopMemoryBridge(PlatformKind localPlatform)
    : localPlatform_(localPlatform) {
    hostEventWorkCache_.fill(0);
    prevLiveEventWork_.fill(0);
    incomingWorldSnapshot_.fill(0);
    localOverworld_.trainerGender = 0;
    localOverworld_.avatarGraphicId = RomConstants::kDefaultMaleOverworldGraphicId;
    localOverworld_.trainerAvatarClass = 0;
    localOverworld_.matrixId = 0xFFFFu;
    partnerOverworld_.matrixId = 0xFFFFu;
}

CoopMemoryBridge::~CoopMemoryBridge() {
    StopNetworkThread();
    socket_.Close();
}

int64_t CoopMemoryBridge::NowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()
    ).count();
}

void CoopMemoryBridge::StartNetworkThreadLocked() {
    if (networkThread_.joinable()) {
        return;
    }
    netThreadStop_.store(false, std::memory_order_release);
    networkThread_ = std::thread(&CoopMemoryBridge::NetworkThreadLoop, this);
}

void CoopMemoryBridge::StopNetworkThread() {
    netThreadStop_.store(true, std::memory_order_release);
    if (networkThread_.joinable()) {
        networkThread_.join();
    }
}

void CoopMemoryBridge::NetworkThreadLoop() {
    uint32_t tick = 0;
    while (!netThreadStop_.load(std::memory_order_acquire)) {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (socket_.IsOpen()) {
                const uint32_t frameRef = lastFrameCounter_ > 0 ? lastFrameCounter_ : tick;
                PumpNetworkReceive(frameRef);
                const int64_t nowMs = NowMs();
                PumpReliableOutboxLocked(nowMs);

                // Keepalive Ping at 1 Hz even while on Home Screen / Lobby!
                if (connected_ && (nowMs - lastPingSentMs_ >= 1000)) {
                    lastPingSentMs_ = nowMs;
                    lastPingSentFrame_ = frameRef;
                    const uint32_t tsLow = static_cast<uint32_t>(nowMs & 0xFFFFFFFFu);
                    const auto ping = EncodePacket(
                        CoopPacketType::Ping,
                        sessionId_,
                        nextSeq_++,
                        lastAckedSeq_,
                        kFlagNone,
                        &tsLow,
                        sizeof(tsLow)
                    );
                    socket_.SendTo(peerEndpoint_, ping.data(), ping.size());
                }
            }
        }
        ++tick;
        std::this_thread::sleep_for(std::chrono::milliseconds(8));
    }
}

void CoopMemoryBridge::SendReliableLocked(
    const PeerEndpoint& dest,
    CoopPacketType type,
    const void* payload,
    size_t payloadLen
) {
    if (!socket_.IsOpen() || dest.ip.empty()) {
        return;
    }
    const uint32_t seq = nextSeq_++;
    auto pkt = EncodePacket(type, sessionId_, seq, lastAckedSeq_, kFlagReliable, payload, payloadLen);
    socket_.SendTo(dest, pkt.data(), pkt.size());

    PendingReliablePacket pending{};
    pending.seq = seq;
    pending.dest = dest;
    pending.bytes = std::move(pkt);
    pending.lastSentMs = NowMs();
    pending.retries = 0;
    reliableOutbox_.push_back(std::move(pending));
    if (reliableOutbox_.size() > 64) {
        reliableOutbox_.erase(reliableOutbox_.begin());
    }
}

void CoopMemoryBridge::PumpReliableOutboxLocked(int64_t nowMs) {
    if (!socket_.IsOpen() || reliableOutbox_.empty()) {
        return;
    }
    for (auto it = reliableOutbox_.begin(); it != reliableOutbox_.end(); ) {
        if (it->retries >= kMaxReliableRetries) {
            it = reliableOutbox_.erase(it);
            continue;
        }
        if (nowMs - it->lastSentMs >= kReliableRetransmitMs) {
            socket_.SendTo(it->dest, it->bytes.data(), it->bytes.size());
            it->lastSentMs = nowMs;
            ++it->retries;
        }
        ++it;
    }
}

bool CoopMemoryBridge::IsDuplicateReliableSeqLocked(uint32_t seq) {
    for (uint32_t seen : seenPeerReliableSeqs_) {
        if (seen == seq) {
            return true;
        }
    }
    seenPeerReliableSeqs_.push_back(seq);
    if (seenPeerReliableSeqs_.size() > kSeenReliableWindow) {
        seenPeerReliableSeqs_.pop_front();
    }
    return false;
}

void CoopMemoryBridge::AttachMainRam(uint8_t* mainRam, size_t ramSize) {
    std::lock_guard<std::mutex> lock(mutex_);
    mainRam_ = mainRam;
    mainRamSize_ = ramSize;
    romHookActive_ = false;
    localInOverworld_ = false;
    partnerMmdlVisible_ = false;
    livePokePartyPtr_ = 0;
    liveMyStatusPtr_ = 0;
    liveZukanPtr_ = 0;
    liveEventWorkPtr_ = 0;
    hasPrevLiveEventWork_ = false;
    ResetNativeBattleStateLocked();
    if (!mainRam_) {
        localLiveParty_.clear();
    }
}

void CoopMemoryBridge::SetRomIdentity(const std::string& gameCode, const std::array<uint8_t, 8>& sha256Prefix) {
    std::lock_guard<std::mutex> lock(mutex_);
    romGameCode_ = gameCode.empty() ? "IREO" : gameCode;
    romShaPrefix_ = sha256Prefix;
}

void CoopMemoryBridge::SetLocalTrainerName(const std::string& name) {
    std::lock_guard<std::mutex> lock(mutex_);
    localTrainerName_ = name.empty() ? "Trainer" : name.substr(0, 19);
}

void CoopMemoryBridge::SetLocalCharacterProfile(uint8_t trainerGender, uint16_t avatarGraphicId, uint8_t trainerAvatarClass) {
    std::lock_guard<std::mutex> lock(mutex_);
    localOverworld_.trainerGender = (trainerGender != 0) ? 1 : 0;
    if (avatarGraphicId == 0 || avatarGraphicId == 1) {
        // Normalize legacy 0/1 IDs to verified Legend Black 2 live MMdl objCodes (0x00E7 Nate / 0x00F0 Rosa)
        localOverworld_.avatarGraphicId = localOverworld_.trainerGender
            ? RomConstants::kDefaultFemaleOverworldGraphicId
            : RomConstants::kDefaultMaleOverworldGraphicId;
    } else {
        localOverworld_.avatarGraphicId = avatarGraphicId;
    }
    localOverworld_.trainerAvatarClass = trainerAvatarClass;
}

void CoopMemoryBridge::SetLocalBattleRoster3(const std::vector<CoopBattleMonSlot>& selectedUpTo3) {
    std::lock_guard<std::mutex> lock(mutex_);
    localBattleRosterCount_ = static_cast<uint8_t>(
        std::min<size_t>(selectedUpTo3.size(), RomConstants::kMaxCoopPartyPerPlayer)
    );
    localBattleRoster_.fill(CoopBattleMonSlot{});
    for (uint8_t i = 0; i < localBattleRosterCount_; ++i) {
        localBattleRoster_[i] = selectedUpTo3[i];
    }
}

bool CoopMemoryBridge::StartHost(
    uint16_t udpPort,
    const std::string& roomCode,
    bool enableLevelSync,
    bool enableWildSync,
    CoopDifficultyTier difficultyTier
) {
    StopNetworkThread();
    std::lock_guard<std::mutex> lock(mutex_);
    if (!socket_.Open(udpPort, true)) {
        lastErrorMessage_ = "Không thể mở cổng UDP " + std::to_string(udpPort);
        return false;
    }
    isHost_ = true;
    connected_ = false;
    standbyHostInBattle_ = false;
    levelSyncEnabled_ = enableLevelSync;
    wildSyncEnabled_ = enableWildSync;
    difficultyTier_ = difficultyTier;
    roomCode_ = roomCode.substr(0, 6);
    sessionId_ = static_cast<uint32_t>(
        std::chrono::steady_clock::now().time_since_epoch().count() & 0x7FFFFFFFu
    ) | 1u;
    nextSeq_ = 1;
    lastAckedSeq_ = 0;
    reliableOutbox_.clear();
    seenPeerReliableSeqs_.clear();
    inCoopBattle_ = false;
    battleControlMode_ = CoopBattleControlMode::None;
    pendingBattleInvite_ = false;
    pendingInteractKind_ = CoopInteractKind::None;
    outgoingInteractKind_ = CoopInteractKind::None;
    ResetTradeStateLocked();
    ResetNativeBattleStateLocked();
    reconnectWindowUntilFrame_ = 0;
    droppedPartnerName_.clear();
    lastErrorMessage_.clear();

    StartNetworkThreadLocked();
    return true;
}

std::vector<DiscoveredRoom> CoopMemoryBridge::DiscoverLanRooms(uint16_t udpPort, uint32_t timeoutMs) {
    CoopTransportSocket probe;
    std::vector<DiscoveredRoom> rooms;
    if (!probe.Open(0, true)) {
        return rooms;
    }

    const auto start = std::chrono::steady_clock::now();
    const auto req = EncodePacket(CoopPacketType::Discover, 0, 1, 0, kFlagNone, nullptr, 0);
    probe.Broadcast(udpPort, req.data(), req.size());

    int64_t lastResendMs = 0;
    uint8_t buf[1024];
    while (true) {
        const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - start
        ).count();
        if (elapsed >= static_cast<long long>(timeoutMs)) {
            break;
        }
        // Re-broadcast once halfway through scan window for Wi-Fi reliability
        if (elapsed - lastResendMs >= 160) {
            probe.Broadcast(udpPort, req.data(), req.size());
            lastResendMs = elapsed;
        }
        PeerEndpoint sender{};
        int n = probe.RecvFrom(buf, sizeof(buf), sender);
        if (n > 0) {
            PacketHeader hdr{};
            std::vector<uint8_t> payload;
            if (DecodePacket(buf, static_cast<size_t>(n), hdr, payload) &&
                hdr.type == static_cast<uint8_t>(CoopPacketType::DiscoverReply) &&
                payload.size() == sizeof(DiscoverReplyPayload)) {
                DiscoverReplyPayload rep{};
                std::memcpy(&rep, payload.data(), sizeof(rep));
                DiscoveredRoom room{};
                room.endpoint = {sender.ip, rep.hostUdpPort};
                room.platform = static_cast<PlatformKind>(rep.platform);
                room.badgeCount = rep.badgeCount;
                room.hostLevelCap = rep.hostLevelCap;
                room.levelSyncEnabled = rep.levelSyncEnabled != 0;
                room.difficultyTier = static_cast<CoopDifficultyTier>(rep.difficultyTier);
                room.hostInBattle = rep.hostInBattle != 0;
                room.hostTrainerGender = rep.hostTrainerGender;
                room.hostAvatarGraphicId = rep.hostAvatarGraphicId;
                room.playerCount = rep.playerCount;
                room.maxPlayers = rep.maxPlayers;
                room.roomCode = std::string(rep.roomCode, strnlen(rep.roomCode, sizeof(rep.roomCode)));
                room.trainerName = std::string(rep.hostTrainerName, strnlen(rep.hostTrainerName, sizeof(rep.hostTrainerName)));
                room.romGameCode = std::string(rep.romGameCode, 4);
                room.rttMs = static_cast<uint32_t>(elapsed);

                bool dup = false;
                for (const auto& existing : rooms) {
                    if (existing.endpoint.ip == room.endpoint.ip && existing.endpoint.port == room.endpoint.port) {
                        dup = true;
                        break;
                    }
                }
                if (!dup) {
                    rooms.push_back(room);
                }
            }
        } else {
            std::this_thread::sleep_for(std::chrono::milliseconds(8));
        }
    }
    return rooms;
}

bool CoopMemoryBridge::JoinRoom(
    const PeerEndpoint& hostEndpoint,
    const uint8_t* guestEventWork,
    uint8_t guestBadgeMask,
    uint16_t guestConfig0,
    bool isReconnect
) {
    StopNetworkThread();
    std::lock_guard<std::mutex> lock(mutex_);
    if (!socket_.Open(0, true)) {
        lastErrorMessage_ = "Không thể mở socket UDP cục bộ.";
        return false;
    }
    isHost_ = false;
    connected_ = false;
    standbyHostInBattle_ = false;
    peerEndpoint_ = hostEndpoint;
    localBadgeMask_ = guestBadgeMask;
    localConfig0_ = guestConfig0;
    receivedSnapshotBytes_ = 0;
    incomingWorldSnapshot_.fill(0);
    reliableOutbox_.clear();
    seenPeerReliableSeqs_.clear();
    pendingInteractKind_ = CoopInteractKind::None;
    outgoingInteractKind_ = CoopInteractKind::None;
    ResetTradeStateLocked();
    ResetNativeBattleStateLocked();
    lastErrorMessage_.clear();

    if (guestEventWork) {
        std::memcpy(hostEventWorkCache_.data(), guestEventWork, RomConstants::kEventWorkSize);
    }

    const auto personalCap = ShadowWorldManager::EvaluateLevelCap(guestConfig0, guestBadgeMask, guestEventWork);
    HelloPayload hello{};
    hello.platform = static_cast<uint8_t>(localPlatform_);
    hello.badgeMask = guestBadgeMask;
    hello.config0 = guestConfig0;
    hello.personalLevelCap = personalCap.levelCap;
    hello.trainerGender = localOverworld_.trainerGender;
    hello.trainerAvatarClass = localOverworld_.trainerAvatarClass;
    hello.isReconnect = isReconnect ? 1 : 0;
    hello.avatarGraphicId = localOverworld_.avatarGraphicId;
    const std::string code = romGameCode_.empty() ? "IREO" : romGameCode_;
    std::memcpy(hello.romGameCode, code.data(), std::min<size_t>(4, code.size()));
    std::memcpy(hello.romSha256Prefix, romShaPrefix_.data(), sizeof(hello.romSha256Prefix));
    std::strncpy(hello.trainerName, localTrainerName_.c_str(), sizeof(hello.trainerName) - 1);

    SendReliableLocked(peerEndpoint_, CoopPacketType::Hello, &hello, sizeof(hello));
    StartNetworkThreadLocked();
    return true;
}

GuestMergeStats CoopMemoryBridge::LeaveRoom(uint8_t* outGuestPersonalEventWork) {
    StopNetworkThread();
    std::lock_guard<std::mutex> lock(mutex_);
    if (connected_ && socket_.IsOpen()) {
        if (outgoingNativeBattlePending_) {
            NativeBattleCancelPayload c{};
            c.battleId = activeNativeBattleId_;
            c.reason = 0u;
            const auto cancelPkt = EncodePacket(CoopPacketType::NativeBattleCancel, sessionId_, nextSeq_++, lastAckedSeq_, kFlagReliable, &c, sizeof(c));
            socket_.SendTo(peerEndpoint_, cancelPkt.data(), cancelPkt.size());
        }
        const auto bye = EncodePacket(CoopPacketType::Goodbye, sessionId_, nextSeq_++, lastAckedSeq_, kFlagReliable, nullptr, 0);
        socket_.SendTo(peerEndpoint_, bye.data(), bye.size());
    }
    GuestMergeStats stats{};
    if (!isHost_ && shadowWorld_.IsGuestSessionActive()) {
        if (outGuestPersonalEventWork) {
            stats = shadowWorld_.CommitToPersonalSave(outGuestPersonalEventWork);
        }
        shadowWorld_.EndSession();
    }
    socket_.Close();
    reliableOutbox_.clear();
    seenPeerReliableSeqs_.clear();
    connected_ = false;
    isHost_ = false;
    standbyHostInBattle_ = false;
    pendingBattleInvite_ = false;
    pendingInteractKind_ = CoopInteractKind::None;
    outgoingInteractKind_ = CoopInteractKind::None;
    ResetTradeStateLocked();
    partnerBattleRosterCount_ = 0;
    partnerLiveParty_.clear();
    partnerOverworld_ = OverworldStatePayload{};
    partnerFollowerVisible_ = false;

    if (nativeBattleActive_) {
        // CRITICAL: Never freeze the leaver's active battle! Switch disconnected remote seat(s)
        // to native Gen 5 AI Takeover until the current battle exits cleanly (and restores slots #4..#6 / EXP)!
        inCoopBattle_ = true;
        battleControlMode_ = CoopBattleControlMode::AiPartnerFailover;
        remoteAiFailoverMask_ = remoteClientMask_ ? remoteClientMask_ : static_cast<uint8_t>(1u << (nativeBattlePartnerClientId_ & 3u));
        const uint8_t aiOn = 1u;
        WriteRamBytes(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, battleAiFailoverActive), &aiOn, 1);
        WriteRamBytes(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, remoteAiFailoverMask), &remoteAiFailoverMask_, 1);
    } else {
        // Release any pending pre-battle intercept or Heap-4 remote launch cleanly!
        if (outgoingNativeBattlePending_) {
            const uint8_t solo = 3u;
            WriteRamBytes(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, battleHookState), &solo, 1);
        }
        if (remoteLaunchStartFrame_ != 0u) {
            const uint8_t abortFree = 4u;
            WriteRamBytes(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, remoteBattleLaunchReq), &abortFree, 1);
        }
        inCoopBattle_ = false;
        battleControlMode_ = CoopBattleControlMode::None;
        ResetNativeBattleStateLocked();
    }
    return stats;
}

void CoopMemoryBridge::ResetTradeStateLocked() {
    tradeSessionActive_ = false;
    localTradeSlot_ = -1;
    partnerTradeSlot_ = -1;
    localTradeConfirmed_ = false;
    partnerTradeConfirmed_ = false;
    partnerTradeOffer_ = CoopPartyMonSummary{};
    activeTradeId_ = 0;
    localTradeCommitSent_ = false;
    partnerTradeCommitReceived_ = false;
    pendingIncomingTradeMon_.fill(0);
}

void CoopMemoryBridge::SetLocalInSoloBattle(bool inSoloBattle) {
    std::lock_guard<std::mutex> lock(mutex_);
    const bool wasInBattle = localInSoloBattle_;
    localInSoloBattle_ = inSoloBattle;
    localOverworld_.inBattle = (localInSoloBattle_ || inCoopBattle_) ? 1 : 0;

    if (isHost_ && connected_ && wasInBattle && !inSoloBattle && !inCoopBattle_) {
        SendReliableLocked(peerEndpoint_, CoopPacketType::BattleEnd, nullptr, 0);
    }
}

void CoopMemoryBridge::OnVBlankFrame(uint32_t frameCounter) {
    std::lock_guard<std::mutex> lock(mutex_);
    lastFrameCounter_ = frameCounter;

    // Also pump directly on VBlank (important for synchronous unit tests that don't sleep!)
    PumpNetworkReceive(frameCounter);
    PumpReliableOutboxLocked(NowMs());

    // Mid-battle peer disconnect timeout detector (> 3.5s silence = 210 frames)
    if (connected_ && inCoopBattle_ && battleControlMode_ == CoopBattleControlMode::LivePartnerLockstep) {
        if (lastPeerRxFrame_ > 0 && frameCounter > lastPeerRxFrame_ + RomConstants::kCoopTurnTimeoutFrames) {
            TriggerMidBattleAiFailoverLocked(frameCounter);
        }
    }

    if (!connected_ && reconnectWindowUntilFrame_ > 0 && frameCounter > reconnectWindowUntilFrame_) {
        reconnectWindowUntilFrame_ = 0;
        droppedPartnerName_.clear();
    }

    ServiceLbc1Mailbox(frameCounter);
    ServiceDsr1LegacyMailbox(frameCounter);

    // Refresh live decrypted PokeParty every 15 frames when in-game
    if ((frameCounter % 15 == 0) && livePokePartyPtr_ >= RomConstants::kMainRamBase) {
        const size_t prevCount = localLiveParty_.size();
        const uint16_t prevLead = prevCount > 0 ? localLiveParty_[0].species : 0;
        RefreshLocalLivePartyLocked();
        if (connected_ && (localLiveParty_.size() != prevCount ||
            (!localLiveParty_.empty() && localLiveParty_[0].species != prevLead) ||
            (frameCounter % 90 == 0))) {
            SendPartySummaryLocked();
        }
    }

    // Scan live EventWork for newly triggered story/trainer flags every 30 frames
    if (connected_ && (frameCounter % 30 == 0) && liveEventWorkPtr_ >= RomConstants::kMainRamBase) {
        ScanAndBroadcastEventDeltasLocked();
    }

    // Send 30 Hz Overworld state updates (with exact Nate/Rosa objCode + smooth fx32 sub-tile coordinates!)
    if (connected_ && (frameCounter % 2 == 0)) {
        localOverworld_.inBattle = (localInSoloBattle_ || inCoopBattle_) ? 1 : 0;
        const auto pkt = EncodePacket(
            CoopPacketType::OverworldState,
            sessionId_,
            nextSeq_++,
            lastAckedSeq_,
            kFlagNone,
            &localOverworld_,
            sizeof(localOverworld_)
        );
        socket_.SendTo(peerEndpoint_, pkt.data(), pkt.size());
    }
}

void CoopMemoryBridge::TriggerMidBattleAiFailoverLocked(uint32_t frameCounter) {
    battleControlMode_ = CoopBattleControlMode::AiPartnerFailover;
    connected_ = false;
    droppedPartnerName_ = partnerName_;
    reconnectWindowUntilFrame_ = frameCounter + RomConstants::kCoopReconnectWindowFrames;
    remoteAiFailoverMask_ = remoteClientMask_ ? remoteClientMask_ : static_cast<uint8_t>(1u << (nativeBattlePartnerClientId_ & 3u));
    const uint8_t aiOn = 1u;
    WriteRamBytes(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, battleAiFailoverActive), &aiOn, 1);
    WriteRamBytes(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, remoteAiFailoverMask), &remoteAiFailoverMask_, 1);
}

void CoopMemoryBridge::ServiceLbc1Mailbox(uint32_t frameCounter) {
    if (!mainRam_ || mainRamSize_ < RomConstants::kMainRamSize4MB) {
        return;
    }

    const uint32_t existingMagic = ReadRam32(RomConstants::kCoopMailboxRamAddr);
    const bool coopActive = isHost_ || connected_ || inCoopBattle_;

    // Boot-safety guard: never touch 0x023A7800 before boot stabilizes unless ARM9 hook initialized LBC1!
    if (existingMagic != RomConstants::kCoopMagic) {
        if (!coopActive || frameCounter < RomConstants::kCoopBootRamGuardFrames) {
            return;
        }
    }

    CoopRamMailbox box{};
    if (!ReadRamBytes(RomConstants::kCoopMailboxRamAddr, &box, sizeof(box))) {
        return;
    }

    bool needFullWrite = false;
    if (box.magic != RomConstants::kCoopMagic) {
        std::memset(&box, 0, sizeof(box));
        box.magic = RomConstants::kCoopMagic;
        box.protocolVersion = 4;
        needFullWrite = true;
    }

    const bool aiFailover = (battleControlMode_ == CoopBattleControlMode::AiPartnerFailover);
    box.hostHeartbeatFrame = frameCounter;
    box.flags =
        (connected_ ? 1u : 0u) |
        (isHost_ ? 2u : 0u) |
        (levelSyncEnabled_ ? 4u : 0u) |
        (inCoopBattle_ ? 8u : 0u) |
        (aiFailover ? 16u : 0u) |
        (standbyHostInBattle_ ? 32u : 0u);

    // Read live local player telemetry & RAM pointers exported by CoopArm9_OnFrame!
    if (box.romHeartbeatFrame != 0) {
        romHookActive_ = true;
        localInOverworld_ = (box.localInOverworld != 0);
        partnerMmdlVisible_ = (box.partnerMmdlPtr >= RomConstants::kMainRamBase);
        partnerFollowerVisible_ = (box.partnerFollowerMmdlPtr >= RomConstants::kMainRamBase);
        livePokePartyPtr_ = box.pokePartyPtr;
        liveMyStatusPtr_ = box.myStatusPtr;
        liveZukanPtr_ = box.zukanPtr;
        liveEventWorkPtr_ = box.eventWorkPtr;

        if (localInOverworld_) {
            localOverworld_.mapId = box.localMapId;
            localOverworld_.matrixId = box.localMatrixId;
            localOverworld_.x = box.localX;
            localOverworld_.y = box.localY;
            localOverworld_.z = box.localZ;
            localOverworld_.fxX = box.localFxX;
            localOverworld_.fxY = box.localFxY;
            localOverworld_.fxZ = box.localFxZ;
            localOverworld_.dir = box.localDir;
            localOverworld_.moveAnim = box.localMoveAnim;
            localOverworld_.movementMode = box.localMovementMode;
            localOverworld_.trainerGender = box.localTrainerGender;
            if (box.localAvatarGraphicId != 0) {
                localOverworld_.avatarGraphicId = box.localAvatarGraphicId;
            }
            localBadgeMask_ = box.localBadgeMask;
            localConfig0_ = box.localConfig0;

            // Export local Following Pokemon (0x00FE) live state for real-time Partner rendering!
            localOverworld_.followerPresent = box.localFollowerPresent;
            localOverworld_.followerDir = box.localFollowerDir;
            localOverworld_.followerObjCode = box.localFollowerObjCode;
            localOverworld_.followerParam0 = box.localFollowerParam0;
            localOverworld_.followerDrawStatus = box.localFollowerDrawStatus;
            localOverworld_.followerFxX = box.localFollowerFxX;
            localOverworld_.followerFxY = box.localFollowerFxY;
            localOverworld_.followerFxZ = box.localFollowerFxZ;

            if (box.partnerInteractSeq != lastSeenInteractSeq_) {
                lastSeenInteractSeq_ = box.partnerInteractSeq;
                inGameInteractPending_ = true;
            }
        }

        // Read Host's live EventWork for LevelCap/Sync telemetry.
        // IMPORTANT: NEVER bulk-overwrite Guest's entire EventWork RAM every frame! Doing so
        // when Host is on Home Screen (zeros) or on another map corrupts Guest's active scene
        // WorkVars and breaks NPCs/triggers/cutscenes! Only explicit EventDeltas apply to Guest.
        if (isHost_ && box.eventWorkPtr >= RomConstants::kMainRamBase) {
            ReadRamBytes(box.eventWorkPtr, hostEventWorkCache_.data(), RomConstants::kEventWorkSize);
        }
    }

    // Write remote partner Overworld Actor state (ARM9 CoopArm9_OnFrame spawns & moves real MMdl objId=0x00FE!)
    // Universal All-Map Visibility across ALL 600+ maps in Legend Black 2:
    //   - Exact same zoneId (cities, routes, indoor houses, Gyms, PokéCenters, caves), OR
    //   - Both on Unova seamless Overworld Matrix 0 (e.g. Aspertia City <-> Route 19 <-> Floccesy Town <-> all Unova routes!)
    //   - AND within active 3D chunk range (|dx| <= 16 && |dy| <= 16) so off-screen actors despawn & respawn cleanly!
    const bool partnerValidPos = (partnerOverworld_.mapId != 0);
    const int dx = std::abs(static_cast<int>(partnerOverworld_.x) - static_cast<int>(localOverworld_.x));
    const int dy = std::abs(static_cast<int>(partnerOverworld_.y) - static_cast<int>(localOverworld_.y));
    const bool sameZone = localInOverworld_ && (localOverworld_.mapId != 0) && (partnerOverworld_.mapId == localOverworld_.mapId);
    // In Pokémon Black 2 (IREO), Unova's seamless outdoor overworld matrix is Matrix 0 / 210 (seasonal variants 210..213)
    const bool isSeamlessOverworldMat = (localOverworld_.matrixId == 0u || (localOverworld_.matrixId >= 210u && localOverworld_.matrixId <= 219u));
    const bool sameSeamlessMatrix = localInOverworld_ && isSeamlessOverworldMat && (partnerOverworld_.matrixId == localOverworld_.matrixId);
    const bool inRenderRange = (dx <= 16 && dy <= 16);
    box.partnerPresent = (connected_ && !standbyHostInBattle_ && partnerValidPos && (sameZone || sameSeamlessMatrix) && inRenderRange) ? 1 : 0;
    box.partnerMapId = partnerOverworld_.mapId;
    box.partnerMatrixId = partnerOverworld_.matrixId;
    box.partnerX = partnerOverworld_.x;
    box.partnerY = partnerOverworld_.y;
    box.partnerZ = partnerOverworld_.z;
    // Always supply valid fx32 coordinates so ARM9 MMdl_SetPos gets exact world coordinates!
    const int32_t targetFxX = partnerOverworld_.fxX != 0
        ? partnerOverworld_.fxX
        : ((static_cast<int32_t>(partnerOverworld_.x) << 16) | 0x8000);
    const int32_t targetFxY = partnerOverworld_.fxY != 0
        ? partnerOverworld_.fxY
        : ((static_cast<int32_t>(partnerOverworld_.y) << 16) | 0x8000);
    const int32_t targetFxZ = partnerOverworld_.fxZ != 0 ? partnerOverworld_.fxZ : box.localFxZ;
    box.partnerFxX = targetFxX;
    box.partnerFxY = targetFxY;
    box.partnerFxZ = targetFxZ;
    box.partnerDir = partnerOverworld_.dir;

    // Compute smooth Gen 5 field_comm_actor.c drawStatus (0=idle, 3=walk, 0xA=run)
    const int32_t motionDelta = std::abs(targetFxX - lastPartnerFxX_) + std::abs(targetFxY - lastPartnerFxY_);
    if (motionDelta > 0) {
        lastPartnerFxX_ = targetFxX;
        lastPartnerFxY_ = targetFxY;
        partnerLastAnimCode_ = (motionDelta >= 0x3000) ? 0x0Au : 0x03u;
        partnerMotionHoldFrames_ = 6; // Hold walk/run pose smoothly between 30 Hz UDP ticks!
    } else if (partnerMotionHoldFrames_ > 0) {
        --partnerMotionHoldFrames_;
    } else {
        partnerLastAnimCode_ = (partnerOverworld_.moveAnim != 0) ? 0x03u : 0x00u;
    }
    box.partnerMoveAnim = partnerLastAnimCode_;
    box.partnerMovementMode = partnerOverworld_.movementMode;
    box.partnerLeadSpecies = partnerOverworld_.leadSpecies;
    box.partnerBadgeCount = partnerOverworld_.badgeCount;
    box.partnerLevelCap = partnerOverworld_.personalLevelCap;
    box.partnerTrainerGender = partnerOverworld_.trainerGender;
    box.partnerTrainerAvatarClass = partnerOverworld_.trainerAvatarClass;
    // Always use universal protagonist walk/run objCode (0x00E7 Nate / 0x00F0 Rosa) like field_comm_actor.c
    // so Partner NEVER vanishes when running, biking, or entering any indoor/outdoor map in the ROM hack!
    box.partnerAvatarGraphicId = partnerOverworld_.trainerGender
        ? RomConstants::kDefaultFemaleOverworldGraphicId
        : RomConstants::kDefaultMaleOverworldGraphicId;

    // Write Host-Authoritative Wild Encounter & Phenomenon Sync
    if (wildSyncEnabled_ && connected_) {
        box.syncedLcgSeed = activeWildSync_.lcgSeed;
        box.syncedPhenomMapId = activeWildSync_.mapId;
        box.syncedPhenomActive = activeWildSync_.phenomenonActive;
        box.syncedPhenomType = activeWildSync_.phenomenonType;
        box.syncedPhenomX = activeWildSync_.phenomX;
        box.syncedPhenomY = activeWildSync_.phenomY;
        box.syncedWildSpecies = activeWildSync_.lockedSpecies;
        box.syncedWildLevel = activeWildSync_.lockedLevel;
        box.syncedWildPid = activeWildSync_.lockedPid;
    }

    box.effectiveLevelCap = shadowWorld_.IsGuestSessionActive()
        ? shadowWorld_.EffectiveExpLevelCap()
        : ShadowWorldManager::EvaluateLevelCap(localConfig0_, localBadgeMask_, hostEventWorkCache_.data()).levelCap;
    box.battleLevelSyncCap = shadowWorld_.IsGuestSessionActive()
        ? shadowWorld_.EffectiveBattleSyncCap()
        : 0;
    box.coopDifficultyTier = static_cast<uint8_t>(difficultyTier_);
    box.battleAiFailoverActive = aiFailover ? 1 : 0;
    box.battleState = inCoopBattle_ ? (aiFailover ? 5 : 2) : (pendingBattleInvite_ ? 1 : 0);
    box.ballThrowOwner = currentTurnBallOwner_;
    box.maxPartyPerPlayer = RomConstants::kMaxCoopPartyPerPlayer;
    box.enemyDoubleAiFlags = (difficultyTier_ == CoopDifficultyTier::StandardRom)
        ? 0x07
        : RomConstants::kGen5ExpertDoubleAiFlags;

    // Write Partner's Following Pokemon (0x00ED) desired state so ARM9 spawns & bounces it right behind Partner!
    box.partnerFollowerPresent = (box.partnerPresent && partnerOverworld_.followerPresent && partnerOverworld_.followerObjCode != 0u) ? 1u : 0u;
    box.partnerFollowerDir = partnerOverworld_.followerDir & 3u;
    box.partnerFollowerObjCode = partnerOverworld_.followerObjCode;
    box.partnerFollowerParam0 = partnerOverworld_.followerParam0;
    box.partnerFollowerDrawStatus = partnerOverworld_.followerDrawStatus;
    box.partnerFollowerFxX = partnerOverworld_.followerFxX != 0 ? partnerOverworld_.followerFxX : targetFxX;
    box.partnerFollowerFxY = partnerOverworld_.followerFxY != 0 ? partnerOverworld_.followerFxY : targetFxY;
    box.partnerFollowerFxZ = partnerOverworld_.followerFxZ != 0 ? partnerOverworld_.followerFxZ : targetFxZ;

    // First initialization writes the full zeroed struct so +0x0C..+0x53 never hold stale RAM bytes;
    // subsequent frames write ONLY emulator-owned fields (do NOT overwrite ARM9 telemetry!).
    if (!needFullWrite) {
        WriteRam32(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, magic), box.magic);
        WriteRam32(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, protocolVersion), box.protocolVersion);
        WriteRam32(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, hostHeartbeatFrame), box.hostHeartbeatFrame);
        WriteRam32(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, flags), box.flags);
        WriteRamBytes(
            RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, partnerPresent),
            &box.partnerPresent,
            offsetof(CoopRamMailbox, localMatrixId) - offsetof(CoopRamMailbox, partnerPresent)
        );
        WriteRamBytes(
            RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, partnerMatrixId),
            &box.partnerMatrixId,
            sizeof(box.partnerMatrixId)
        );
        WriteRamBytes(
            RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, partnerFollowerPresent),
            &box.partnerFollowerPresent,
            offsetof(CoopRamMailbox, partnerFollowerMmdlPtr) - offsetof(CoopRamMailbox, partnerFollowerPresent)
        );
    } else {
        WriteRamBytes(RomConstants::kCoopMailboxRamAddr, &box, sizeof(box));
    }

    if (romHookActive_) {
        ServiceNativeBattleEngineLocked(box, frameCounter);
    }
}

void CoopMemoryBridge::ResetNativeBattleStateLocked() {
    nativeBattleActive_ = false;
    nativeBattleIsPvp_ = false;
    nativeBattleIsInitiator_ = false;
    outgoingNativeBattlePending_ = false;
    pendingPartnerAcceptLaunch_ = false;
    activeNativeBattleId_ = 0;
    nativeBattleInviteSentFrame_ = 0;
    remoteLaunchStartFrame_ = 0;
    nativeBattleLocalClientId_ = 0;
    nativeBattlePartnerClientId_ = 2;
    remoteClientMask_ = 0;
    remoteAiFailoverMask_ = 0;
    lastForwardedTxActionSeq_ = 0;
    nextRxSeatPushSeq_.fill(1u);
    desiredBattleHookState_ = 0;
    desiredRemoteLaunchReq_ = 0;
    nativeBattleData_ = PendingNativeBattleData{};
    for (auto& q : rxSeatQueues_) q.clear();
    hasOrigLivePartySnapshot_ = false;
    origLivePartyCount_ = 0;
    hasGuestBattlePartyMirror_ = false;
    guestBattlePartyMonCount_ = 0;
    hasGuestCaughtMon_ = false;
}

void CoopMemoryBridge::ReadTrainerDataFromRamLocked(
    uint32_t tdPtr,
    uint32_t& outTrId,
    uint32_t& outTrType,
    uint32_t& outAiBit,
    uint16_t outItems[4],
    uint16_t outNameUtf16[16]
) const {
    outTrId = 0;
    outTrType = 0;
    outAiBit = 0x07;
    for (int i = 0; i < 4; ++i) outItems[i] = 0;
    for (int i = 0; i < 16; ++i) outNameUtf16[i] = 0xFFFFu;
    if (!IsValidMainRamPtr(tdPtr)) {
        return;
    }
    outTrId = ReadRam32(tdPtr + 0x00u);
    outTrType = ReadRam32(tdPtr + 0x04u);
    outAiBit = ReadRam32(tdPtr + 0x08u);
    ReadRamBytes(tdPtr + 0x0Cu, outItems, 8u);
    const uint32_t strBufPtr = ReadRam32(tdPtr + 0x14u);
    if (IsValidMainRamPtr(strBufPtr)) {
        ReadRamBytes(strBufPtr + 0x08u, outNameUtf16, 32u);
    }
}

void CoopMemoryBridge::WriteTrainerDataToRamLocked(
    uint32_t tdPtr,
    uint32_t trId,
    uint32_t trType,
    uint32_t aiBit,
    const uint16_t items[4],
    const uint16_t nameUtf16[16]
) {
    if (!IsValidMainRamPtr(tdPtr)) {
        return;
    }
    WriteRam32(tdPtr + 0x00u, trId);
    WriteRam32(tdPtr + 0x04u, trType);
    WriteRam32(tdPtr + 0x08u, aiBit);
    WriteRamBytes(tdPtr + 0x0Cu, items, 8u);
    const uint32_t strBufPtr = ReadRam32(tdPtr + 0x14u);
    if (IsValidMainRamPtr(strBufPtr)) {
        uint16_t len = 0;
        while (len < 15u && nameUtf16[len] != 0xFFFFu && nameUtf16[len] != 0x0000u) {
            ++len;
        }
        WriteRamBytes(strBufPtr + 0x02u, &len, sizeof(len));
        WriteRamBytes(strBufPtr + 0x08u, nameUtf16, 32u);
    }
}

void CoopMemoryBridge::ReadLocalMyStatusGenderAndNameLocked(uint8_t& outGender, std::string& outName) const {
    outGender = localOverworld_.trainerGender ? 1u : 0u;
    outName = localTrainerName_;
    if (!IsValidMainRamPtr(liveMyStatusPtr_)) {
        return;
    }
    uint8_t rawGender = 0;
    if (ReadRamBytes(liveMyStatusPtr_ + 0x21u, &rawGender, 1u)) {
        outGender = (rawGender != 0u) ? 1u : 0u;
    }
    uint16_t rawName[8] = {};
    if (ReadRamBytes(liveMyStatusPtr_ + 0x04u, rawName, sizeof(rawName))) {
        std::string decoded;
        for (int i = 0; i < 8; ++i) {
            const uint16_t ch = rawName[i];
            if (ch == 0xFFFFu || ch == 0x0000u) break;
            if (ch >= 0x20u && ch < 0x7Fu) {
                decoded.push_back(static_cast<char>(ch));
            }
        }
        if (!decoded.empty()) {
            outName = decoded;
        }
    }
}

void CoopMemoryBridge::InstallDynamicBattleHooksLocked() {
    if (!mainRam_ || mainRamSize_ < RomConstants::kMainRamSize4MB) {
        return;
    }

    // 1. Keep ARM9 Native Battle Engine resident at 0x02002800 (752 bytes, 0-ref RWX zone)
    uint32_t blobWord0 = 0;
    std::memcpy(&blobWord0, kCoopBattleArm9Code.data(), 4);
    if (ReadRam32(kCoopBattleCodeRamAddr) != blobWord0) {
        WriteRamBytes(kCoopBattleCodeRamAddr, kCoopBattleArm9Code.data(), kCoopBattleArm9Code.size());
    }

    // 2. Patch OV[12] EventBattle_Main 6 literal pointers when OV[12] is loaded
    if (ReadRam32(RomConstants::kOv12AddMmdlAddr) == RomConstants::kOv12AddMmdlSig) {
        const bool wantOv12Hook = connected_ || nativeBattleActive_;
        for (uint32_t slotAddr : kOv12EventBattleMainPtrSlots) {
            const uint32_t cur = ReadRam32(slotAddr);
            if (wantOv12Hook && cur == kOv12EventBattleMainOrigPtr) {
                WriteRam32(slotAddr, kCoopEventBattleMainHookPtr);
            } else if (!wantOv12Hook && cur == kCoopEventBattleMainHookPtr) {
                WriteRam32(slotAddr, kOv12EventBattleMainOrigPtr);
            }
        }
    }

    // 3. Patch OV[167] Battle Engine (PRNG sync + ALL 3 BTL_ADAPTER_ReturnData lockstep sites + Guest view/UI)
    const uint32_t blSeed = EncodeThumbBl(kOv167SeedCallAddr, kCoopBattleCodeRamAddr + 0x08u);
    const uint32_t blAdapter1 = EncodeThumbBl(kOv167AdapterCallAddr, kCoopBattleCodeRamAddr + 0x0Cu);
    const uint32_t blAdapter2 = EncodeThumbBl(kOv167AdapterCall2Addr, kCoopBattleCodeRamAddr + 0x0Cu);
    const uint32_t blAdapter3 = EncodeThumbBl(kOv167AdapterCall3Addr, kCoopBattleCodeRamAddr + 0x0Cu);
    const uint32_t blPvpClient1 = EncodeThumbBl(kOv167PvpClient1CallAddr, kCoopBattleCodeRamAddr + 0x10u);

    const uint32_t curSeed = ReadRam32(kOv167SeedCallAddr);
    const uint32_t curAdapter1 = ReadRam32(kOv167AdapterCallAddr);
    const uint32_t curAdapter2 = ReadRam32(kOv167AdapterCall2Addr);
    const uint32_t curAdapter3 = ReadRam32(kOv167AdapterCall3Addr);
    const bool ov167Resident =
        (curSeed == kOv167SeedCallOrig || curSeed == blSeed) &&
        (curAdapter1 == kOv167AdapterCallOrig || curAdapter1 == blAdapter1) &&
        (curAdapter3 == kOv167AdapterCall3Orig || curAdapter3 == blAdapter3);

    if (ov167Resident) {
        if (nativeBattleActive_) {
            if (curSeed != blSeed) WriteRam32(kOv167SeedCallAddr, blSeed);
            if (curAdapter1 != blAdapter1) WriteRam32(kOv167AdapterCallAddr, blAdapter1);
            if (curAdapter2 != blAdapter2) WriteRam32(kOv167AdapterCall2Addr, blAdapter2);
            if (curAdapter3 != blAdapter3) WriteRam32(kOv167AdapterCall3Addr, blAdapter3);
            WriteRamBytes(kOv167AttachViewBeqAddr, &kThumbNop, 2);
            WriteRamBytes(kOv167SingleTrInitBneAddr, &kOv167SingleTrInitBAlways, 2);
            WriteRamBytes(kOv167SetModeAddr, &kOv167SetModeForced, 2);

            if (nativeBattleIsPvp_ && nativeBattleLocalClientId_ == 1u) {
                // Guest 1v1 PvP: client[1] = Human UI, client[0] = Lockstepped Host
                WriteRamBytes(kOv167MultiCmpAddr, &kOv167MultiCmpOrig, 2);
                WriteRamBytes(kOv167PvpClient0AiAddr, &kOv167PvpClient0AiSet, 2);
                WriteRam32(kOv167PvpClient1CallAddr, blPvpClient1);
            } else {
                // Multi-Battle (scalable for ANY seat 0..3: 2v2 Co-op, 3P/4P Multi/PvP!) or Host PvP (seat 0):
                const uint16_t cmpSeat = static_cast<uint16_t>(0x2D00u | (nativeBattleLocalClientId_ & 3u));
                WriteRamBytes(kOv167MultiCmpAddr, &cmpSeat, 2);
                WriteRamBytes(kOv167PvpClient0AiAddr, &kOv167PvpClient0AiOrig, 2);
                WriteRam32(kOv167PvpClient1CallAddr, kOv167PvpClient1CallOrig);
            }
        } else {
            // Solo battle: restore 100% untouched OV[167] instructions!
            if (curSeed != kOv167SeedCallOrig) WriteRam32(kOv167SeedCallAddr, kOv167SeedCallOrig);
            if (curAdapter1 != kOv167AdapterCallOrig) WriteRam32(kOv167AdapterCallAddr, kOv167AdapterCallOrig);
            if (curAdapter2 != kOv167AdapterCall2Orig) WriteRam32(kOv167AdapterCall2Addr, kOv167AdapterCall2Orig);
            if (curAdapter3 != kOv167AdapterCall3Orig) WriteRam32(kOv167AdapterCall3Addr, kOv167AdapterCall3Orig);
            WriteRamBytes(kOv167AttachViewBeqAddr, &kOv167AttachViewBeqOrig, 2);
            WriteRamBytes(kOv167SingleTrInitBneAddr, &kOv167SingleTrInitBneOrig, 2);
            WriteRamBytes(kOv167SetModeAddr, &kOv167SetModeOrig, 2);
            WriteRamBytes(kOv167MultiCmpAddr, &kOv167MultiCmpOrig, 2);
            WriteRamBytes(kOv167PvpClient0AiAddr, &kOv167PvpClient0AiOrig, 2);
            WriteRam32(kOv167PvpClient1CallAddr, kOv167PvpClient1CallOrig);
        }
    }
}

void CoopMemoryBridge::BeginInitiatorCoopInterceptLocked(CoopRamMailbox& box, uint32_t frameCounter) {
    const uint32_t setupPtr = box.capturedBtlSetupPtr;
    if (!IsValidMainRamPtr(setupPtr) || !connected_) {
        const uint8_t solo = 3u;
        WriteRamBytes(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, battleHookState), &solo, 1);
        return;
    }

    const uint32_t competitor = ReadRam32(setupPtr + 0x00u);
    const uint32_t origRule = ReadRam32(setupPtr + 0x04u);
    uint8_t origMulti = 0;
    ReadRamBytes(setupPtr + 0x22u, &origMulti, 1);
    const uint32_t p0 = ReadRam32(setupPtr + 0x24u);
    const uint32_t p1 = ReadRam32(setupPtr + 0x28u);
    const uint32_t p3 = ReadRam32(setupPtr + 0x30u);

    // Do not hijack already-scripted multi-battles (e.g., Hugh/Bianca tag battles) or invalid setups
    if (origMulti != 0u || !IsValidMainRamPtr(p0) || !IsValidMainRamPtr(p1)) {
        const uint8_t solo = 3u;
        WriteRamBytes(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, battleHookState), &solo, 1);
        return;
    }

    const uint32_t c0Orig = ReadRam32(p0 + 4u);
    uint32_t c1 = ReadRam32(p1 + 4u);
    const uint32_t c3 = IsValidMainRamPtr(p3) ? ReadRam32(p3 + 4u) : 0u;
    if (c0Orig == 0u || c0Orig > 6u || c1 == 0u || c1 > 6u) {
        const uint8_t solo = 3u;
        WriteRamBytes(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, battleHookState), &solo, 1);
        return;
    }

    // Gen 5 OV[167] PP_A Multi-Battle (2 Allies vs 1 Enemy) sends out 2 enemy Pokemon at turn 0
    // (just like Hugh/Bianca wild double-grass co-op in Black 2!). If a single Wild encounter or
    // 1-mon Route Trainer only has 1 Pokemon, duplicate slot 0 into slot 1 so both enemy slots are
    // valid 220-byte Gen 5 PartyPokemon structs and 2v2 Co-op never aborts on a NULL enemy bpp!
    if (c1 == 1u && c3 == 0u) {
        uint8_t mon0[220];
        if (ReadRamBytes(p1 + 8u, mon0, 220u)) {
            WriteRamBytes(p1 + 8u + 220u, mon0, 220u);
            WriteRam32(p1 + 4u, 2u);
            c1 = 2u;
        }
    }

    // Snapshot Initiator's full live PokeParty (so slots #4..#6 are NEVER lost after 3+3 battle!)
    hasOrigLivePartySnapshot_ = false;
    bool initiatorFirst3HasAlive = false;
    if (IsValidMainRamPtr(livePokePartyPtr_)) {
        const uint32_t liveCnt = ReadRam32(livePokePartyPtr_ + 4u);
        if (liveCnt >= 1u && liveCnt <= 6u) {
            origLivePartyCount_ = liveCnt;
            for (uint32_t i = 0; i < liveCnt; ++i) {
                ReadRamBytes(livePokePartyPtr_ + 8u + i * 220u, origLivePartyRaw_[i].data(), 220u);
                if (i < RomConstants::kMaxCoopPartyPerPlayer) {
                    DecryptedGen5Mon dec{};
                    if (DecryptGen5PartyPokemon(origLivePartyRaw_[i].data(), dec) && dec.currentHp > 0u) {
                        initiatorFirst3HasAlive = true;
                    }
                }
            }
            hasOrigLivePartySnapshot_ = true;
        }
    }

    // If Initiator's first 3 mons are ALL fainted (e.g., consecutive Elite Four gauntlet!), keep full party
    // so Host never enters battle with 0 healthy Pokemon; otherwise enforce standard 3+3 Co-op cap!
    const uint8_t c0Capped = initiatorFirst3HasAlive
        ? static_cast<uint8_t>(std::min<uint32_t>(c0Orig, RomConstants::kMaxCoopPartyPerPlayer))
        : static_cast<uint8_t>(std::min<uint32_t>(c0Orig, 6u));
    const uint8_t targetMultiMode = (c3 > 0u && c3 <= 6u) ? 1u : 5u; // 1=PP_AA (2v2), 5=PP_A (2v1)

    NativeBattleInvitePayload inv{};
    activeNativeBattleId_ = (static_cast<uint32_t>(NowMs() & 0x7FFFFFFFu) ^ (frameCounter << 16)) | 1u;
    inv.battleId = activeNativeBattleId_;
    inv.mode = 1u; // Co-op 2v2 Multi-Battle
    inv.competitor = static_cast<uint8_t>(competitor & 0xFFu);
    inv.rule = 1u; // Double Battle (2 Allies vs Enemy!)
    inv.multiMode = targetMultiMode;
    uint8_t myGender = 0;
    std::string myName;
    ReadLocalMyStatusGenderAndNameLocked(myGender, myName);
    inv.initiatorGender = myGender;
    inv.mapId = localOverworld_.mapId;
    ReadRamBytes(setupPtr + 0x08u, inv.fieldSit, 16u);
    ReadRamBytes(setupPtr + 0x18u, &inv.bgmId, 2u);
    ReadRamBytes(setupPtr + 0x1Au, &inv.winBgmId, 2u);

    // Classify battleKind for clear UI banner (0=Wild, 1=Trainer, 2=Gym, 3=Story)
    if (inv.competitor == 0u) {
        inv.battleKind = 0u;
    } else if (inv.mapId == 436u || inv.bgmId == 0x045Du || inv.bgmId == 0x045Eu) {
        inv.battleKind = 2u; // Gym Leader
    } else if (origRule == 1u && c3 > 0u) {
        inv.battleKind = 3u;
    } else {
        inv.battleKind = 1u; // Route / Story Trainer
    }

    for (int i = 0; i < 6; ++i) {
        inv.prngSeed[i] = static_cast<uint32_t>(StepGen5Lcg(worldLcgSeed_) >> 16);
        if (inv.prngSeed[i] == 0u) inv.prngSeed[i] = 0x13579BDFu ^ static_cast<uint32_t>(i * 0x10101u);
    }

    inv.partyCount[0] = c0Capped;
    inv.partyCount[1] = static_cast<uint8_t>(c1);
    inv.partyCount[2] = 0u;
    inv.partyCount[3] = static_cast<uint8_t>(c3 <= 6u ? c3 : 0u);

    for (int s = 0; s < 4; ++s) {
        const uint32_t tdPtr = ReadRam32(setupPtr + 0x48u + static_cast<uint32_t>(s) * 4u);
        ReadTrainerDataFromRamLocked(
            tdPtr,
            inv.trainerTrId[s],
            inv.trainerTrType[s],
            inv.trainerAiBit[s],
            inv.trainerItems[s],
            inv.trainerNameUtf16[s]
        );
    }
    if (difficultyTier_ != CoopDifficultyTier::StandardRom && inv.competitor != 0u) {
        inv.trainerAiBit[1] |= RomConstants::kGen5ExpertDoubleAiFlags;
        if (inv.partyCount[3] > 0u) {
            inv.trainerAiBit[3] |= RomConstants::kGen5ExpertDoubleAiFlags;
        }
    }
    std::strncpy(inv.initiatorName, myName.c_str(), sizeof(inv.initiatorName) - 1);

    nativeBattleData_ = PendingNativeBattleData{};
    nativeBattleData_.invite = inv;
    nativeBattleData_.hasInvite = true;
    nativeBattleIsInitiator_ = true;
    nativeBattleIsPvp_ = false;
    outgoingNativeBattlePending_ = true;
    nativeBattleInviteSentFrame_ = frameCounter;

    // Send Invite + all raw 220B PartyPokemon chunks for Slot 0 (Initiator's 3), Slot 1 (Enemy1), Slot 3 (Enemy2)
    SendReliableLocked(peerEndpoint_, CoopPacketType::NativeBattleInvite, &inv, sizeof(inv));

    const uint32_t slotPtrs[4] = {p0, p1, 0u, p3};
    for (int s : {0, 1, 3}) {
        const uint8_t cnt = inv.partyCount[s];
        for (uint8_t idx = 0; idx < cnt; ++idx) {
            NativeBattleMonChunkPayload chunk{};
            chunk.battleId = activeNativeBattleId_;
            chunk.partySlot = static_cast<uint8_t>(s);
            chunk.monIndex = idx;
            chunk.totalInSlot = cnt;
            ReadRamBytes(slotPtrs[s] + 8u + static_cast<uint32_t>(idx) * 220u, chunk.rawPartyPokemon220, 220u);
            std::memcpy(nativeBattleData_.slotMons[s][idx].data(), chunk.rawPartyPokemon220, 220u);
            nativeBattleData_.slotReceivedMask[s] |= static_cast<uint8_t>(1u << idx);
            SendReliableLocked(peerEndpoint_, CoopPacketType::NativeBattleMonChunk, &chunk, sizeof(chunk));
        }
    }
}

void CoopMemoryBridge::CompleteInitiatorCoopFillLocked(CoopRamMailbox& box) {
    const uint32_t setupPtr = box.capturedBtlSetupPtr;
    const uint32_t p2 = box.allocPartyPtr[2];
    const uint32_t t2 = box.allocTrainerPtr[2];
    if (!IsValidMainRamPtr(setupPtr) || !IsValidMainRamPtr(p2) || !IsValidMainRamPtr(t2)) {
        const uint8_t solo = 3u;
        WriteRamBytes(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, battleHookState), &solo, 1);
        outgoingNativeBattlePending_ = false;
        return;
    }

    const auto& inv = nativeBattleData_.invite;
    const uint8_t joinerCount = std::min<uint8_t>(nativeBattleData_.ready.joinerPartyCount, RomConstants::kMaxCoopPartyPerPlayer);

    // 1. Fill Partner's Heap-4 PokeParty[2] with Partner's real 220B Gen 5 PartyPokemon structs
    WriteRam32(p2 + 0u, 6u);
    WriteRam32(p2 + 4u, joinerCount);
    for (uint8_t i = 0; i < joinerCount; ++i) {
        WriteRamBytes(p2 + 8u + static_cast<uint32_t>(i) * 220u, nativeBattleData_.slotMons[2][i].data(), 220u);
    }

    // 2. Fill Partner's TrainerData[2] with Partner's real gender (Nate=0/Rosa=1) and UTF-16 name
    uint16_t partnerItems[4] = {0, 0, 0, 0};
    uint16_t partnerNameUtf16[16];
    const std::string joinerName(
        nativeBattleData_.ready.joinerName,
        strnlen(nativeBattleData_.ready.joinerName, sizeof(nativeBattleData_.ready.joinerName))
    );
    AsciiToGen5Utf16(joinerName.empty() ? partnerName_ : joinerName, partnerNameUtf16);
    WriteTrainerDataToRamLocked(
        t2,
        1u, // Non-zero trId so OV[167] 0x0219A162 uses our TrainerData (exact Nate/Rosa class + UTF-16 name)!
        nativeBattleData_.ready.joinerGender ? 1u : 0u,
        0x07u,
        partnerItems,
        partnerNameUtf16
    );

    // 3. Upgrade Initiator's BtlSetup in-place to 2v2 Multi-Battle (3+3 rule!)
    const uint32_t p0 = ReadRam32(setupPtr + 0x24u);
    if (IsValidMainRamPtr(p0)) {
        const uint32_t curC0 = ReadRam32(p0 + 4u);
        if (curC0 > inv.partyCount[0] && inv.partyCount[0] >= 1u) {
            WriteRam32(p0 + 4u, inv.partyCount[0]);
        }
    }
    WriteRam32(setupPtr + 0x04u, 1u); // Double Battle
    const uint8_t commMode = 0u;
    const uint8_t myCid = 0u;
    WriteRamBytes(setupPtr + 0x20u, &commMode, 1);
    WriteRamBytes(setupPtr + 0x21u, &myCid, 1);
    WriteRamBytes(setupPtr + 0x22u, &inv.multiMode, 1);

    // Match boosted enemy AI on both consoles for bit-identical AI decisions!
    if (difficultyTier_ != CoopDifficultyTier::StandardRom && inv.competitor != 0u) {
        const uint32_t t1 = ReadRam32(setupPtr + 0x4Cu);
        if (IsValidMainRamPtr(t1)) WriteRam32(t1 + 0x08u, inv.trainerAiBit[1]);
        const uint32_t t3 = ReadRam32(setupPtr + 0x54u);
        if (IsValidMainRamPtr(t3)) WriteRam32(t3 + 0x08u, inv.trainerAiBit[3]);
    }

    // 4. Arm Lockstep Mailbox + 4-Seat Multi-Client RX Rings + OV[167] Hooks!
    nativeBattleActive_ = true;
    nativeBattleIsPvp_ = false;
    nativeBattleLocalClientId_ = 0u;
    nativeBattlePartnerClientId_ = 2u;
    remoteClientMask_ = static_cast<uint8_t>(1u << nativeBattlePartnerClientId_);
    remoteAiFailoverMask_ = 0u;
    outgoingNativeBattlePending_ = false;
    inCoopBattle_ = true;
    battleControlMode_ = CoopBattleControlMode::LivePartnerLockstep;
    battleTurnNumber_ = 1;
    lastForwardedTxActionSeq_ = 0;
    nextRxSeatPushSeq_.fill(1u);
    for (auto& q : rxSeatQueues_) q.clear();

    WriteRamBytes(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, localBattleClientId), &nativeBattleLocalClientId_, 1);
    WriteRamBytes(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, partnerBattleClientId), &nativeBattlePartnerClientId_, 1);
    WriteRamBytes(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, remoteClientMask), &remoteClientMask_, 1);
    WriteRamBytes(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, remoteAiFailoverMask), &remoteAiFailoverMask_, 1);
    WriteRamBytes(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, battlePrngSeed), inv.prngSeed, sizeof(inv.prngSeed));
    const uint16_t zeroSeq = 0u, oneSeq = 1u;
    const uint32_t zeroIdx = 0u;
    const uint8_t lockOn = 1u;
    const uint8_t aiOff = 0u;
    WriteRamBytes(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, battleAiFailoverActive), &aiOff, 1);
    WriteRamBytes(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, txActionSeq), &zeroSeq, 2);
    WriteRamBytes(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, rxActionSeq), &zeroSeq, 2);
    WriteRamBytes(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, expectedRxActionSeq), &oneSeq, 2);
    WriteRam32(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, txRingWriteIdx), zeroIdx);
    WriteRam32(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, txRingReadIdx), zeroIdx);
    for (uint32_t s = 0; s < 4u; ++s) {
        const uint32_t seatBase = RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, rxSeats) + s * sizeof(CoopBattleSeatRx);
        WriteRam32(seatBase + offsetof(CoopBattleSeatRx, writeIdx), zeroIdx);
        WriteRam32(seatBase + offsetof(CoopBattleSeatRx, readIdx), zeroIdx);
        WriteRamBytes(seatBase + offsetof(CoopBattleSeatRx, lastSeq), &zeroSeq, 2);
        WriteRamBytes(seatBase + offsetof(CoopBattleSeatRx, expectedSeq), &oneSeq, 2);
    }
    WriteRamBytes(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, battleLockstepActive), &lockOn, 1);

    const uint8_t launchState = 5u;
    WriteRamBytes(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, battleHookState), &launchState, 1);
}

void CoopMemoryBridge::CompleteRemoteBattleFillLocked(CoopRamMailbox& box) {
    const uint32_t setupPtr = box.allocBtlSetupPtr;
    if (!IsValidMainRamPtr(setupPtr)) {
        const uint8_t zero = 0u;
        WriteRamBytes(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, remoteBattleLaunchReq), &zero, 1);
        return;
    }

    const auto& inv = nativeBattleData_.invite;
    const bool isPvp = (inv.mode == 2u);
    const uint16_t emptyItems[4] = {0, 0, 0, 0};

    // Explicitly set trainerData[0]->trId = 0 so OV[167] 0x0219A160 reads 0 safely and resolves
    // local player's REAL Save MyStatus sprite & name (Nate Male on Nate, Rosa Female on Rosa)!
    if (IsValidMainRamPtr(box.allocTrainerPtr[0])) {
        uint16_t selfNameUtf16[16];
        uint8_t myGender = 0;
        std::string myName;
        ReadLocalMyStatusGenderAndNameLocked(myGender, myName);
        AsciiToGen5Utf16(myName, selfNameUtf16);
        WriteTrainerDataToRamLocked(box.allocTrainerPtr[0], 0u, myGender ? 1u : 0u, 0x00u, emptyItems, selfNameUtf16);
    }

    if (isPvp) {
        // 1v1 PvP: Host = Client 0 (party[0]=Host, party[1]=Guest); Guest = Client 1 (party[0]=Guest, party[1]=Host -> OV167 swaps 0<->1!)
        const int mySlot = isHost_ ? 0 : 1;
        const int oppSlot = isHost_ ? 1 : 0;
        const uint8_t myCount = isHost_ ? inv.partyCount[0] : nativeBattleData_.ready.joinerPartyCount;
        const uint8_t oppCount = isHost_ ? nativeBattleData_.ready.joinerPartyCount : inv.partyCount[0];

        const uint32_t p0 = box.allocPartyPtr[0];
        const uint32_t p1 = box.allocPartyPtr[1];
        const uint32_t t1 = box.allocTrainerPtr[1];
        if (IsValidMainRamPtr(p0)) {
            WriteRam32(p0 + 0u, 6u);
            WriteRam32(p0 + 4u, myCount);
            for (uint8_t i = 0; i < myCount; ++i) {
                WriteRamBytes(p0 + 8u + static_cast<uint32_t>(i) * 220u, nativeBattleData_.slotMons[mySlot][i].data(), 220u);
            }
        }
        if (IsValidMainRamPtr(p1)) {
            WriteRam32(p1 + 0u, 6u);
            WriteRam32(p1 + 4u, oppCount);
            for (uint8_t i = 0; i < oppCount; ++i) {
                WriteRamBytes(p1 + 8u + static_cast<uint32_t>(i) * 220u, nativeBattleData_.slotMons[oppSlot][i].data(), 220u);
            }
        }
        if (IsValidMainRamPtr(t1)) {
            uint16_t oppNameUtf16[16];
            const std::string oppName = isHost_
                ? std::string(nativeBattleData_.ready.joinerName, strnlen(nativeBattleData_.ready.joinerName, sizeof(nativeBattleData_.ready.joinerName)))
                : std::string(inv.initiatorName, strnlen(inv.initiatorName, sizeof(inv.initiatorName)));
            AsciiToGen5Utf16(oppName.empty() ? partnerName_ : oppName, oppNameUtf16);
            const uint8_t oppGender = isHost_ ? nativeBattleData_.ready.joinerGender : inv.initiatorGender;
            WriteTrainerDataToRamLocked(t1, 1u, oppGender ? 1u : 0u, 0x07u, emptyItems, oppNameUtf16);
        }

        nativeBattleLocalClientId_ = isHost_ ? 0u : 1u;
        nativeBattlePartnerClientId_ = isHost_ ? 1u : 0u;
        nativeBattleIsPvp_ = true;
    } else {
        // Guest Co-op 2v2 Multi-Battle (myClientId = 2):
        // OV167 swaps party[0] <-> party[2] when myClientId == 2!
        // So party[0] = Guest's OWN 1..3 mons, party[2] = Initiator's 1..3 mons, party[1] = Enemy1, party[3] = Enemy2!
        const uint8_t guestCount = std::min<uint8_t>(nativeBattleData_.ready.joinerPartyCount, RomConstants::kMaxCoopPartyPerPlayer);
        const uint32_t p0 = box.allocPartyPtr[0];
        const uint32_t p1 = box.allocPartyPtr[1];
        const uint32_t p2 = box.allocPartyPtr[2];
        const uint32_t p3 = box.allocPartyPtr[3];
        if (IsValidMainRamPtr(p0)) {
            WriteRam32(p0 + 0u, 6u);
            WriteRam32(p0 + 4u, guestCount);
            for (uint8_t i = 0; i < guestCount; ++i) {
                WriteRamBytes(p0 + 8u + static_cast<uint32_t>(i) * 220u, nativeBattleData_.slotMons[2][i].data(), 220u);
            }
            guestBattlePartyMonCount_ = guestCount;
            hasGuestBattlePartyMirror_ = false;
        }
        if (IsValidMainRamPtr(p2)) {
            WriteRam32(p2 + 0u, 6u);
            WriteRam32(p2 + 4u, inv.partyCount[0]);
            for (uint8_t i = 0; i < inv.partyCount[0]; ++i) {
                WriteRamBytes(p2 + 8u + static_cast<uint32_t>(i) * 220u, nativeBattleData_.slotMons[0][i].data(), 220u);
            }
        }
        if (IsValidMainRamPtr(p1)) {
            WriteRam32(p1 + 0u, 6u);
            WriteRam32(p1 + 4u, inv.partyCount[1]);
            for (uint8_t i = 0; i < inv.partyCount[1]; ++i) {
                WriteRamBytes(p1 + 8u + static_cast<uint32_t>(i) * 220u, nativeBattleData_.slotMons[1][i].data(), 220u);
            }
        }
        if (IsValidMainRamPtr(p3) && inv.partyCount[3] > 0u) {
            WriteRam32(p3 + 0u, 6u);
            WriteRam32(p3 + 4u, inv.partyCount[3]);
            for (uint8_t i = 0; i < inv.partyCount[3]; ++i) {
                WriteRamBytes(p3 + 8u + static_cast<uint32_t>(i) * 220u, nativeBattleData_.slotMons[3][i].data(), 220u);
            }
        }

        // Fill TrainerData[2] (Initiator Ally), TrainerData[1] (Enemy1), TrainerData[3] (Enemy2)
        if (IsValidMainRamPtr(box.allocTrainerPtr[2])) {
            uint16_t initNameUtf16[16];
            const std::string initName(inv.initiatorName, strnlen(inv.initiatorName, sizeof(inv.initiatorName)));
            AsciiToGen5Utf16(initName.empty() ? partnerName_ : initName, initNameUtf16);
            WriteTrainerDataToRamLocked(
                box.allocTrainerPtr[2], 1u, inv.initiatorGender ? 1u : 0u, 0x07u, emptyItems, initNameUtf16
            );
        }
        if (IsValidMainRamPtr(box.allocTrainerPtr[1]) && inv.competitor != 0u) {
            WriteTrainerDataToRamLocked(
                box.allocTrainerPtr[1],
                inv.trainerTrId[1], inv.trainerTrType[1], inv.trainerAiBit[1],
                inv.trainerItems[1], inv.trainerNameUtf16[1]
            );
        }
        if (IsValidMainRamPtr(box.allocTrainerPtr[3]) && inv.partyCount[3] > 0u) {
            WriteTrainerDataToRamLocked(
                box.allocTrainerPtr[3],
                inv.trainerTrId[3], inv.trainerTrType[3], inv.trainerAiBit[3],
                inv.trainerItems[3], inv.trainerNameUtf16[3]
            );
        }

        nativeBattleLocalClientId_ = 2u;
        nativeBattlePartnerClientId_ = 0u;
        nativeBattleIsPvp_ = false;
    }

    nativeBattleActive_ = true;
    inCoopBattle_ = true;
    battleControlMode_ = CoopBattleControlMode::LivePartnerLockstep;
    battleTurnNumber_ = 1;
    lastForwardedTxActionSeq_ = 0;
    remoteLaunchStartFrame_ = 0;
    remoteClientMask_ = static_cast<uint8_t>(1u << (nativeBattlePartnerClientId_ & 3u));
    remoteAiFailoverMask_ = 0u;
    nextRxSeatPushSeq_.fill(1u);
    for (auto& q : rxSeatQueues_) q.clear();

    const uint32_t zeroIdx = 0u;
    const uint16_t zeroSeq = 0u, oneSeq = 1u;
    const uint8_t aiOff = 0u;
    const uint8_t pvpFlag = isPvp ? 1u : 0u;
    WriteRamBytes(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, battleAiFailoverActive), &aiOff, 1);
    WriteRamBytes(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, launchIsPvp), &pvpFlag, 1);
    WriteRamBytes(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, remoteClientMask), &remoteClientMask_, 1);
    WriteRamBytes(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, remoteAiFailoverMask), &remoteAiFailoverMask_, 1);
    WriteRam32(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, txRingWriteIdx), zeroIdx);
    WriteRam32(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, txRingReadIdx), zeroIdx);
    for (uint32_t s = 0; s < 4u; ++s) {
        const uint32_t seatBase = RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, rxSeats) + s * sizeof(CoopBattleSeatRx);
        WriteRam32(seatBase + offsetof(CoopBattleSeatRx, writeIdx), zeroIdx);
        WriteRam32(seatBase + offsetof(CoopBattleSeatRx, readIdx), zeroIdx);
        WriteRamBytes(seatBase + offsetof(CoopBattleSeatRx, lastSeq), &zeroSeq, 2);
        WriteRamBytes(seatBase + offsetof(CoopBattleSeatRx, expectedSeq), &oneSeq, 2);
    }
    WriteRamBytes(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, localBattleClientId), &nativeBattleLocalClientId_, 1);
    WriteRamBytes(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, partnerBattleClientId), &nativeBattlePartnerClientId_, 1);
    WriteRamBytes(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, battlePrngSeed), inv.prngSeed, sizeof(inv.prngSeed));

    const uint8_t startEvent = 3u;
    WriteRamBytes(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, remoteBattleLaunchReq), &startEvent, 1);
}

void CoopMemoryBridge::StartPvpBattleAsHostLocked() {
    if (!connected_ || !isHost_ || !IsValidMainRamPtr(livePokePartyPtr_)) {
        return;
    }
    const uint32_t hostCnt = ReadRam32(livePokePartyPtr_ + 4u);
    if (hostCnt == 0u || hostCnt > 6u) {
        return;
    }

    NativeBattleInvitePayload inv{};
    activeNativeBattleId_ = (static_cast<uint32_t>(NowMs() & 0x7FFFFFFFu) ^ (lastFrameCounter_ << 16)) | 1u;
    inv.battleId = activeNativeBattleId_;
    inv.mode = 2u;       // 1v1 PvP
    inv.battleKind = 4u; // PvP
    inv.competitor = 1u; // Trainer Battle
    inv.rule = 0u;       // Single Battle
    inv.multiMode = 0u;
    uint8_t myGender = 0;
    std::string myName;
    ReadLocalMyStatusGenderAndNameLocked(myGender, myName);
    inv.initiatorGender = myGender;
    inv.mapId = localOverworld_.mapId;
    inv.bgmId = 0x0457u;    // Gen 5 Trainer Battle BGM
    inv.winBgmId = 0x045Bu; // Trainer Victory BGM
    // Standard clean daylight battle arena BtlFieldSituation
    std::memset(inv.fieldSit, 0, sizeof(inv.fieldSit));
    inv.fieldSit[0] = 0u; // Indoor/City arena
    inv.fieldSit[1] = 0u;
    for (int i = 0; i < 6; ++i) {
        inv.prngSeed[i] = static_cast<uint32_t>(StepGen5Lcg(worldLcgSeed_) >> 16);
        if (inv.prngSeed[i] == 0u) inv.prngSeed[i] = 0x2468ACE1u ^ static_cast<uint32_t>(i * 0x10101u);
    }
    inv.partyCount[0] = static_cast<uint8_t>(hostCnt);
    std::strncpy(inv.initiatorName, myName.c_str(), sizeof(inv.initiatorName) - 1);

    nativeBattleData_ = PendingNativeBattleData{};
    nativeBattleData_.invite = inv;
    nativeBattleData_.hasInvite = true;
    nativeBattleIsInitiator_ = true;
    nativeBattleIsPvp_ = true;
    outgoingNativeBattlePending_ = true;
    nativeBattleInviteSentFrame_ = lastFrameCounter_;

    SendReliableLocked(peerEndpoint_, CoopPacketType::NativeBattleInvite, &inv, sizeof(inv));
    for (uint8_t i = 0; i < inv.partyCount[0]; ++i) {
        NativeBattleMonChunkPayload chunk{};
        chunk.battleId = activeNativeBattleId_;
        chunk.partySlot = 0u;
        chunk.monIndex = i;
        chunk.totalInSlot = inv.partyCount[0];
        ReadRamBytes(livePokePartyPtr_ + 8u + static_cast<uint32_t>(i) * 220u, chunk.rawPartyPokemon220, 220u);
        std::memcpy(nativeBattleData_.slotMons[0][i].data(), chunk.rawPartyPokemon220, 220u);
        nativeBattleData_.slotReceivedMask[0] |= static_cast<uint8_t>(1u << i);
        SendReliableLocked(peerEndpoint_, CoopPacketType::NativeBattleMonChunk, &chunk, sizeof(chunk));
    }
}

void CoopMemoryBridge::HandleNativeBattleEndedLocked(CoopRamMailbox& box) {
    lastSeenBattleEndedSeq_ = box.battleEndedSeq;

    if (!nativeBattleIsPvp_) {
        // 1. On Initiator: if original SaveData PokeParty had 4..6 Pokémon (capped to 3 for Co-op),
        // restore slots #4..#6 while keeping slots #1..#3's newly earned HP, PP, EXP, and Levels —
        // AND preserve any newly caught Wild Pokémon that Gen 5 placed into slot #4!
        if (nativeBattleIsInitiator_ && hasOrigLivePartySnapshot_ &&
            origLivePartyCount_ > RomConstants::kMaxCoopPartyPerPlayer &&
            nativeBattleData_.invite.partyCount[0] == RomConstants::kMaxCoopPartyPerPlayer &&
            IsValidMainRamPtr(livePokePartyPtr_)) {
            const uint32_t postBattleCnt = ReadRam32(livePokePartyPtr_ + 4u);
            std::array<uint8_t, 220> caughtMon{};
            const bool caughtOne = (postBattleCnt > RomConstants::kMaxCoopPartyPerPlayer) &&
                                   ReadRamBytes(livePokePartyPtr_ + 8u + RomConstants::kMaxCoopPartyPerPlayer * 220u, caughtMon.data(), 220u);
            uint32_t restoredCnt = origLivePartyCount_;
            for (uint32_t i = RomConstants::kMaxCoopPartyPerPlayer; i < origLivePartyCount_; ++i) {
                WriteRamBytes(livePokePartyPtr_ + 8u + i * 220u, origLivePartyRaw_[i].data(), 220u);
            }
            if (caughtOne && restoredCnt < 6u) {
                WriteRamBytes(livePokePartyPtr_ + 8u + restoredCnt * 220u, caughtMon.data(), 220u);
                ++restoredCnt;
            }
            WriteRam32(livePokePartyPtr_ + 4u, restoredCnt);
        }
        // 2. On Guest Co-op: write back Guest's mirrored battle party slots 0..guestCount-1 so
        // Guest ALSO keeps earned HP, PP, EXP, Levels, AND any Wild Pokemon Guest caught in Co-op!
        // Safety guard: never leave Guest in Overworld with 0 HP across ALL party slots!
        if (!nativeBattleIsInitiator_ && hasGuestBattlePartyMirror_ &&
            IsValidMainRamPtr(livePokePartyPtr_)) {
            uint32_t liveCnt = ReadRam32(livePokePartyPtr_ + 4u);
            const uint32_t copyCnt = std::min<uint32_t>(guestBattlePartyMonCount_, liveCnt);
            bool anyAliveAfterWrite = false;
            for (uint32_t i = 0; i < copyCnt; ++i) {
                DecryptedGen5Mon dec{};
                if (DecryptGen5PartyPokemon(guestBattlePartyMirror_[i].data(), dec) && dec.currentHp > 0u) {
                    anyAliveAfterWrite = true;
                }
            }
            for (uint32_t i = copyCnt; i < liveCnt && !anyAliveAfterWrite; ++i) {
                uint8_t rawBench[220];
                DecryptedGen5Mon dec{};
                if (ReadRamBytes(livePokePartyPtr_ + 8u + i * 220u, rawBench, 220u) &&
                    DecryptGen5PartyPokemon(rawBench, dec) && dec.currentHp > 0u) {
                    anyAliveAfterWrite = true;
                }
            }
            if (anyAliveAfterWrite) {
                for (uint32_t i = 0; i < copyCnt; ++i) {
                    const uint32_t dstSlot = guestBattleSourceSlots_[i];
                    if (dstSlot < liveCnt) {
                        WriteRamBytes(livePokePartyPtr_ + 8u + dstSlot * 220u, guestBattlePartyMirror_[i].data(), 220u);
                    }
                }
            }
            // If Guest caught a Wild Pokemon during Co-op 2v2 and has room in Party, add it + register Pokedex!
            if (hasGuestCaughtMon_ && liveCnt < 6u) {
                DecryptedGen5Mon caughtDec{};
                if (DecryptGen5PartyPokemon(guestCaughtMonRaw_.data(), caughtDec) && caughtDec.species > 0u) {
                    WriteRamBytes(livePokePartyPtr_ + 8u + liveCnt * 220u, guestCaughtMonRaw_.data(), 220u);
                    WriteRam32(livePokePartyPtr_ + 4u, liveCnt + 1u);
                    if (liveZukanPtr_ >= RomConstants::kMainRamBase &&
                        (liveZukanPtr_ - RomConstants::kMainRamBase) + 0x4DCu <= mainRamSize_) {
                        RegisterSpeciesInZukan(
                            mainRam_ + (liveZukanPtr_ - RomConstants::kMainRamBase),
                            0x4DCu,
                            caughtDec.species,
                            caughtDec.gender
                        );
                    }
                }
            }
        }
    }

    ResetNativeBattleStateLocked();
    inCoopBattle_ = false;
    battleControlMode_ = CoopBattleControlMode::None;
    pendingBattleInvite_ = false;
    currentTurnBallOwner_ = 0;
    InstallDynamicBattleHooksLocked();
    RefreshLocalLivePartyLocked();
    SendPartySummaryLocked();
}

void CoopMemoryBridge::ServiceNativeBattleEngineLocked(CoopRamMailbox& box, uint32_t frameCounter) {
    InstallDynamicBattleHooksLocked();

    // Sync autoInviteBattles toggle to ARM9 mailbox (keep = 1 while hookState 1..5 is finishing launch!)
    const bool hookFinishing = (box.battleHookState >= 1u && box.battleHookState <= 5u);
    const uint8_t autoInv = (connected_ && autoInviteBattles_ && !standbyHostInBattle_ && (!nativeBattleActive_ || hookFinishing)) ? 1u : 0u;
    if (box.autoInviteBattles != autoInv) {
        WriteRamBytes(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, autoInviteBattles), &autoInv, 1);
    }

    // 1. Detect clean battle exit signaled by ARM9 coop_event_battle_main_wrap
    if (box.battleEndedSeq != lastSeenBattleEndedSeq_) {
        if (nativeBattleActive_ || inCoopBattle_) {
            HandleNativeBattleEndedLocked(box);
        } else {
            lastSeenBattleEndedSeq_ = box.battleEndedSeq;
        }
    }

    // 2. Initiator Wild / NPC / Gym / Story Battle Intercept State Machine
    if (box.battleHookState == 1u) {
        if (!outgoingNativeBattlePending_) {
            BeginInitiatorCoopInterceptLocked(box, frameCounter);
        } else if (nativeBattleData_.readyReceived && nativeBattleData_.ready.accepted) {
            const uint8_t needCnt = std::min<uint8_t>(nativeBattleData_.ready.joinerPartyCount, RomConstants::kMaxCoopPartyPerPlayer);
            const uint8_t needMask = needCnt > 0u ? static_cast<uint8_t>((1u << needCnt) - 1u) : 0u;
            if (needCnt > 0u && (nativeBattleData_.slotReceivedMask[2] & needMask) == needMask) {
                const uint8_t allocPartner = 2u;
                WriteRamBytes(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, battleHookState), &allocPartner, 1);
            }
        } else if (!connected_ || (frameCounter > nativeBattleInviteSentFrame_ + 1200u)) {
            // Auto-fallback to Solo after 20s timeout or disconnect so player is never stuck!
            const uint8_t solo = 3u;
            WriteRamBytes(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, battleHookState), &solo, 1);
            outgoingNativeBattlePending_ = false;
        }
    } else if (box.battleHookState == 4u) {
        CompleteInitiatorCoopFillLocked(box);
    }

    // 3. Host PvP Ready -> trigger ARM9 remoteBattleLaunchReq = 1 (Client 0)
    if (outgoingNativeBattlePending_ && nativeBattleIsPvp_ && isHost_ &&
        nativeBattleData_.readyReceived && nativeBattleData_.ready.accepted &&
        box.remoteBattleLaunchReq == 0u && !nativeBattleActive_) {
        const uint8_t guestCnt = std::min<uint8_t>(nativeBattleData_.ready.joinerPartyCount, static_cast<uint8_t>(6u));
        const uint8_t needMask = guestCnt > 0u ? static_cast<uint8_t>((1u << guestCnt) - 1u) : 0u;
        if (guestCnt > 0u && (nativeBattleData_.slotReceivedMask[1] & needMask) == needMask) {
            const auto& inv = nativeBattleData_.invite;
            const uint8_t req = 1u;
            const uint8_t comp = 1u, rule = 0u, multi = 0u, myCid = 0u, pmask = 0x03u, tmask = 0x03u, noExp = 1u, isPvp = 1u;
            WriteRamBytes(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, launchCompetitor), &comp, 1);
            WriteRamBytes(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, launchRule), &rule, 1);
            WriteRamBytes(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, launchMultiMode), &multi, 1);
            WriteRamBytes(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, launchMyClientId), &myCid, 1);
            WriteRamBytes(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, launchPartyMask), &pmask, 1);
            WriteRamBytes(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, launchTrainerMask), &tmask, 1);
            WriteRamBytes(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, launchBgmId), &inv.bgmId, 2);
            WriteRamBytes(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, launchWinBgmId), &inv.winBgmId, 2);
            WriteRamBytes(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, launchFieldSit), inv.fieldSit, 16);
            WriteRamBytes(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, launchNoExp), &noExp, 1);
            WriteRamBytes(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, launchIsPvp), &isPvp, 1);
            WriteRamBytes(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, remoteBattleLaunchReq), &req, 1);
            remoteLaunchStartFrame_ = frameCounter;
            outgoingNativeBattlePending_ = false;
        }
    }

    // 4. Guest Co-op / PvP Launch Step 2: ARM9 allocated Heap-4 BtlSetup + Parties -> populate once all mon chunks arrived!
    // Watchdog: if disconnected or timed out (> 15s) before launch, trigger req=4 so ARM9 frees Heap-4 BtlSetup cleanly!
    if ((box.remoteBattleLaunchReq == 1u || box.remoteBattleLaunchReq == 2u) &&
        (!connected_ || (remoteLaunchStartFrame_ > 0u && frameCounter > remoteLaunchStartFrame_ + 900u))) {
        const uint8_t abortFree = (box.remoteBattleLaunchReq == 2u) ? 4u : 0u;
        WriteRamBytes(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, remoteBattleLaunchReq), &abortFree, 1);
        remoteLaunchStartFrame_ = 0u;
    } else if (box.remoteBattleLaunchReq == 2u && nativeBattleData_.hasInvite) {
        const auto& inv = nativeBattleData_.invite;
        auto slotReady = [&](int slot, uint8_t cnt) -> bool {
            if (cnt == 0u) return true;
            const uint8_t mask = static_cast<uint8_t>((1u << cnt) - 1u);
            return (nativeBattleData_.slotReceivedMask[slot] & mask) == mask;
        };
        const bool allReady = (inv.mode == 2u)
            ? (slotReady(0, inv.partyCount[0]) && slotReady(1, nativeBattleData_.ready.joinerPartyCount))
            : (slotReady(0, inv.partyCount[0]) && slotReady(1, inv.partyCount[1]) &&
               slotReady(2, nativeBattleData_.ready.joinerPartyCount) && slotReady(3, inv.partyCount[3]));
        if (allReady) {
            CompleteRemoteBattleFillLocked(box);
        }
    }

    // 5. Active Native OV[167] Battle Action Lockstep Pump (TX -> UDP -> 4-Seat RX Queues -> Mailbox)
    if (nativeBattleActive_) {
        // Mirror Guest's live battle party[0] every 15 frames so EXP/HP/Level AND any caught Wild Pokemon persist!
        if (!nativeBattleIsPvp_ && !nativeBattleIsInitiator_ && (frameCounter % 15u == 0u) &&
            IsValidMainRamPtr(box.allocPartyPtr[0]) && guestBattlePartyMonCount_ >= 1u && guestBattlePartyMonCount_ <= 3u) {
            const uint32_t liveBattleCnt = ReadRam32(box.allocPartyPtr[0] + 4u);
            for (uint32_t i = 0; i < guestBattlePartyMonCount_; ++i) {
                ReadRamBytes(box.allocPartyPtr[0] + 8u + i * 220u, guestBattlePartyMirror_[i].data(), 220u);
            }
            hasGuestBattlePartyMirror_ = true;
            if (liveBattleCnt > guestBattlePartyMonCount_ && liveBattleCnt <= 6u) {
                if (ReadRamBytes(box.allocPartyPtr[0] + 8u + guestBattlePartyMonCount_ * 220u, guestCaughtMonRaw_.data(), 220u)) {
                    hasGuestCaughtMon_ = true;
                }
            }
        }

        // TX: Drain ALL queued local player decisions from lossless 8-slot txRing -> UDP!
        uint32_t txR = box.txRingReadIdx;
        const uint32_t txW = box.txRingWriteIdx;
        while (txR != txW) {
            const auto& slot = box.txRing[txR & 7u];
            NativeBattleActionPayload act{};
            act.battleId = activeNativeBattleId_;
            act.actionSeq = slot.seq;
            act.cmd = slot.cmd;
            act.size = std::min<uint16_t>(slot.size, static_cast<uint16_t>(32u));
            act.senderClientId = nativeBattleLocalClientId_;
            std::memcpy(act.rawBytes, slot.data, act.size);
            lastForwardedTxActionSeq_ = slot.seq;
            ++battleTurnNumber_;
            if (connected_) {
                SendReliableLocked(peerEndpoint_, CoopPacketType::NativeBattleAction, &act, sizeof(act));
            }
            ++txR;
        }
        if (txR != box.txRingReadIdx) {
            WriteRam32(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, txRingReadIdx), txR);
        }

        // RX: Push ALL ready ordered remote actions into per-seat 4-slot rxSeats[cid] (scales cleanly 2P -> 3P/4P!)
        for (uint32_t cid = 0; cid < 4u; ++cid) {
            auto& q = rxSeatQueues_[cid];
            while (!q.empty() && q.front().actionSeq < nextRxSeatPushSeq_[cid]) {
                q.pop_front();
            }
            if (q.empty()) continue;
            uint32_t rxW = box.rxSeats[cid].writeIdx;
            const uint32_t rxR = box.rxSeats[cid].readIdx;
            const uint32_t seatBase = RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, rxSeats) + cid * sizeof(CoopBattleSeatRx);
            while (!q.empty() &&
                   (rxW - rxR) < 4u &&
                   q.front().actionSeq == nextRxSeatPushSeq_[cid]) {
                const auto act = q.front();
                q.pop_front();
                CoopBattleActionSlot slot{};
                slot.seq = act.actionSeq;
                slot.cmd = act.cmd;
                slot.size = std::min<uint16_t>(act.size, static_cast<uint16_t>(32u));
                slot.pad = static_cast<uint16_t>(cid);
                std::memcpy(slot.data, act.rawBytes, slot.size);
                WriteRamBytes(
                    seatBase + offsetof(CoopBattleSeatRx, slots) + (rxW & 3u) * sizeof(CoopBattleActionSlot),
                    &slot,
                    sizeof(slot)
                );
                ++rxW;
                ++nextRxSeatPushSeq_[cid];
            }
            if (rxW != box.rxSeats[cid].writeIdx) {
                WriteRam32(seatBase + offsetof(CoopBattleSeatRx, writeIdx), rxW);
            }
        }
    }
}

void CoopMemoryBridge::RefreshLocalLivePartyLocked() {
    if (!mainRam_ || livePokePartyPtr_ < RomConstants::kMainRamBase) {
        return;
    }
    const uint32_t count = ReadRam32(livePokePartyPtr_ + 4u);
    if (count > 6u) {
        return;
    }

    std::vector<CoopPartyMonSummary> parsed;
    parsed.reserve(count);
    for (uint32_t i = 0; i < count; ++i) {
        uint8_t raw220[220];
        if (!ReadRamBytes(livePokePartyPtr_ + 8u + i * 220u, raw220, sizeof(raw220))) {
            break;
        }
        DecryptedGen5Mon dec{};
        if (!DecryptGen5PartyPokemon(raw220, dec)) {
            continue;
        }
        CoopPartyMonSummary s{};
        s.species = dec.species;
        s.level = dec.level;
        s.gender = dec.gender;
        s.heldItem = dec.heldItem;
        s.ability = dec.ability;
        s.nature = dec.nature;
        for (int m = 0; m < 4; ++m) s.moves[m] = dec.moves[m];
        s.currentHp = dec.currentHp;
        s.maxHp = dec.maxHp;
        s.atk = dec.atk;
        s.def = dec.def;
        s.spe = dec.spe;
        s.spa = dec.spa;
        s.spd = dec.spd;
        std::memcpy(s.nickname, dec.nickname, sizeof(s.nickname));
        std::memcpy(s.otName, dec.otName, sizeof(s.otName));
        parsed.push_back(s);
    }

    localLiveParty_ = std::move(parsed);
    if (!localLiveParty_.empty()) {
        localOverworld_.leadSpecies = localLiveParty_[0].species;
        // Auto-populate 3-mon Co-op Battle Roster directly from live DS Party!
        localBattleRosterCount_ = static_cast<uint8_t>(
            std::min<size_t>(localLiveParty_.size(), RomConstants::kMaxCoopPartyPerPlayer)
        );
        for (uint8_t i = 0; i < localBattleRosterCount_; ++i) {
            const auto& m = localLiveParty_[i];
            CoopBattleMonSlot slot{};
            slot.species = m.species;
            slot.level = m.level;
            slot.genderAndForm = m.gender & 1u;
            slot.heldItem = m.heldItem;
            slot.ability = m.ability;
            for (int k = 0; k < 4; ++k) slot.moves[k] = m.moves[k];
            slot.currentHp = m.currentHp;
            slot.maxHp = m.maxHp;
            slot.atk = m.atk;
            slot.def = m.def;
            slot.spe = m.spe;
            slot.spa = m.spa;
            slot.spd = m.spd;
            localBattleRoster_[i] = slot;
        }
    }
}

void CoopMemoryBridge::SendPartySummaryLocked() {
    if (!connected_) return;
    PartySummarySyncPayload p{};
    p.count = static_cast<uint8_t>(std::min<size_t>(localLiveParty_.size(), 6u));
    for (uint8_t i = 0; i < p.count; ++i) {
        p.mons[i] = localLiveParty_[i];
    }
    SendReliableLocked(peerEndpoint_, CoopPacketType::PartySummarySync, &p, sizeof(p));
}

void CoopMemoryBridge::ScanAndBroadcastEventDeltasLocked() {
    std::array<uint8_t, RomConstants::kEventWorkSize> cur{};
    if (!ReadRamBytes(liveEventWorkPtr_, cur.data(), cur.size())) {
        return;
    }
    if (!hasPrevLiveEventWork_) {
        prevLiveEventWork_ = cur;
        hasPrevLiveEventWork_ = true;
        return;
    }
    // Check newly set EventFlags (0..3071) and sync up to 8 deltas per tick
    int sent = 0;
    for (uint16_t fid = 0; fid < RomConstants::kEventFlagsMaxCount && sent < 8; ++fid) {
        const bool was = ShadowWorldManager::GetEventFlag(prevLiveEventWork_.data(), fid);
        const bool now = ShadowWorldManager::GetEventFlag(cur.data(), fid);
        if (!was && now) {
            EventDeltaPayload dp{};
            dp.kind = static_cast<uint8_t>(EventDeltaKind::FlagSet);
            dp.id = fid;
            dp.value = 1;
            SendReliableLocked(peerEndpoint_, CoopPacketType::EventWorkDelta, &dp, sizeof(dp));
            ++sent;
        }
    }
    prevLiveEventWork_ = cur;
}

void CoopMemoryBridge::ServiceDsr1LegacyMailbox(uint32_t frameCounter) {
    if (!mainRam_ || frameCounter < RomConstants::kCoopBootRamGuardFrames || (frameCounter % 2 != 0)) {
        return;
    }
    bool foundActive = false;
    for (uint32_t magicAddr : RomConstants::kDsr1KnownMagicAddrs) {
        if (ReadRam32(magicAddr) == RomConstants::kDsr1Magic) {
            foundActive = true;
            WriteRam32(magicAddr + 4, frameCounter);
            break;
        }
    }
    dsr1OnlineActive_ = foundActive;
}

bool CoopMemoryBridge::ConsumeInGamePartnerInteractTrigger() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!inGameInteractPending_) {
        return false;
    }
    inGameInteractPending_ = false;
    return true;
}

void CoopMemoryBridge::NotifyLocalButtonRisingEdge(uint32_t newlyPressedMask) {
    if ((newlyPressedMask & 1u) == 0) {
        return; // Bit 0 = DS A button
    }
    std::lock_guard<std::mutex> lock(mutex_);
    const bool sameZone = (localOverworld_.mapId != 0) && (localOverworld_.mapId == partnerOverworld_.mapId);
    const bool isSeamlessOverworldMat = (localOverworld_.matrixId == 0u || (localOverworld_.matrixId >= 210u && localOverworld_.matrixId <= 219u));
    const bool sameSeamless = isSeamlessOverworldMat && (partnerOverworld_.matrixId == localOverworld_.matrixId);
    if (!connected_ || !localInOverworld_ || (!sameZone && !sameSeamless) ||
        tradeSessionActive_ || inCoopBattle_) {
        return;
    }
    int16_t tx = localOverworld_.x;
    int16_t ty = localOverworld_.y;
    const uint8_t d = localOverworld_.dir & 3u;
    if (d == 0) ty -= 1;      // Up
    else if (d == 1) ty += 1; // Down
    else if (d == 2) tx -= 1; // Left
    else tx += 1;             // Right

    // Trigger if facing directly at Partner's tile (or adjacent within 1 tile in facing direction)
    if (tx == partnerOverworld_.x && ty == partnerOverworld_.y) {
        inGameInteractPending_ = true;
        partnerOverworld_.dir = static_cast<uint8_t>(d ^ 1u); // Turn partner MMdl to face local player!
    }
}

std::vector<CoopPartyMonSummary> CoopMemoryBridge::GetLocalLiveParty() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return localLiveParty_;
}

std::vector<CoopPartyMonSummary> CoopMemoryBridge::GetPartnerLiveParty() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return partnerLiveParty_;
}

void CoopMemoryBridge::SendInteractRequest(CoopInteractKind kind) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!connected_ || kind == CoopInteractKind::None) return;
    RefreshLocalLivePartyLocked();
    SendPartySummaryLocked();

    outgoingInteractKind_ = kind;
    InteractRequestPayload req{};
    req.kind = static_cast<uint8_t>(kind);
    req.senderGender = localOverworld_.trainerGender;
    req.mapId = localOverworld_.mapId;
    std::strncpy(req.senderName, localTrainerName_.c_str(), sizeof(req.senderName) - 1);
    SendReliableLocked(peerEndpoint_, CoopPacketType::InteractRequest, &req, sizeof(req));
}

void CoopMemoryBridge::RespondToPendingInteract(bool accept) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!connected_ || pendingInteractKind_ == CoopInteractKind::None) return;

    const CoopInteractKind kind = pendingInteractKind_;
    pendingInteractKind_ = CoopInteractKind::None;

    InteractReplyPayload rep{};
    rep.kind = static_cast<uint8_t>(kind);
    rep.accepted = accept ? 1 : 0;
    SendReliableLocked(peerEndpoint_, CoopPacketType::InteractReply, &rep, sizeof(rep));

    if (accept) {
        RefreshLocalLivePartyLocked();
        SendPartySummaryLocked();
        if (kind == CoopInteractKind::Trade) {
            ResetTradeStateLocked();
            tradeSessionActive_ = true;
            tradeCompletedNotice_.clear();
        } else if (kind == CoopInteractKind::PvpBattle) {
            // Host immediately constructs & broadcasts Native 1v1 PvP Invite; Guest auto-launches on receipt!
            if (isHost_) {
                StartPvpBattleAsHostLocked();
            }
        } else if (kind == CoopInteractKind::CoopMultiBattle) {
            inCoopBattle_ = true;
            battleControlMode_ = CoopBattleControlMode::LivePartnerLockstep;
            battleTurnNumber_ = 1;
            currentTurnBallOwner_ = 0;
        }
    }
}

void CoopMemoryBridge::SelectTradeSlot(int32_t slotIndex, bool confirmed) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!connected_ || !tradeSessionActive_) return;

    RefreshLocalLivePartyLocked();
    if (slotIndex < 0 || static_cast<size_t>(slotIndex) >= localLiveParty_.size()) {
        localTradeSlot_ = -1;
        localTradeConfirmed_ = false;
    } else {
        localTradeSlot_ = slotIndex;
        localTradeConfirmed_ = confirmed;
    }

    TradeOfferPayload offer{};
    offer.selectedSlot = (localTradeSlot_ >= 0) ? static_cast<uint8_t>(localTradeSlot_) : 0xFFu;
    offer.confirmed = localTradeConfirmed_ ? 1 : 0;
    offer.cancelled = 0;
    if (localTradeSlot_ >= 0 && static_cast<size_t>(localTradeSlot_) < localLiveParty_.size()) {
        offer.summary = localLiveParty_[static_cast<size_t>(localTradeSlot_)];
    }
    SendReliableLocked(peerEndpoint_, CoopPacketType::TradeOffer, &offer, sizeof(offer));

    TryCommitTradeLocked();
}

void CoopMemoryBridge::CancelActiveTrade() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (connected_ && tradeSessionActive_) {
        TradeOfferPayload offer{};
        offer.selectedSlot = 0xFFu;
        offer.confirmed = 0;
        offer.cancelled = 1;
        SendReliableLocked(peerEndpoint_, CoopPacketType::TradeOffer, &offer, sizeof(offer));
    }
    ResetTradeStateLocked();
    outgoingInteractKind_ = CoopInteractKind::None;
}

void CoopMemoryBridge::ClearTradeCompletedNotice() {
    std::lock_guard<std::mutex> lock(mutex_);
    tradeCompletedNotice_.clear();
}

void CoopMemoryBridge::TryCommitTradeLocked() {
    if (!tradeSessionActive_ || !localTradeConfirmed_ || !partnerTradeConfirmed_) {
        return;
    }
    if (localTradeSlot_ < 0 || partnerTradeSlot_ < 0) {
        return;
    }
    if (localTradeCommitSent_) {
        return;
    }
    if (!mainRam_ || livePokePartyPtr_ < RomConstants::kMainRamBase) {
        return;
    }

    TradeCommitPayload commit{};
    activeTradeId_ = (activeTradeId_ != 0) ? activeTradeId_ : static_cast<uint32_t>(NowMs() & 0x7FFFFFFFu) | 1u;
    commit.tradeId = activeTradeId_;
    commit.slotIndex = static_cast<uint8_t>(localTradeSlot_);
    if (!ReadRamBytes(livePokePartyPtr_ + 8u + static_cast<uint32_t>(localTradeSlot_) * 220u, commit.rawPartyPokemon220, 220u)) {
        return;
    }

    localTradeCommitSent_ = true;
    SendReliableLocked(peerEndpoint_, CoopPacketType::TradeCommit, &commit, sizeof(commit));

    if (partnerTradeCommitReceived_) {
        ApplyIncomingTradePokemonLocked(static_cast<uint8_t>(localTradeSlot_), pendingIncomingTradeMon_.data());
    }
}

void CoopMemoryBridge::ApplyIncomingTradePokemonLocked(uint8_t localSlot, const uint8_t raw220[220]) {
    if (!mainRam_ || livePokePartyPtr_ < RomConstants::kMainRamBase || localSlot >= 6u) {
        return;
    }

    DecryptedGen5Mon incoming{};
    if (!DecryptGen5PartyPokemon(raw220, incoming)) {
        lastErrorMessage_ = "Dữ liệu Pokémon giao dịch không hợp lệ (checksum mismatch).";
        ResetTradeStateLocked();
        return;
    }

    // 1. Atomic 220-byte Gen 5 PartyPokemon write directly into live DS MainRAM PokeParty!
    WriteRamBytes(livePokePartyPtr_ + 8u + static_cast<uint32_t>(localSlot) * 220u, raw220, 220u);

    // 2. Register received species in live Zukan (Pokedex Block 54) Owned/Seen bitfields!
    if (liveZukanPtr_ >= RomConstants::kMainRamBase &&
        (liveZukanPtr_ - RomConstants::kMainRamBase) + 0x4DCu <= mainRamSize_) {
        RegisterSpeciesInZukan(
            mainRam_ + (liveZukanPtr_ - RomConstants::kMainRamBase),
            0x4DCu,
            incoming.species,
            incoming.gender
        );
    }

    const std::string monLabel = (incoming.nickname[0] != '\0')
        ? std::string(incoming.nickname)
        : ("Pokémon #" + std::to_string(incoming.species));
    tradeCompletedNotice_ = "Đã nhận " + monLabel + " Lv." + std::to_string(incoming.level) +
                            " từ " + partnerName_ + " trực tiếp vào đội hình!";

    TradeCompleteAckPayload ack{};
    ack.tradeId = activeTradeId_;
    SendReliableLocked(peerEndpoint_, CoopPacketType::TradeCompleteAck, &ack, sizeof(ack));

    ResetTradeStateLocked();
    outgoingInteractKind_ = CoopInteractKind::None;
    RefreshLocalLivePartyLocked();
    SendPartySummaryLocked();
}

void CoopMemoryBridge::PumpNetworkReceive(uint32_t frameCounter) {
    if (!socket_.IsOpen()) {
        return;
    }
    uint8_t raw[2048];
    for (int i = 0; i < 48; ++i) {
        PeerEndpoint sender{};
        int n = socket_.RecvFrom(raw, sizeof(raw), sender);
        if (n <= 0) {
            break;
        }
        PacketHeader hdr{};
        std::vector<uint8_t> payload;
        if (DecodePacket(raw, static_cast<size_t>(n), hdr, payload)) {
            HandlePacket(sender, hdr, payload, frameCounter);
        }
    }
}

void CoopMemoryBridge::HandlePacket(
    const PeerEndpoint& sender,
    const PacketHeader& hdr,
    const std::vector<uint8_t>& payload,
    uint32_t frameCounter
) {
    const auto type = static_cast<CoopPacketType>(hdr.type);

    // Clear acknowledged reliable packets from outbox
    if (hdr.ack > 0 && !reliableOutbox_.empty()) {
        reliableOutbox_.erase(
            std::remove_if(reliableOutbox_.begin(), reliableOutbox_.end(), [&](const PendingReliablePacket& p) {
                if ((hdr.flags & kFlagAckOnly) != 0) {
                    return p.seq == hdr.ack;
                }
                return p.seq <= hdr.ack;
            }),
            reliableOutbox_.end()
        );
    }

    if (type == CoopPacketType::Ack || (hdr.flags & kFlagAckOnly) != 0) {
        lastPeerRxFrame_ = frameCounter;
        return;
    }

    if (hdr.seq > lastAckedSeq_) {
        lastAckedSeq_ = hdr.seq;
    }
    if (type != CoopPacketType::Discover && type != CoopPacketType::DiscoverReply) {
        lastPeerRxFrame_ = frameCounter;
        // Track NAT/ephemeral UDP port updates cleanly on iOS Hotspot / Wi-Fi roaming
        if (connected_ && hdr.sessionId == sessionId_ && !sender.ip.empty() && sender.port != 0) {
            peerEndpoint_ = sender;
        }
    }

    // Immediate reliable ACK + duplicate filter (except Hello/Welcome which handle re-join idempotently)
    if ((hdr.flags & kFlagReliable) != 0) {
        const auto ackPkt = EncodePacket(
            CoopPacketType::Ack,
            sessionId_,
            nextSeq_,
            hdr.seq,
            kFlagAckOnly,
            nullptr,
            0
        );
        socket_.SendTo(sender, ackPkt.data(), ackPkt.size());

        if (type != CoopPacketType::Hello && type != CoopPacketType::Welcome) {
            if (IsDuplicateReliableSeqLocked(hdr.seq)) {
                return;
            }
        }
    }

    switch (type) {
        case CoopPacketType::Discover: {
            if (!isHost_) return;
            const auto hostCap = ShadowWorldManager::EvaluateLevelCap(localConfig0_, localBadgeMask_, hostEventWorkCache_.data());
            DiscoverReplyPayload rep{};
            rep.platform = static_cast<uint8_t>(localPlatform_);
            rep.badgeCount = hostCap.badgeCount;
            rep.hostLevelCap = hostCap.levelCap;
            rep.levelSyncEnabled = levelSyncEnabled_ ? 1 : 0;
            rep.playerCount = connected_ ? 2 : 1;
            rep.maxPlayers = 2;
            rep.hostUdpPort = socket_.BoundPort();
            rep.difficultyTier = static_cast<uint8_t>(difficultyTier_);
            rep.hostInBattle = (localInSoloBattle_ || inCoopBattle_) ? 1 : 0;
            rep.hostTrainerGender = localOverworld_.trainerGender;
            rep.hostAvatarClass = localOverworld_.trainerAvatarClass;
            rep.hostAvatarGraphicId = localOverworld_.avatarGraphicId;
            std::strncpy(rep.roomCode, roomCode_.c_str(), sizeof(rep.roomCode) - 1);
            std::strncpy(rep.hostTrainerName, localTrainerName_.c_str(), sizeof(rep.hostTrainerName) - 1);
            const std::string code = romGameCode_.empty() ? "IREO" : romGameCode_;
            std::memcpy(rep.romGameCode, code.data(), std::min<size_t>(4, code.size()));

            const auto pkt = EncodePacket(CoopPacketType::DiscoverReply, sessionId_, nextSeq_++, hdr.seq, kFlagNone, &rep, sizeof(rep));
            socket_.SendTo(sender, pkt.data(), pkt.size());
            break;
        }

        case CoopPacketType::Hello: {
            if (!isHost_ || payload.size() != sizeof(HelloPayload)) return;
            HelloPayload hello{};
            std::memcpy(&hello, payload.data(), sizeof(hello));

            const std::string joinerName(hello.trainerName, strnlen(hello.trainerName, sizeof(hello.trainerName)));
            const std::string helloCode(hello.romGameCode, strnlen(hello.romGameCode, 4));
            const std::string hostCode = romGameCode_.empty() ? "IREO" : romGameCode_;
            const bool romMatches = helloCode.empty() || helloCode == "IREO" || helloCode == hostCode;

            const bool samePeerRejoin = connected_ && (sender.ip == peerEndpoint_.ip);
            const bool validReconnect =
                !connected_ &&
                reconnectWindowUntilFrame_ >= frameCounter &&
                !droppedPartnerName_.empty() &&
                (droppedPartnerName_ == joinerName);
            const bool canAccept = romMatches && (!connected_ || samePeerRejoin || validReconnect);
            const auto hostCap = ShadowWorldManager::EvaluateLevelCap(localConfig0_, localBadgeMask_, hostEventWorkCache_.data());
            const bool hostBusyInBattle = localInSoloBattle_ || inCoopBattle_;

            WelcomePayload welcome{};
            welcome.accepted = canAccept ? 1 : 0;
            welcome.rejectReason = !romMatches ? 1 : (!canAccept ? 2 : 0);
            welcome.hostBadgeMask = localBadgeMask_;
            welcome.hostLevelCap = hostCap.levelCap;
            welcome.hostConfig0 = localConfig0_;
            welcome.levelSyncEnabled = levelSyncEnabled_ ? 1 : 0;
            welcome.wildSyncEnabled = wildSyncEnabled_ ? 1 : 0;
            welcome.difficultyTier = static_cast<uint8_t>(difficultyTier_);
            welcome.hostInBattle = hostBusyInBattle ? 1 : 0;
            welcome.hostTrainerGender = localOverworld_.trainerGender;
            welcome.hostAvatarClass = localOverworld_.trainerAvatarClass;
            welcome.hostAvatarGraphicId = localOverworld_.avatarGraphicId;
            welcome.initialWorldLcgSeed = worldLcgSeed_;
            std::strncpy(welcome.hostTrainerName, localTrainerName_.c_str(), sizeof(welcome.hostTrainerName) - 1);

            SendReliableLocked(sender, CoopPacketType::Welcome, &welcome, sizeof(welcome));

            if (welcome.accepted) {
                connected_ = true;
                peerEndpoint_ = sender;
                lastPeerRxFrame_ = frameCounter;
                partnerPlatform_ = static_cast<PlatformKind>(hello.platform);
                partnerName_ = joinerName.empty() ? "Guest" : joinerName;
                partnerOverworld_.badgeCount = ShadowWorldManager::CountBadges(hello.badgeMask);
                partnerOverworld_.personalLevelCap = hello.personalLevelCap;
                partnerOverworld_.trainerGender = hello.trainerGender;
                partnerOverworld_.trainerAvatarClass = hello.trainerAvatarClass;
                partnerOverworld_.avatarGraphicId = hello.avatarGraphicId;
                lastErrorMessage_.clear();

                if (validReconnect) {
                    reconnectWindowUntilFrame_ = 0;
                    droppedPartnerName_.clear();
                    if (inCoopBattle_ && battleControlMode_ == CoopBattleControlMode::AiPartnerFailover) {
                        battleControlMode_ = CoopBattleControlMode::LivePartnerLockstep;
                    }
                }
                SendWorldSnapshotToPeer(sender);
                RefreshLocalLivePartyLocked();
                SendPartySummaryLocked();
            }
            break;
        }

        case CoopPacketType::Welcome: {
            if (isHost_ || payload.size() != sizeof(WelcomePayload)) return;
            WelcomePayload w{};
            std::memcpy(&w, payload.data(), sizeof(w));
            if (!w.accepted) {
                lastErrorMessage_ = (w.rejectReason == 1)
                    ? "Khác phiên bản ROM Legend Black 2."
                    : "Phòng đã đủ 2 người chơi.";
                return;
            }

            connected_ = true;
            sessionId_ = hdr.sessionId;
            lastPeerRxFrame_ = frameCounter;
            levelSyncEnabled_ = w.levelSyncEnabled != 0;
            wildSyncEnabled_ = w.wildSyncEnabled != 0;
            difficultyTier_ = static_cast<CoopDifficultyTier>(w.difficultyTier);
            standbyHostInBattle_ = (w.hostInBattle != 0);
            worldLcgSeed_ = w.initialWorldLcgSeed;
            partnerName_ = std::string(w.hostTrainerName, strnlen(w.hostTrainerName, sizeof(w.hostTrainerName)));
            partnerOverworld_.trainerGender = w.hostTrainerGender;
            partnerOverworld_.trainerAvatarClass = w.hostAvatarClass;
            partnerOverworld_.avatarGraphicId = w.hostAvatarGraphicId;
            lastErrorMessage_.clear();

            shadowWorld_.BeginGuestSession(
                hostEventWorkCache_.data(),
                localBadgeMask_,
                localConfig0_,
                hostEventWorkCache_.data(),
                w.hostBadgeMask,
                w.hostConfig0,
                levelSyncEnabled_
            );
            RefreshLocalLivePartyLocked();
            SendPartySummaryLocked();
            break;
        }

        case CoopPacketType::WorldSnapshotChunk: {
            if (isHost_ || payload.size() != sizeof(WorldSnapshotChunkPayload)) return;
            WorldSnapshotChunkPayload chunk{};
            std::memcpy(&chunk, payload.data(), sizeof(chunk));
            if (chunk.offset + chunk.length <= RomConstants::kEventWorkSize) {
                std::memcpy(incomingWorldSnapshot_.data() + chunk.offset, chunk.data, chunk.length);
                receivedSnapshotBytes_ += chunk.length;
                if (receivedSnapshotBytes_ >= RomConstants::kEventWorkSize) {
                    shadowWorld_.BeginGuestSession(
                        shadowWorld_.PersonalBaselineEventWork().data(),
                        localBadgeMask_,
                        localConfig0_,
                        incomingWorldSnapshot_.data(),
                        shadowWorld_.HostCap().badgeCount ? static_cast<uint8_t>((1u << shadowWorld_.HostCap().badgeCount) - 1u) : 0,
                        0,
                        levelSyncEnabled_
                    );
                }
            }
            break;
        }

        case CoopPacketType::Ping: {
            const auto pong = EncodePacket(CoopPacketType::Pong, sessionId_, nextSeq_++, hdr.seq, kFlagNone, payload.data(), payload.size());
            socket_.SendTo(sender, pong.data(), pong.size());
            break;
        }

        case CoopPacketType::Pong: {
            if (payload.size() == sizeof(uint32_t)) {
                uint32_t echoedMs = 0;
                std::memcpy(&echoedMs, payload.data(), sizeof(uint32_t));
                const uint32_t nowLow = static_cast<uint32_t>(NowMs() & 0xFFFFFFFFu);
                const uint32_t diff = nowLow - echoedMs;
                rttMs_ = (diff < 2000u) ? std::max<uint32_t>(1u, diff) : 12u;
            }
            break;
        }

        case CoopPacketType::OverworldState: {
            // Backwards-compatible with 20B (Android legacy), 32B (fx32 v3), 34B (v4), and 54B (Follower v5)!
            OverworldStatePayload parsed{};
            if (payload.size() == sizeof(OverworldStatePayload)) {
                std::memcpy(&parsed, payload.data(), sizeof(parsed));
            } else if (payload.size() == 34u) {
                std::memcpy(&parsed, payload.data(), 34u);
            } else if (payload.size() == 32u) {
                std::memcpy(&parsed, payload.data(), 32u);
                parsed.matrixId = 0xFFFFu;
            } else if (payload.size() == 20u) {
                std::memcpy(&parsed, payload.data(), 20u);
                parsed.fxX = (static_cast<int32_t>(parsed.x) << 16) | 0x8000;
                parsed.fxY = (static_cast<int32_t>(parsed.y) << 16) | 0x8000;
                parsed.fxZ = 0;
                parsed.matrixId = 0xFFFFu;
            } else {
                return;
            }
            partnerOverworld_ = parsed;
            if (!isHost_ && standbyHostInBattle_ && partnerOverworld_.inBattle == 0) {
                standbyHostInBattle_ = false;
            }
            break;
        }

        case CoopPacketType::EventWorkDelta: {
            if (payload.size() == sizeof(EventDeltaPayload)) {
                EventDeltaPayload p{};
                std::memcpy(&p, payload.data(), sizeof(p));
                EventDelta delta{static_cast<EventDeltaKind>(p.kind), p.id, p.value};
                if (!isHost_) {
                    shadowWorld_.ApplySessionDelta(delta);
                } else {
                    if (delta.kind == EventDeltaKind::FlagSet || delta.kind == EventDeltaKind::TrainerDefeat) {
                        ShadowWorldManager::SetEventFlag(hostEventWorkCache_.data(), delta.id, true);
                        if (liveEventWorkPtr_ >= RomConstants::kMainRamBase) {
                            WriteRamBytes(liveEventWorkPtr_, hostEventWorkCache_.data(), RomConstants::kEventWorkSize);
                        }
                    } else if (delta.kind == EventDeltaKind::WorkVarSet) {
                        ShadowWorldManager::SetWorkVar(hostEventWorkCache_.data(), delta.id, delta.value);
                    }
                }
            }
            break;
        }

        case CoopPacketType::WildSpawnSync: {
            if (payload.size() == sizeof(WildSpawnSyncPayload)) {
                std::memcpy(&activeWildSync_, payload.data(), sizeof(activeWildSync_));
            }
            break;
        }

        case CoopPacketType::InteractRequest: {
            if (payload.size() == sizeof(InteractRequestPayload)) {
                InteractRequestPayload req{};
                std::memcpy(&req, payload.data(), sizeof(req));
                pendingInteractKind_ = static_cast<CoopInteractKind>(req.kind);
                if (req.senderName[0] != '\0') {
                    partnerName_ = std::string(req.senderName, strnlen(req.senderName, sizeof(req.senderName)));
                }
                partnerOverworld_.trainerGender = req.senderGender;
            }
            break;
        }

        case CoopPacketType::InteractReply: {
            if (payload.size() == sizeof(InteractReplyPayload)) {
                InteractReplyPayload rep{};
                std::memcpy(&rep, payload.data(), sizeof(rep));
                const auto kind = static_cast<CoopInteractKind>(rep.kind);
                outgoingInteractKind_ = CoopInteractKind::None;
                if (rep.accepted) {
                    RefreshLocalLivePartyLocked();
                    SendPartySummaryLocked();
                    if (kind == CoopInteractKind::Trade) {
                        ResetTradeStateLocked();
                        tradeSessionActive_ = true;
                        tradeCompletedNotice_.clear();
                    } else if (kind == CoopInteractKind::PvpBattle) {
                        if (isHost_) {
                            StartPvpBattleAsHostLocked();
                        }
                    } else if (kind == CoopInteractKind::CoopMultiBattle) {
                        inCoopBattle_ = true;
                        battleControlMode_ = CoopBattleControlMode::LivePartnerLockstep;
                        battleTurnNumber_ = 1;
                        currentTurnBallOwner_ = 0;
                    }
                } else {
                    lastErrorMessage_ = partnerName_ + " đã từ chối yêu cầu.";
                }
            }
            break;
        }

        case CoopPacketType::PartySummarySync: {
            if (payload.size() == sizeof(PartySummarySyncPayload)) {
                PartySummarySyncPayload p{};
                std::memcpy(&p, payload.data(), sizeof(p));
                const uint8_t cnt = std::min<uint8_t>(p.count, 6u);
                partnerLiveParty_.assign(p.mons, p.mons + cnt);
                // Also mirror up to 3 partner mons into partnerBattleRoster_ if battle roster is empty
                if (partnerBattleRosterCount_ == 0 && cnt > 0) {
                    partnerBattleRosterCount_ = std::min<uint8_t>(cnt, RomConstants::kMaxCoopPartyPerPlayer);
                    for (uint8_t i = 0; i < partnerBattleRosterCount_; ++i) {
                        const auto& m = p.mons[i];
                        CoopBattleMonSlot s{};
                        s.species = m.species;
                        s.level = m.level;
                        s.genderAndForm = m.gender & 1u;
                        s.heldItem = m.heldItem;
                        s.ability = m.ability;
                        for (int k = 0; k < 4; ++k) s.moves[k] = m.moves[k];
                        s.currentHp = m.currentHp;
                        s.maxHp = m.maxHp;
                        s.atk = m.atk;
                        s.def = m.def;
                        s.spe = m.spe;
                        s.spa = m.spa;
                        s.spd = m.spd;
                        partnerBattleRoster_[i] = s;
                    }
                }
            }
            break;
        }

        case CoopPacketType::TradeOffer: {
            if (payload.size() == sizeof(TradeOfferPayload)) {
                TradeOfferPayload offer{};
                std::memcpy(&offer, payload.data(), sizeof(offer));
                if (offer.cancelled) {
                    ResetTradeStateLocked();
                    lastErrorMessage_ = partnerName_ + " đã hủy phiên giao dịch.";
                } else {
                    tradeSessionActive_ = true;
                    partnerTradeSlot_ = (offer.selectedSlot < 6u) ? static_cast<int32_t>(offer.selectedSlot) : -1;
                    partnerTradeConfirmed_ = (offer.confirmed != 0);
                    partnerTradeOffer_ = offer.summary;
                    TryCommitTradeLocked();
                }
            }
            break;
        }

        case CoopPacketType::TradeCommit: {
            if (payload.size() == sizeof(TradeCommitPayload)) {
                TradeCommitPayload commit{};
                std::memcpy(&commit, payload.data(), sizeof(commit));
                activeTradeId_ = commit.tradeId;
                std::memcpy(pendingIncomingTradeMon_.data(), commit.rawPartyPokemon220, 220u);
                partnerTradeCommitReceived_ = true;
                if (localTradeCommitSent_ && localTradeSlot_ >= 0) {
                    ApplyIncomingTradePokemonLocked(static_cast<uint8_t>(localTradeSlot_), pendingIncomingTradeMon_.data());
                } else {
                    TryCommitTradeLocked();
                }
            }
            break;
        }

        case CoopPacketType::TradeCompleteAck: {
            break;
        }

        case CoopPacketType::NativeBattleInvite: {
            if (payload.size() == sizeof(NativeBattleInvitePayload)) {
                NativeBattleInvitePayload inv{};
                std::memcpy(&inv, payload.data(), sizeof(inv));

                // Race & Busy Guard: if we are ALREADY in a battle, intercepting our own battle simultaneously,
                // trading, or not in Overworld (e.g. Title/Save/Battle), reply declined immediately so Initiator
                // proceeds Solo cleanly instead of stalling for 20 seconds!
                const bool busyForCoop =
                    nativeBattleActive_ || inCoopBattle_ || outgoingNativeBattlePending_ ||
                    tradeSessionActive_ || (romHookActive_ && !localInOverworld_);
                if (busyForCoop) {
                    NativeBattleReadyPayload busyReply{};
                    busyReply.battleId = inv.battleId;
                    busyReply.accepted = 0u;
                    SendReliableLocked(peerEndpoint_, CoopPacketType::NativeBattleReady, &busyReply, sizeof(busyReply));
                    break;
                }

                nativeBattleData_ = PendingNativeBattleData{};
                nativeBattleData_.invite = inv;
                nativeBattleData_.hasInvite = true;
                activeNativeBattleId_ = inv.battleId;
                nativeBattleIsInitiator_ = false;
                nativeBattleIsPvp_ = (inv.mode == 2u);
                lastBattleInvite_.battleKind = inv.battleKind;
                lastBattleInvite_.mapId = inv.mapId;

                if (inv.mode == 1u) {
                    // Co-op 2v2 Multi-Battle invite -> show instant Join/Decline banner on Partner!
                    pendingBattleInvite_ = true;
                } else if (inv.mode == 2u && !isHost_) {
                    // Guest received Host's 1v1 PvP Invite (already accepted via InteractReply!)
                    // Wait for Host's mon chunks (slot 0) in NativeBattleMonChunk below, then auto-launch!
                    pendingPartnerAcceptLaunch_ = true;
                }
            }
            break;
        }

        case CoopPacketType::NativeBattleMonChunk: {
            if (payload.size() == sizeof(NativeBattleMonChunkPayload)) {
                NativeBattleMonChunkPayload chunk{};
                std::memcpy(&chunk, payload.data(), sizeof(chunk));
                if (chunk.battleId == activeNativeBattleId_ && chunk.partySlot < 4u && chunk.monIndex < 6u) {
                    std::memcpy(nativeBattleData_.slotMons[chunk.partySlot][chunk.monIndex].data(), chunk.rawPartyPokemon220, 220u);
                    nativeBattleData_.slotReceivedMask[chunk.partySlot] |= static_cast<uint8_t>(1u << chunk.monIndex);

                    // Auto-launch Guest 1v1 PvP as soon as all Host mons (slot 0) arrive!
                    if (pendingPartnerAcceptLaunch_ && nativeBattleData_.hasInvite &&
                        nativeBattleData_.invite.mode == 2u && !isHost_) {
                        const uint8_t hCnt = nativeBattleData_.invite.partyCount[0];
                        const uint8_t hMask = hCnt > 0u ? static_cast<uint8_t>((1u << hCnt) - 1u) : 0u;
                        if (hCnt > 0u && (nativeBattleData_.slotReceivedMask[0] & hMask) == hMask &&
                            IsValidMainRamPtr(livePokePartyPtr_)) {
                            pendingPartnerAcceptLaunch_ = false;
                            const uint32_t gCnt = std::min<uint32_t>(ReadRam32(livePokePartyPtr_ + 4u), 6u);
                            if (gCnt > 0u) {
                                uint8_t myGender = 0;
                                std::string myName;
                                ReadLocalMyStatusGenderAndNameLocked(myGender, myName);
                                NativeBattleReadyPayload ready{};
                                ready.battleId = activeNativeBattleId_;
                                ready.accepted = 1u;
                                ready.joinerGender = myGender;
                                ready.joinerPartyCount = static_cast<uint8_t>(gCnt);
                                std::strncpy(ready.joinerName, myName.c_str(), sizeof(ready.joinerName) - 1);
                                nativeBattleData_.ready = ready;
                                nativeBattleData_.readyReceived = true;

                                for (uint8_t i = 0; i < ready.joinerPartyCount; ++i) {
                                    NativeBattleMonChunkPayload gChunk{};
                                    gChunk.battleId = activeNativeBattleId_;
                                    gChunk.partySlot = 1u;
                                    gChunk.monIndex = i;
                                    gChunk.totalInSlot = ready.joinerPartyCount;
                                    ReadRamBytes(livePokePartyPtr_ + 8u + static_cast<uint32_t>(i) * 220u, gChunk.rawPartyPokemon220, 220u);
                                    std::memcpy(nativeBattleData_.slotMons[1][i].data(), gChunk.rawPartyPokemon220, 220u);
                                    nativeBattleData_.slotReceivedMask[1] |= static_cast<uint8_t>(1u << i);
                                    SendReliableLocked(peerEndpoint_, CoopPacketType::NativeBattleMonChunk, &gChunk, sizeof(gChunk));
                                }
                                SendReliableLocked(peerEndpoint_, CoopPacketType::NativeBattleReady, &ready, sizeof(ready));

                                // Arm Guest's ARM9 remoteBattleLaunchReq = 1 (Client 1 = 1v1 PvP Guest!)
                                const auto& inv = nativeBattleData_.invite;
                                const uint8_t req = 1u, comp = 1u, rule = 0u, multi = 0u, myCid = 1u, pmask = 0x03u, tmask = 0x03u, noExp = 1u, isPvp = 1u;
                                WriteRamBytes(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, launchCompetitor), &comp, 1);
                                WriteRamBytes(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, launchRule), &rule, 1);
                                WriteRamBytes(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, launchMultiMode), &multi, 1);
                                WriteRamBytes(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, launchMyClientId), &myCid, 1);
                                WriteRamBytes(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, launchPartyMask), &pmask, 1);
                                WriteRamBytes(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, launchTrainerMask), &tmask, 1);
                                WriteRamBytes(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, launchBgmId), &inv.bgmId, 2);
                                WriteRamBytes(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, launchWinBgmId), &inv.winBgmId, 2);
                                WriteRamBytes(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, launchFieldSit), inv.fieldSit, 16);
                                WriteRamBytes(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, launchNoExp), &noExp, 1);
                                WriteRamBytes(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, launchIsPvp), &isPvp, 1);
                                WriteRamBytes(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, remoteBattleLaunchReq), &req, 1);
                                remoteLaunchStartFrame_ = frameCounter;
                            }
                        }
                    }
                }
            }
            break;
        }

        case CoopPacketType::NativeBattleReady: {
            if (payload.size() == sizeof(NativeBattleReadyPayload)) {
                NativeBattleReadyPayload r{};
                std::memcpy(&r, payload.data(), sizeof(r));
                if (r.battleId == activeNativeBattleId_) {
                    nativeBattleData_.ready = r;
                    nativeBattleData_.readyReceived = true;
                    if (!r.accepted && outgoingNativeBattlePending_) {
                        // Partner declined Co-op -> Initiator immediately continues Solo!
                        const uint8_t solo = 3u;
                        WriteRamBytes(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, battleHookState), &solo, 1);
                        outgoingNativeBattlePending_ = false;
                    }
                }
            }
            break;
        }

        case CoopPacketType::NativeBattleAction: {
            if (payload.size() == sizeof(NativeBattleActionPayload)) {
                NativeBattleActionPayload act{};
                std::memcpy(&act, payload.data(), sizeof(act));
                if (act.battleId == activeNativeBattleId_) {
                    // Route to sender's BTL_CLIENT seat (0..3); fallback to partnerClientId for older builds!
                    uint8_t seatCid = act.senderClientId;
                    if (seatCid >= 4u || (remoteClientMask_ != 0u && !(remoteClientMask_ & (1u << seatCid)))) {
                        seatCid = nativeBattlePartnerClientId_ & 3u;
                    }
                    auto& q = rxSeatQueues_[seatCid];
                    bool dup = false;
                    auto it = q.begin();
                    while (it != q.end() && it->actionSeq < act.actionSeq) {
                        ++it;
                    }
                    if (it != q.end() && it->actionSeq == act.actionSeq) {
                        dup = true;
                    }
                    if (!dup) {
                        q.insert(it, act);
                    }
                }
            }
            break;
        }

        case CoopPacketType::NativeBattleCancel: {
            if (payload.size() == sizeof(NativeBattleCancelPayload)) {
                NativeBattleCancelPayload c{};
                std::memcpy(&c, payload.data(), sizeof(c));
                if (c.battleId == activeNativeBattleId_) {
                    if (pendingBattleInvite_) {
                        pendingBattleInvite_ = false;
                    }
                    if (outgoingNativeBattlePending_) {
                        const uint8_t solo = 3u;
                        WriteRamBytes(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, battleHookState), &solo, 1);
                        outgoingNativeBattlePending_ = false;
                    }
                }
            }
            break;
        }

        case CoopPacketType::BattleInvite: {
            if (payload.size() == sizeof(BattleInvitePayload)) {
                std::memcpy(&lastBattleInvite_, payload.data(), sizeof(lastBattleInvite_));
                partnerBattleRosterCount_ = std::min<uint8_t>(
                    lastBattleInvite_.senderPartyCount,
                    RomConstants::kMaxCoopPartyPerPlayer
                );
                for (uint8_t i = 0; i < partnerBattleRosterCount_; ++i) {
                    partnerBattleRoster_[i] = lastBattleInvite_.senderParty[i];
                }
                partnerOverworld_.trainerGender = lastBattleInvite_.senderTrainerGender;
                partnerOverworld_.trainerAvatarClass = lastBattleInvite_.senderAvatarClass;
                pendingBattleInvite_ = true;
            }
            break;
        }

        case CoopPacketType::BattleJoin: {
            if (payload.size() == sizeof(BattleJoinPayload)) {
                BattleJoinPayload join{};
                std::memcpy(&join, payload.data(), sizeof(join));
                if (join.accepted) {
                    partnerBattleRosterCount_ = std::min<uint8_t>(
                        join.joinerPartyCount,
                        RomConstants::kMaxCoopPartyPerPlayer
                    );
                    for (uint8_t i = 0; i < partnerBattleRosterCount_; ++i) {
                        partnerBattleRoster_[i] = join.joinerParty[i];
                    }
                    partnerOverworld_.trainerGender = join.joinerTrainerGender;
                    partnerOverworld_.trainerAvatarClass = join.joinerAvatarClass;
                    inCoopBattle_ = true;
                    battleControlMode_ = CoopBattleControlMode::LivePartnerLockstep;
                    pendingBattleInvite_ = false;
                    battleTurnNumber_ = 1;
                    currentTurnBallOwner_ = 0;
                }
            }
            break;
        }

        case CoopPacketType::BattleTurnLockstep: {
            if (payload.size() == sizeof(BattleTurnLockstepPayload)) {
                BattleTurnLockstepPayload turn{};
                std::memcpy(&turn, payload.data(), sizeof(turn));
                battleTurnNumber_ = turn.turnNumber;
                if (turn.actionType == 3 && currentTurnBallOwner_ == 0) {
                    currentTurnBallOwner_ = turn.playerSlot;
                }
            }
            break;
        }

        case CoopPacketType::BattleEnd: {
            inCoopBattle_ = false;
            battleControlMode_ = CoopBattleControlMode::None;
            pendingBattleInvite_ = false;
            standbyHostInBattle_ = false;
            currentTurnBallOwner_ = 0;
            break;
        }

        case CoopPacketType::Goodbye: {
            if (inCoopBattle_ || nativeBattleActive_) {
                TriggerMidBattleAiFailoverLocked(frameCounter);
            } else {
                connected_ = false;
                standbyHostInBattle_ = false;
                pendingBattleInvite_ = false;
                pendingInteractKind_ = CoopInteractKind::None;
                outgoingInteractKind_ = CoopInteractKind::None;
                if (outgoingNativeBattlePending_) {
                    const uint8_t solo = 3u;
                    WriteRamBytes(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, battleHookState), &solo, 1);
                    outgoingNativeBattlePending_ = false;
                }
                if (remoteLaunchStartFrame_ != 0u) {
                    const uint8_t abortFree = 4u;
                    WriteRamBytes(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, remoteBattleLaunchReq), &abortFree, 1);
                    remoteLaunchStartFrame_ = 0u;
                }
                ResetTradeStateLocked();
                partnerBattleRosterCount_ = 0;
                partnerLiveParty_.clear();
                partnerOverworld_ = OverworldStatePayload{};
                partnerFollowerVisible_ = false;
            }
            break;
        }

        default:
            break;
    }
}

void CoopMemoryBridge::SendWorldSnapshotToPeer(const PeerEndpoint& dest) {
    constexpr uint16_t kChunkSize = 256;
    for (uint16_t off = 0; off < RomConstants::kEventWorkSize; off += kChunkSize) {
        WorldSnapshotChunkPayload chunk{};
        chunk.offset = off;
        chunk.length = static_cast<uint16_t>(std::min<uint32_t>(kChunkSize, RomConstants::kEventWorkSize - off));
        chunk.totalSize = RomConstants::kEventWorkSize;
        std::memcpy(chunk.data, hostEventWorkCache_.data() + off, chunk.length);
        SendReliableLocked(dest, CoopPacketType::WorldSnapshotChunk, &chunk, sizeof(chunk));
    }
}

void CoopMemoryBridge::SendBattleInvite(uint8_t battleKind, uint16_t trainerOrSpeciesId) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!connected_) return;
    RefreshLocalLivePartyLocked();

    BattleInvitePayload inv{};
    inv.battleKind = battleKind;
    inv.effectiveLevelCap = shadowWorld_.IsGuestSessionActive() ? shadowWorld_.EffectiveBattleSyncCap() : 0;
    inv.mapId = localOverworld_.mapId;
    inv.trainerOrSpeciesId = trainerOrSpeciesId;
    inv.difficultyTier = static_cast<uint8_t>(difficultyTier_);
    inv.maxPartyPerPlayer = RomConstants::kMaxCoopPartyPerPlayer;
    inv.initialBattleSeed = StepGen5Lcg(worldLcgSeed_);
    inv.senderPartyCount = localBattleRosterCount_;
    inv.senderTrainerGender = localOverworld_.trainerGender;
    inv.senderAvatarClass = localOverworld_.trainerAvatarClass;
    for (uint8_t i = 0; i < localBattleRosterCount_; ++i) {
        inv.senderParty[i] = localBattleRoster_[i];
    }

    lastBattleInvite_ = inv;
    inCoopBattle_ = true;
    battleControlMode_ = CoopBattleControlMode::LivePartnerLockstep;
    battleTurnNumber_ = 1;
    currentTurnBallOwner_ = 0;

    SendReliableLocked(peerEndpoint_, CoopPacketType::BattleInvite, &inv, sizeof(inv));
}

void CoopMemoryBridge::SetAutoInviteBattles(bool enabled) {
    std::lock_guard<std::mutex> lock(mutex_);
    autoInviteBattles_ = enabled;
}

void CoopMemoryBridge::SoloOverridePendingBattle() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!outgoingNativeBattlePending_) {
        return;
    }
    const uint8_t solo = 3u;
    WriteRamBytes(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, battleHookState), &solo, 1);
    outgoingNativeBattlePending_ = false;
    if (connected_) {
        NativeBattleCancelPayload c{};
        c.battleId = activeNativeBattleId_;
        c.reason = 0u; // Initiator went Solo
        SendReliableLocked(peerEndpoint_, CoopPacketType::NativeBattleCancel, &c, sizeof(c));
    }
}

void CoopMemoryBridge::DeclinePendingBattleInvite() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!pendingBattleInvite_) {
        return;
    }
    pendingBattleInvite_ = false;
    if (connected_ && nativeBattleData_.hasInvite && activeNativeBattleId_ != 0u) {
        NativeBattleReadyPayload r{};
        r.battleId = activeNativeBattleId_;
        r.accepted = 0u;
        SendReliableLocked(peerEndpoint_, CoopPacketType::NativeBattleReady, &r, sizeof(r));
    }
}

void CoopMemoryBridge::AcceptPendingBattleInvite() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!connected_ || !pendingBattleInvite_) return;
    RefreshLocalLivePartyLocked();

    pendingBattleInvite_ = false;

    // Native Gen 5 OV[167] Co-op 2v2 Multi-Battle launch!
    if (nativeBattleData_.hasInvite && nativeBattleData_.invite.mode == 1u &&
        romHookActive_ && IsValidMainRamPtr(livePokePartyPtr_)) {
        const uint32_t liveCnt = std::min<uint32_t>(ReadRam32(livePokePartyPtr_ + 4u), 6u);
        // Pick up to 3 mons for Guest's 3+3 Co-op roster, prioritizing healthy mons if slots 0..2 are all fainted!
        std::vector<uint32_t> chosenIndices;
        for (uint32_t i = 0; i < liveCnt && chosenIndices.size() < RomConstants::kMaxCoopPartyPerPlayer; ++i) {
            uint8_t rawTmp[220];
            DecryptedGen5Mon dec{};
            if (ReadRamBytes(livePokePartyPtr_ + 8u + i * 220u, rawTmp, 220u) &&
                DecryptGen5PartyPokemon(rawTmp, dec) && dec.currentHp > 0u) {
                chosenIndices.push_back(i);
            }
        }
        if (chosenIndices.empty()) {
            for (uint32_t i = 0; i < std::min<uint32_t>(liveCnt, RomConstants::kMaxCoopPartyPerPlayer); ++i) {
                chosenIndices.push_back(i);
            }
        }
        const uint8_t joinerCount = static_cast<uint8_t>(chosenIndices.size());
        if (joinerCount > 0u) {
            uint8_t myGender = 0;
            std::string myName;
            ReadLocalMyStatusGenderAndNameLocked(myGender, myName);
            NativeBattleReadyPayload ready{};
            ready.battleId = activeNativeBattleId_;
            ready.accepted = 1u;
            ready.joinerGender = myGender;
            ready.joinerPartyCount = joinerCount;
            std::strncpy(ready.joinerName, myName.c_str(), sizeof(ready.joinerName) - 1);
            nativeBattleData_.ready = ready;
            nativeBattleData_.readyReceived = true;

            for (uint8_t i = 0; i < joinerCount; ++i) {
                guestBattleSourceSlots_[i] = static_cast<uint8_t>(chosenIndices[i]);
                NativeBattleMonChunkPayload chunk{};
                chunk.battleId = activeNativeBattleId_;
                chunk.partySlot = 2u;
                chunk.monIndex = i;
                chunk.totalInSlot = joinerCount;
                ReadRamBytes(livePokePartyPtr_ + 8u + chosenIndices[i] * 220u, chunk.rawPartyPokemon220, 220u);
                std::memcpy(nativeBattleData_.slotMons[2][i].data(), chunk.rawPartyPokemon220, 220u);
                nativeBattleData_.slotReceivedMask[2] |= static_cast<uint8_t>(1u << i);
                SendReliableLocked(peerEndpoint_, CoopPacketType::NativeBattleMonChunk, &chunk, sizeof(chunk));
            }
            SendReliableLocked(peerEndpoint_, CoopPacketType::NativeBattleReady, &ready, sizeof(ready));

            // Arm Guest's ARM9 remoteBattleLaunchReq = 1 (Client 2 = Guest Co-op 2v2 Multi-Battle!)
            const auto& inv = nativeBattleData_.invite;
            const uint8_t req = 1u;
            const uint8_t myCid = 2u;
            const uint8_t pmask = static_cast<uint8_t>(0x07u | (inv.partyCount[3] > 0u ? 0x08u : 0x00u));
            const uint8_t tmask = static_cast<uint8_t>((inv.competitor ? 0x07u : 0x05u) | (inv.partyCount[3] > 0u ? 0x08u : 0x00u));
            const uint8_t noExp = 0u; // Guest earns real EXP & Levels in Co-op Multi-Battles!
            const uint8_t isPvp = 0u;
            WriteRamBytes(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, launchCompetitor), &inv.competitor, 1);
            WriteRamBytes(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, launchRule), &inv.rule, 1);
            WriteRamBytes(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, launchMultiMode), &inv.multiMode, 1);
            WriteRamBytes(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, launchMyClientId), &myCid, 1);
            WriteRamBytes(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, launchPartyMask), &pmask, 1);
            WriteRamBytes(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, launchTrainerMask), &tmask, 1);
            WriteRamBytes(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, launchBgmId), &inv.bgmId, 2);
            WriteRamBytes(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, launchWinBgmId), &inv.winBgmId, 2);
            WriteRamBytes(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, launchFieldSit), inv.fieldSit, 16);
            WriteRamBytes(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, launchNoExp), &noExp, 1);
            WriteRamBytes(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, launchIsPvp), &isPvp, 1);
            WriteRamBytes(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, remoteBattleLaunchReq), &req, 1);
            remoteLaunchStartFrame_ = lastFrameCounter_;
            return;
        }
    }

    // Legacy / unit-test fallback path (no live DS MainRAM attached)
    inCoopBattle_ = true;
    battleControlMode_ = CoopBattleControlMode::LivePartnerLockstep;
    battleTurnNumber_ = 1;
    currentTurnBallOwner_ = 0;

    BattleJoinPayload join{};
    join.accepted = 1;
    join.joinerPartyCount = localBattleRosterCount_;
    join.joinerTrainerGender = localOverworld_.trainerGender;
    join.joinerAvatarClass = localOverworld_.trainerAvatarClass;
    join.echoedBattleSeed = lastBattleInvite_.initialBattleSeed;
    for (uint8_t i = 0; i < localBattleRosterCount_; ++i) {
        join.joinerParty[i] = localBattleRoster_[i];
    }

    SendReliableLocked(peerEndpoint_, CoopPacketType::BattleJoin, &join, sizeof(join));
}

void CoopMemoryBridge::SubmitBattleTurnAction(uint8_t actionType, uint16_t moveOrItemId, uint8_t targetSlot) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!connected_ || !inCoopBattle_ || battleControlMode_ != CoopBattleControlMode::LivePartnerLockstep) return;
    BattleTurnLockstepPayload turn{};
    turn.turnNumber = battleTurnNumber_;
    turn.playerSlot = isHost_ ? 1 : 2;
    turn.actionType = actionType;
    turn.moveOrItemId = moveOrItemId;
    turn.targetSlot = targetSlot;
    if (actionType == 3 && currentTurnBallOwner_ == 0) {
        currentTurnBallOwner_ = turn.playerSlot;
        turn.ballMutexGranted = 1;
    }
    turn.turnRngSeed = StepGen5Lcg(worldLcgSeed_);

    SendReliableLocked(peerEndpoint_, CoopPacketType::BattleTurnLockstep, &turn, sizeof(turn));
}

void CoopMemoryBridge::EndCoopBattle() {
    std::lock_guard<std::mutex> lock(mutex_);
    inCoopBattle_ = false;
    battleControlMode_ = CoopBattleControlMode::None;
    pendingBattleInvite_ = false;
    currentTurnBallOwner_ = 0;
    if (connected_) {
        SendReliableLocked(peerEndpoint_, CoopPacketType::BattleEnd, nullptr, 0);
    }
}

void CoopMemoryBridge::BroadcastEventDelta(const EventDelta& delta) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!connected_) return;
    EventDeltaPayload p{};
    p.kind = static_cast<uint8_t>(delta.kind);
    p.id = delta.id;
    p.value = delta.value;
    SendReliableLocked(peerEndpoint_, CoopPacketType::EventWorkDelta, &p, sizeof(p));
}

void CoopMemoryBridge::BroadcastWildPhenomenon(
    uint16_t mapId,
    int16_t x,
    int16_t y,
    uint8_t phenomType,
    uint16_t species,
    uint8_t level,
    uint32_t pid
) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!isHost_ || !connected_ || !wildSyncEnabled_) return;
    activeWildSync_.mapId = mapId;
    activeWildSync_.phenomenonActive = 1;
    activeWildSync_.phenomenonType = phenomType;
    activeWildSync_.phenomX = x;
    activeWildSync_.phenomY = y;
    activeWildSync_.lcgSeed = StepGen5Lcg(worldLcgSeed_);
    activeWildSync_.lockedSpecies = species;
    activeWildSync_.lockedLevel = level;
    activeWildSync_.lockedPid = pid;

    SendReliableLocked(peerEndpoint_, CoopPacketType::WildSpawnSync, &activeWildSync_, sizeof(activeWildSync_));
}

std::vector<CoopBattleMonSlot> CoopMemoryBridge::PartnerBattleRoster() const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<CoopBattleMonSlot> out;
    out.reserve(partnerBattleRosterCount_);
    for (uint8_t i = 0; i < partnerBattleRosterCount_; ++i) {
        out.push_back(partnerBattleRoster_[i]);
    }
    return out;
}

uint16_t CoopMemoryBridge::BoundUdpPort() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return socket_.BoundPort();
}

bool CoopMemoryBridge::IsSaveStateAllowed() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return !connected_ && !isHost_ && !dsr1OnlineActive_ && !inCoopBattle_;
}

CoopHudStatus CoopMemoryBridge::GetHudStatus() const {
    std::lock_guard<std::mutex> lock(mutex_);
    CoopHudStatus s{};
    s.connected = connected_;
    s.isHost = isHost_;
    s.inCoopBattle = inCoopBattle_;
    s.standbyHostInBattle = standbyHostInBattle_;
    s.aiFailoverActive = (battleControlMode_ == CoopBattleControlMode::AiPartnerFailover);
    s.guestAheadShieldActive = shadowWorld_.IsGuestSessionActive() && shadowWorld_.IsGuestAheadOfHost();
    s.effectiveBattleCap = shadowWorld_.EffectiveBattleSyncCap();
    s.battleLevelSyncActive = s.effectiveBattleCap > 0;
    s.saveStateLocked = connected_ || isHost_ || dsr1OnlineActive_ || inCoopBattle_;
    s.romHookActive = romHookActive_;
    s.localInOverworld = localInOverworld_;
    const bool sameZone = (localOverworld_.mapId != 0) && (localOverworld_.mapId == partnerOverworld_.mapId);
    const bool isSeamlessOverworldMat = (localOverworld_.matrixId == 0u || (localOverworld_.matrixId >= 210u && localOverworld_.matrixId <= 219u));
    const bool sameSeamless = isSeamlessOverworldMat && (partnerOverworld_.matrixId == localOverworld_.matrixId);
    s.sameMapAsPartner = connected_ && localInOverworld_ && (sameZone || sameSeamless);
    s.partnerMmdlVisible = connected_ && localInOverworld_ && partnerMmdlVisible_;
    s.partnerFollowerVisible = connected_ && localInOverworld_ && partnerFollowerVisible_;
    s.localFollowerObjCode = localOverworld_.followerObjCode;
    s.partnerFollowerObjCode = partnerOverworld_.followerObjCode;
    s.autoInviteBattles = autoInviteBattles_;
    s.localMatrixId = localOverworld_.matrixId;
    s.partnerMatrixId = partnerOverworld_.matrixId;
    s.difficultyTier = difficultyTier_;
    s.maxPartyPerPlayer = RomConstants::kMaxCoopPartyPerPlayer;
    s.partnerPartyCount = static_cast<uint8_t>(std::max<size_t>(partnerBattleRosterCount_, partnerLiveParty_.size()));

    if (s.aiFailoverActive) {
        s.sessionPhase = CoopSessionPhase::InBattleAiFailover;
    } else if (inCoopBattle_) {
        s.sessionPhase = CoopSessionPhase::InCoopBattle;
    } else if (connected_ && standbyHostInBattle_) {
        s.sessionPhase = CoopSessionPhase::ConnectedStandbyHostInBattle;
    } else if (connected_) {
        s.sessionPhase = CoopSessionPhase::ConnectedOverworldSync;
    } else if (isHost_) {
        s.sessionPhase = CoopSessionPhase::HostingWaiting;
    } else {
        s.sessionPhase = CoopSessionPhase::Offline;
    }

    s.rttMs = rttMs_;
    s.localMapId = localOverworld_.mapId;
    s.partnerMapId = partnerOverworld_.mapId;
    s.localX = localOverworld_.x;
    s.localY = localOverworld_.y;
    s.partnerX = partnerOverworld_.x;
    s.partnerY = partnerOverworld_.y;
    s.localTrainerGender = localOverworld_.trainerGender;
    s.localAvatarGraphicId = localOverworld_.avatarGraphicId;
    s.partnerTrainerGender = partnerOverworld_.trainerGender;
    s.partnerTrainerAvatarClass = partnerOverworld_.trainerAvatarClass;
    s.partnerAvatarGraphicId = partnerOverworld_.avatarGraphicId;
    s.personalLevelCap = shadowWorld_.IsGuestSessionActive()
        ? shadowWorld_.PersonalCap().levelCap
        : ShadowWorldManager::EvaluateLevelCap(localConfig0_, localBadgeMask_, hostEventWorkCache_.data()).levelCap;
    s.hostLevelCap = shadowWorld_.IsGuestSessionActive()
        ? shadowWorld_.HostCap().levelCap
        : s.personalLevelCap;
    s.pendingBattleInvite = pendingBattleInvite_;
    s.pendingBattleKind = lastBattleInvite_.battleKind;
    s.outgoingBattleInvitePending = outgoingNativeBattlePending_;
    s.outgoingBattleKind = nativeBattleData_.hasInvite ? nativeBattleData_.invite.battleKind : 0u;
    s.nativeBattleLockstepActive = nativeBattleActive_;
    s.nativeBattleIsPvp = nativeBattleIsPvp_;

    s.pendingInteractKind = static_cast<uint8_t>(pendingInteractKind_);
    s.outgoingInteractKind = static_cast<uint8_t>(outgoingInteractKind_);
    s.tradeSessionActive = tradeSessionActive_;
    s.localTradeSlot = localTradeSlot_;
    s.partnerTradeSlot = partnerTradeSlot_;
    s.localTradeConfirmed = localTradeConfirmed_;
    s.partnerTradeConfirmed = partnerTradeConfirmed_;
    s.partnerTradeOffer = partnerTradeOffer_;
    s.tradeCompletedNotice = tradeCompletedNotice_;
    s.lastErrorMessage = lastErrorMessage_;

    s.roomCode = roomCode_;
    s.partnerName = partnerName_;
    s.partnerPlatform = partnerPlatform_;
    return s;
}

uint32_t CoopMemoryBridge::ReadRam32(uint32_t addr) const {
    uint32_t v = 0;
    if (ReadRamBytes(addr, &v, sizeof(v))) {
        return v;
    }
    return 0;
}

void CoopMemoryBridge::WriteRam32(uint32_t addr, uint32_t val) {
    WriteRamBytes(addr, &val, sizeof(val));
}

bool CoopMemoryBridge::ReadRamBytes(uint32_t addr, void* outBuf, size_t len) const {
    if (!mainRam_ || addr < RomConstants::kMainRamBase) {
        return false;
    }
    const size_t offset = static_cast<size_t>(addr - RomConstants::kMainRamBase);
    if (offset + len > mainRamSize_) {
        return false;
    }
    std::memcpy(outBuf, mainRam_ + offset, len);
    return true;
}

bool CoopMemoryBridge::WriteRamBytes(uint32_t addr, const void* inBuf, size_t len) {
    if (!mainRam_ || addr < RomConstants::kMainRamBase) {
        return false;
    }
    const size_t offset = static_cast<size_t>(addr - RomConstants::kMainRamBase);
    if (offset + len > mainRamSize_) {
        return false;
    }
    std::memcpy(mainRam_ + offset, inBuf, len);
    return true;
}

} // namespace legend
