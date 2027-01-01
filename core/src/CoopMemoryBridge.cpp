#include "CoopMemoryBridge.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <thread>

namespace legend {

namespace {

constexpr int64_t kReliableRetransmitMs = 120;
constexpr uint32_t kMaxReliableRetries = 30;
constexpr size_t kSeenReliableWindow = 64;

} // namespace

CoopMemoryBridge::CoopMemoryBridge(PlatformKind localPlatform)
    : localPlatform_(localPlatform) {
    hostEventWorkCache_.fill(0);
    prevLiveEventWork_.fill(0);
    incomingWorldSnapshot_.fill(0);
    localOverworld_.trainerGender = 0;
    localOverworld_.avatarGraphicId = RomConstants::kDefaultMaleOverworldGraphicId;
    localOverworld_.trainerAvatarClass = 0;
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
    livePokePartyPtr_ = 0;
    liveMyStatusPtr_ = 0;
    liveZukanPtr_ = 0;
    liveEventWorkPtr_ = 0;
    hasPrevLiveEventWork_ = false;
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
    inCoopBattle_ = false;
    battleControlMode_ = CoopBattleControlMode::None;
    pendingBattleInvite_ = false;
    pendingInteractKind_ = CoopInteractKind::None;
    outgoingInteractKind_ = CoopInteractKind::None;
    ResetTradeStateLocked();
    partnerBattleRosterCount_ = 0;
    partnerLiveParty_.clear();
    partnerOverworld_ = OverworldStatePayload{};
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
        box.protocolVersion = 3;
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
        livePokePartyPtr_ = box.pokePartyPtr;
        liveMyStatusPtr_ = box.myStatusPtr;
        liveZukanPtr_ = box.zukanPtr;
        liveEventWorkPtr_ = box.eventWorkPtr;

        if (localInOverworld_) {
            localOverworld_.mapId = box.localMapId;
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

            if (box.partnerInteractSeq != lastSeenInteractSeq_) {
                lastSeenInteractSeq_ = box.partnerInteractSeq;
                inGameInteractPending_ = true;
            }
        }

        if (isHost_ && box.eventWorkPtr >= RomConstants::kMainRamBase) {
            ReadRamBytes(box.eventWorkPtr, hostEventWorkCache_.data(), RomConstants::kEventWorkSize);
        } else if (!isHost_ && shadowWorld_.IsGuestSessionActive() && box.eventWorkPtr >= RomConstants::kMainRamBase) {
            WriteRamBytes(box.eventWorkPtr, shadowWorld_.ActiveRamEventWork().data(), RomConstants::kEventWorkSize);
        }
    }

    // Write remote partner Overworld Actor state (ARM9 CoopArm9_OnFrame spawns & moves real MMdl objId=0x00FE!)
    const bool partnerValidPos = (partnerOverworld_.mapId != 0);
    box.partnerPresent = (connected_ && !standbyHostInBattle_ && partnerValidPos) ? 1 : 0;
    box.partnerMapId = partnerOverworld_.mapId;
    box.partnerX = partnerOverworld_.x;
    box.partnerY = partnerOverworld_.y;
    box.partnerZ = partnerOverworld_.z;
    // Always supply valid fx32 coordinates so ARM9 helper needs zero ternary fallback branches!
    box.partnerFxX = partnerOverworld_.fxX != 0
        ? partnerOverworld_.fxX
        : ((static_cast<int32_t>(partnerOverworld_.x) << 16) | 0x8000);
    box.partnerFxY = partnerOverworld_.fxY != 0
        ? partnerOverworld_.fxY
        : ((static_cast<int32_t>(partnerOverworld_.y) << 16) | 0x8000);
    box.partnerFxZ = partnerOverworld_.fxZ != 0 ? partnerOverworld_.fxZ : box.localFxZ;
    box.partnerDir = partnerOverworld_.dir;
    box.partnerMoveAnim = partnerOverworld_.moveAnim;
    box.partnerMovementMode = partnerOverworld_.movementMode;
    box.partnerLeadSpecies = partnerOverworld_.leadSpecies;
    box.partnerBadgeCount = partnerOverworld_.badgeCount;
    box.partnerLevelCap = partnerOverworld_.personalLevelCap;
    box.partnerTrainerGender = partnerOverworld_.trainerGender;
    box.partnerTrainerAvatarClass = partnerOverworld_.trainerAvatarClass;
    box.partnerAvatarGraphicId = (partnerOverworld_.avatarGraphicId != 0 && partnerOverworld_.avatarGraphicId > 1)
        ? partnerOverworld_.avatarGraphicId
        : (partnerOverworld_.trainerGender ? RomConstants::kDefaultFemaleOverworldGraphicId : RomConstants::kDefaultMaleOverworldGraphicId);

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

    // First initialization writes the full zeroed struct so +0x0C..+0x53 never hold stale RAM bytes;
    // subsequent frames write ONLY emulator-owned fields (do NOT overwrite ARM9 telemetry 0x0C, 0x14..0x53!).
    if (needFullWrite) {
        WriteRamBytes(RomConstants::kCoopMailboxRamAddr, &box, sizeof(box));
    } else {
        WriteRam32(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, magic), box.magic);
        WriteRam32(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, protocolVersion), box.protocolVersion);
        WriteRam32(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, hostHeartbeatFrame), box.hostHeartbeatFrame);
        WriteRam32(RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, flags), box.flags);
        WriteRamBytes(
            RomConstants::kCoopMailboxRamAddr + offsetof(CoopRamMailbox, partnerPresent),
            &box.partnerPresent,
            sizeof(CoopRamMailbox) - offsetof(CoopRamMailbox, partnerPresent)
        );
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
    if (!connected_ || !localInOverworld_ || localOverworld_.mapId == 0 ||
        localOverworld_.mapId != partnerOverworld_.mapId ||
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
        } else if (kind == CoopInteractKind::PvpBattle || kind == CoopInteractKind::CoopMultiBattle) {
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
            // Backwards-compatible with both legacy 20-byte Android payload & extended 32-byte fx32 payload!
            if (payload.size() == sizeof(OverworldStatePayload)) {
                std::memcpy(&partnerOverworld_, payload.data(), sizeof(partnerOverworld_));
            } else if (payload.size() == sizeof(OverworldStatePayload) - 12u) {
                OverworldStatePayload legacy{};
                std::memcpy(&legacy, payload.data(), payload.size());
                legacy.fxX = (static_cast<int32_t>(legacy.x) << 16) | 0x8000;
                legacy.fxY = (static_cast<int32_t>(legacy.y) << 16) | 0x8000;
                legacy.fxZ = 0;
                partnerOverworld_ = legacy;
            } else {
                return;
            }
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
                    } else if (kind == CoopInteractKind::PvpBattle || kind == CoopInteractKind::CoopMultiBattle) {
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
            if (inCoopBattle_) {
                TriggerMidBattleAiFailoverLocked(frameCounter);
            } else {
                connected_ = false;
                standbyHostInBattle_ = false;
                pendingBattleInvite_ = false;
                pendingInteractKind_ = CoopInteractKind::None;
                outgoingInteractKind_ = CoopInteractKind::None;
                ResetTradeStateLocked();
                partnerBattleRosterCount_ = 0;
                partnerLiveParty_.clear();
                partnerOverworld_ = OverworldStatePayload{};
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

void CoopMemoryBridge::AcceptPendingBattleInvite() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!connected_ || !pendingBattleInvite_) return;
    RefreshLocalLivePartyLocked();

    pendingBattleInvite_ = false;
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
    s.sameMapAsPartner = connected_ && localInOverworld_ &&
                         (localOverworld_.mapId != 0) &&
                         (localOverworld_.mapId == partnerOverworld_.mapId);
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
