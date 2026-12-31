#include "CoopMemoryBridge.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <thread>

namespace legend {

CoopMemoryBridge::CoopMemoryBridge(PlatformKind localPlatform)
    : localPlatform_(localPlatform) {
    hostEventWorkCache_.fill(0);
    incomingWorldSnapshot_.fill(0);
}

CoopMemoryBridge::~CoopMemoryBridge() {
    socket_.Close();
}

void CoopMemoryBridge::AttachMainRam(uint8_t* mainRam, size_t ramSize) {
    std::lock_guard<std::mutex> lock(mutex_);
    mainRam_ = mainRam;
    mainRamSize_ = ramSize;
}

void CoopMemoryBridge::SetRomIdentity(const std::string& gameCode, const std::array<uint8_t, 8>& sha256Prefix) {
    std::lock_guard<std::mutex> lock(mutex_);
    romGameCode_ = gameCode;
    romShaPrefix_ = sha256Prefix;
}

void CoopMemoryBridge::SetLocalTrainerName(const std::string& name) {
    std::lock_guard<std::mutex> lock(mutex_);
    localTrainerName_ = name.empty() ? "Trainer" : name.substr(0, 19);
}

bool CoopMemoryBridge::StartHost(uint16_t udpPort, const std::string& roomCode, bool enableLevelSync, bool enableWildSync) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!socket_.Open(udpPort, true)) {
        return false;
    }
    isHost_ = true;
    connected_ = false;
    levelSyncEnabled_ = enableLevelSync;
    wildSyncEnabled_ = enableWildSync;
    roomCode_ = roomCode.substr(0, 6);
    sessionId_ = static_cast<uint32_t>(
        std::chrono::steady_clock::now().time_since_epoch().count() & 0x7FFFFFFFu
    ) | 1u;
    nextSeq_ = 1;
    lastAckedSeq_ = 0;
    inCoopBattle_ = false;
    pendingBattleInvite_ = false;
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
    // Also probe localhost for single-device / simulator verification
    probe.SendTo(PeerEndpoint{"127.0.0.1", udpPort}, req.data(), req.size());

    uint8_t buf[1024];
    while (true) {
        const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - start
        ).count();
        if (elapsed >= static_cast<long long>(timeoutMs)) {
            break;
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
                room.playerCount = rep.playerCount;
                room.maxPlayers = rep.maxPlayers;
                room.roomCode = std::string(rep.roomCode, strnlen(rep.roomCode, sizeof(rep.roomCode)));
                room.trainerName = std::string(rep.hostTrainerName, strnlen(rep.hostTrainerName, sizeof(rep.hostTrainerName)));
                room.romGameCode = std::string(rep.romGameCode, 4);
                room.rttMs = static_cast<uint32_t>(elapsed);
                rooms.push_back(room);
            }
        } else {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
    }
    return rooms;
}

bool CoopMemoryBridge::JoinRoom(
    const PeerEndpoint& hostEndpoint,
    const uint8_t* guestEventWork,
    uint8_t guestBadgeMask,
    uint16_t guestConfig0
) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!socket_.Open(0, true)) {
        return false;
    }
    isHost_ = false;
    connected_ = false;
    peerEndpoint_ = hostEndpoint;
    localBadgeMask_ = guestBadgeMask;
    localConfig0_ = guestConfig0;
    receivedSnapshotBytes_ = 0;
    incomingWorldSnapshot_.fill(0);
    if (guestEventWork) {
        std::memcpy(hostEventWorkCache_.data(), guestEventWork, RomConstants::kEventWorkSize);
    }

    const auto personalCap = ShadowWorldManager::EvaluateLevelCap(guestConfig0, guestBadgeMask, guestEventWork);
    HelloPayload hello{};
    hello.platform = static_cast<uint8_t>(localPlatform_);
    hello.badgeMask = guestBadgeMask;
    hello.config0 = guestConfig0;
    hello.personalLevelCap = personalCap.levelCap;
    std::memcpy(hello.romGameCode, romGameCode_.data(), std::min<size_t>(4, romGameCode_.size()));
    std::memcpy(hello.romSha256Prefix, romShaPrefix_.data(), sizeof(hello.romSha256Prefix));
    std::strncpy(hello.trainerName, localTrainerName_.c_str(), sizeof(hello.trainerName) - 1);

    const auto pkt = EncodePacket(
        CoopPacketType::Hello,
        0,
        nextSeq_++,
        0,
        kFlagReliable,
        &hello,
        sizeof(hello)
    );
    return socket_.SendTo(peerEndpoint_, pkt.data(), pkt.size());
}

GuestMergeStats CoopMemoryBridge::LeaveRoom(uint8_t* outGuestPersonalEventWork) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (connected_ && socket_.IsOpen()) {
        const auto bye = EncodePacket(CoopPacketType::Goodbye, sessionId_, nextSeq_++, lastAckedSeq_, kFlagNone, nullptr, 0);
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
    connected_ = false;
    isHost_ = false;
    inCoopBattle_ = false;
    pendingBattleInvite_ = false;
    return stats;
}

void CoopMemoryBridge::OnVBlankFrame(uint32_t frameCounter) {
    std::lock_guard<std::mutex> lock(mutex_);
    PumpNetworkReceive(frameCounter);
    ServiceLbc1Mailbox(frameCounter);
    ServiceDsr1LegacyMailbox(frameCounter);

    // Send 30 Hz Overworld state updates (every 2 VBlank frames at 60 FPS) without blocking frame rendering
    if (connected_ && (frameCounter % 2 == 0)) {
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

    // Periodic 1 Hz Ping for live RTT telemetry
    if (connected_ && (frameCounter % 60 == 0)) {
        lastPingSentFrame_ = frameCounter;
        const auto ping = EncodePacket(
            CoopPacketType::Ping,
            sessionId_,
            nextSeq_++,
            lastAckedSeq_,
            kFlagNone,
            &frameCounter,
            sizeof(frameCounter)
        );
        socket_.SendTo(peerEndpoint_, ping.data(), ping.size());
    }
}

void CoopMemoryBridge::ServiceLbc1Mailbox(uint32_t frameCounter) {
    if (!mainRam_ || mainRamSize_ < RomConstants::kMainRamSize4MB) {
        return;
    }

    CoopRamMailbox box{};
    if (!ReadRamBytes(RomConstants::kCoopMailboxRamAddr, &box, sizeof(box))) {
        return;
    }

    // Initialize LBC1 arena header if empty
    if (box.magic != RomConstants::kCoopMagic) {
        std::memset(&box, 0, sizeof(box));
        box.magic = RomConstants::kCoopMagic;
        box.protocolVersion = 1;
    }

    box.hostHeartbeatFrame = frameCounter;
    box.flags =
        (connected_ ? 1u : 0u) |
        (isHost_ ? 2u : 0u) |
        (levelSyncEnabled_ ? 4u : 0u) |
        (inCoopBattle_ ? 8u : 0u);

    // Read local player telemetry if ARM9 hook is active
    if (box.romHeartbeatFrame != 0) {
        localOverworld_.mapId = box.localMapId;
        localOverworld_.x = box.localX;
        localOverworld_.y = box.localY;
        localOverworld_.z = box.localZ;
        localOverworld_.dir = box.localDir;
        localOverworld_.moveAnim = box.localMoveAnim;
        localOverworld_.movementMode = box.localMovementMode;
        localOverworld_.leadSpecies = box.localLeadSpecies;
        localBadgeMask_ = box.localBadgeMask;
        localConfig0_ = box.localConfig0;

        if (isHost_ && box.eventWorkPtr >= RomConstants::kMainRamBase) {
            ReadRamBytes(box.eventWorkPtr, hostEventWorkCache_.data(), RomConstants::kEventWorkSize);
        } else if (!isHost_ && shadowWorld_.IsGuestSessionActive() && box.eventWorkPtr >= RomConstants::kMainRamBase) {
            WriteRamBytes(box.eventWorkPtr, shadowWorld_.ActiveRamEventWork().data(), RomConstants::kEventWorkSize);
        }
    }

    // Write remote partner Overworld Actor state for zero-lag 60 FPS local rendering
    box.partnerPresent = connected_ ? 1 : 0;
    box.partnerMapId = partnerOverworld_.mapId;
    box.partnerX = partnerOverworld_.x;
    box.partnerY = partnerOverworld_.y;
    box.partnerZ = partnerOverworld_.z;
    box.partnerDir = partnerOverworld_.dir;
    box.partnerMoveAnim = partnerOverworld_.moveAnim;
    box.partnerMovementMode = partnerOverworld_.movementMode;
    box.partnerLeadSpecies = partnerOverworld_.leadSpecies;
    box.partnerBadgeCount = partnerOverworld_.badgeCount;
    box.partnerLevelCap = partnerOverworld_.personalLevelCap;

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

    // Enforce Level Cap & Battle Sync Cap into RAM mailbox
    box.effectiveLevelCap = shadowWorld_.IsGuestSessionActive()
        ? shadowWorld_.EffectiveExpLevelCap()
        : ShadowWorldManager::EvaluateLevelCap(localConfig0_, localBadgeMask_, hostEventWorkCache_.data()).levelCap;
    box.battleLevelSyncCap = shadowWorld_.IsGuestSessionActive()
        ? shadowWorld_.EffectiveBattleSyncCap()
        : 0;
    box.ballThrowOwner = currentTurnBallOwner_;

    WriteRamBytes(RomConstants::kCoopMailboxRamAddr, &box, sizeof(box));
}

void CoopMemoryBridge::ServiceDsr1LegacyMailbox(uint32_t frameCounter) {
    if (!mainRam_ || (frameCounter % 2 != 0)) {
        return;
    }
    // Check known DSR1 magic addresses from PokemonLegendBlack2-Android.apk
    bool foundActive = false;
    for (uint32_t magicAddr : RomConstants::kDsr1KnownMagicAddrs) {
        if (ReadRam32(magicAddr) == RomConstants::kDsr1Magic) {
            foundActive = true;
            WriteRam32(magicAddr + 4, frameCounter); // heartbeat
            break;
        }
    }
    dsr1OnlineActive_ = foundActive;
}

void CoopMemoryBridge::PumpNetworkReceive(uint32_t /*frameCounter*/) {
    if (!socket_.IsOpen()) {
        return;
    }
    uint8_t raw[2048];
    for (int i = 0; i < 32; ++i) {
        PeerEndpoint sender{};
        int n = socket_.RecvFrom(raw, sizeof(raw), sender);
        if (n <= 0) {
            break;
        }
        PacketHeader hdr{};
        std::vector<uint8_t> payload;
        if (DecodePacket(raw, static_cast<size_t>(n), hdr, payload)) {
            HandlePacket(sender, hdr, payload);
        }
    }
}

void CoopMemoryBridge::HandlePacket(
    const PeerEndpoint& sender,
    const PacketHeader& hdr,
    const std::vector<uint8_t>& payload
) {
    const auto type = static_cast<CoopPacketType>(hdr.type);
    if (hdr.seq > lastAckedSeq_) {
        lastAckedSeq_ = hdr.seq;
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
            std::strncpy(rep.roomCode, roomCode_.c_str(), sizeof(rep.roomCode) - 1);
            std::strncpy(rep.hostTrainerName, localTrainerName_.c_str(), sizeof(rep.hostTrainerName) - 1);
            std::memcpy(rep.romGameCode, romGameCode_.data(), std::min<size_t>(4, romGameCode_.size()));

            const auto pkt = EncodePacket(CoopPacketType::DiscoverReply, sessionId_, nextSeq_++, hdr.seq, kFlagNone, &rep, sizeof(rep));
            socket_.SendTo(sender, pkt.data(), pkt.size());
            break;
        }

        case CoopPacketType::Hello: {
            if (!isHost_ || payload.size() != sizeof(HelloPayload)) return;
            HelloPayload hello{};
            std::memcpy(&hello, payload.data(), sizeof(hello));

            const bool romMatches = std::memcmp(hello.romGameCode, romGameCode_.data(), 4) == 0;
            const auto hostCap = ShadowWorldManager::EvaluateLevelCap(localConfig0_, localBadgeMask_, hostEventWorkCache_.data());

            WelcomePayload welcome{};
            welcome.accepted = (romMatches && !connected_) ? 1 : 0;
            welcome.rejectReason = !romMatches ? 1 : (connected_ ? 2 : 0);
            welcome.hostBadgeMask = localBadgeMask_;
            welcome.hostLevelCap = hostCap.levelCap;
            welcome.hostConfig0 = localConfig0_;
            welcome.levelSyncEnabled = levelSyncEnabled_ ? 1 : 0;
            welcome.wildSyncEnabled = wildSyncEnabled_ ? 1 : 0;
            welcome.initialWorldLcgSeed = worldLcgSeed_;
            std::strncpy(welcome.hostTrainerName, localTrainerName_.c_str(), sizeof(welcome.hostTrainerName) - 1);

            const auto pkt = EncodePacket(CoopPacketType::Welcome, sessionId_, nextSeq_++, hdr.seq, kFlagReliable, &welcome, sizeof(welcome));
            socket_.SendTo(sender, pkt.data(), pkt.size());

            if (welcome.accepted) {
                connected_ = true;
                peerEndpoint_ = sender;
                partnerPlatform_ = static_cast<PlatformKind>(hello.platform);
                partnerName_ = std::string(hello.trainerName, strnlen(hello.trainerName, sizeof(hello.trainerName)));
                partnerOverworld_.badgeCount = ShadowWorldManager::CountBadges(hello.badgeMask);
                partnerOverworld_.personalLevelCap = hello.personalLevelCap;
                SendWorldSnapshotToPeer(sender);
            }
            break;
        }

        case CoopPacketType::Welcome: {
            if (isHost_ || payload.size() != sizeof(WelcomePayload)) return;
            WelcomePayload w{};
            std::memcpy(&w, payload.data(), sizeof(w));
            if (!w.accepted) return;

            connected_ = true;
            sessionId_ = hdr.sessionId;
            levelSyncEnabled_ = w.levelSyncEnabled != 0;
            wildSyncEnabled_ = w.wildSyncEnabled != 0;
            worldLcgSeed_ = w.initialWorldLcgSeed;
            partnerName_ = std::string(w.hostTrainerName, strnlen(w.hostTrainerName, sizeof(w.hostTrainerName)));

            // Initialize Shadow World immediately with Host cap metadata (full EventWork snapshot follows in chunks)
            shadowWorld_.BeginGuestSession(
                hostEventWorkCache_.data(),
                localBadgeMask_,
                localConfig0_,
                hostEventWorkCache_.data(),
                w.hostBadgeMask,
                w.hostConfig0,
                levelSyncEnabled_
            );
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
                uint32_t echoedFrame = 0;
                std::memcpy(&echoedFrame, payload.data(), sizeof(uint32_t));
                if (echoedFrame <= lastPingSentFrame_ + 60) {
                    rttMs_ = 16; // bounded sub-frame update; real wall clock updated on UI layer
                }
            }
            break;
        }

        case CoopPacketType::OverworldState: {
            if (payload.size() == sizeof(OverworldStatePayload)) {
                std::memcpy(&partnerOverworld_, payload.data(), sizeof(partnerOverworld_));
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

        case CoopPacketType::BattleInvite: {
            if (payload.size() == sizeof(BattleInvitePayload)) {
                std::memcpy(&lastBattleInvite_, payload.data(), sizeof(lastBattleInvite_));
                pendingBattleInvite_ = true;
            }
            break;
        }

        case CoopPacketType::BattleJoin: {
            inCoopBattle_ = true;
            pendingBattleInvite_ = false;
            battleTurnNumber_ = 1;
            currentTurnBallOwner_ = 0;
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
            pendingBattleInvite_ = false;
            currentTurnBallOwner_ = 0;
            break;
        }

        case CoopPacketType::Goodbye: {
            connected_ = false;
            inCoopBattle_ = false;
            pendingBattleInvite_ = false;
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
        const auto pkt = EncodePacket(CoopPacketType::WorldSnapshotChunk, sessionId_, nextSeq_++, lastAckedSeq_, kFlagReliable, &chunk, sizeof(chunk));
        socket_.SendTo(dest, pkt.data(), pkt.size());
    }
}

void CoopMemoryBridge::SendBattleInvite(uint8_t battleKind, uint16_t trainerOrSpeciesId) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!connected_) return;
    BattleInvitePayload inv{};
    inv.battleKind = battleKind;
    inv.effectiveLevelCap = shadowWorld_.IsGuestSessionActive() ? shadowWorld_.EffectiveBattleSyncCap() : 0;
    inv.mapId = localOverworld_.mapId;
    inv.trainerOrSpeciesId = trainerOrSpeciesId;
    inv.initialBattleSeed = StepGen5Lcg(worldLcgSeed_);
    lastBattleInvite_ = inv;
    inCoopBattle_ = true;
    battleTurnNumber_ = 1;
    currentTurnBallOwner_ = 0;

    const auto pkt = EncodePacket(CoopPacketType::BattleInvite, sessionId_, nextSeq_++, lastAckedSeq_, kFlagReliable, &inv, sizeof(inv));
    socket_.SendTo(peerEndpoint_, pkt.data(), pkt.size());
}

void CoopMemoryBridge::AcceptPendingBattleInvite() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!connected_ || !pendingBattleInvite_) return;
    pendingBattleInvite_ = false;
    inCoopBattle_ = true;
    battleTurnNumber_ = 1;
    currentTurnBallOwner_ = 0;

    const auto pkt = EncodePacket(CoopPacketType::BattleJoin, sessionId_, nextSeq_++, lastAckedSeq_, kFlagReliable, &lastBattleInvite_, sizeof(lastBattleInvite_));
    socket_.SendTo(peerEndpoint_, pkt.data(), pkt.size());
}

void CoopMemoryBridge::SubmitBattleTurnAction(uint8_t actionType, uint16_t moveOrItemId, uint8_t targetSlot) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!connected_ || !inCoopBattle_) return;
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

    const auto pkt = EncodePacket(CoopPacketType::BattleTurnLockstep, sessionId_, nextSeq_++, lastAckedSeq_, kFlagReliable, &turn, sizeof(turn));
    socket_.SendTo(peerEndpoint_, pkt.data(), pkt.size());
}

void CoopMemoryBridge::EndCoopBattle() {
    std::lock_guard<std::mutex> lock(mutex_);
    inCoopBattle_ = false;
    pendingBattleInvite_ = false;
    currentTurnBallOwner_ = 0;
    if (connected_) {
        const auto pkt = EncodePacket(CoopPacketType::BattleEnd, sessionId_, nextSeq_++, lastAckedSeq_, kFlagReliable, nullptr, 0);
        socket_.SendTo(peerEndpoint_, pkt.data(), pkt.size());
    }
}

void CoopMemoryBridge::BroadcastEventDelta(const EventDelta& delta) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!connected_) return;
    EventDeltaPayload p{};
    p.kind = static_cast<uint8_t>(delta.kind);
    p.id = delta.id;
    p.value = delta.value;
    const auto pkt = EncodePacket(CoopPacketType::EventWorkDelta, sessionId_, nextSeq_++, lastAckedSeq_, kFlagReliable, &p, sizeof(p));
    socket_.SendTo(peerEndpoint_, pkt.data(), pkt.size());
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

    const auto pkt = EncodePacket(CoopPacketType::WildSpawnSync, sessionId_, nextSeq_++, lastAckedSeq_, kFlagReliable, &activeWildSync_, sizeof(activeWildSync_));
    socket_.SendTo(peerEndpoint_, pkt.data(), pkt.size());
}

bool CoopMemoryBridge::IsSaveStateAllowed() const {
    std::lock_guard<std::mutex> lock(mutex_);
    // Matches Android's rule: "Hãy thoát phiên online để dùng trạng thái lưu."
    return !connected_ && !isHost_ && !dsr1OnlineActive_;
}

CoopHudStatus CoopMemoryBridge::GetHudStatus() const {
    std::lock_guard<std::mutex> lock(mutex_);
    CoopHudStatus s{};
    s.connected = connected_;
    s.isHost = isHost_;
    s.inCoopBattle = inCoopBattle_;
    s.guestAheadShieldActive = shadowWorld_.IsGuestSessionActive() && shadowWorld_.IsGuestAheadOfHost();
    s.effectiveBattleCap = shadowWorld_.EffectiveBattleSyncCap();
    s.battleLevelSyncActive = s.effectiveBattleCap > 0;
    s.saveStateLocked = connected_ || isHost_ || dsr1OnlineActive_;
    s.rttMs = rttMs_;
    s.localMapId = localOverworld_.mapId;
    s.partnerMapId = partnerOverworld_.mapId;
    s.partnerX = partnerOverworld_.x;
    s.partnerY = partnerOverworld_.y;
    s.personalLevelCap = shadowWorld_.IsGuestSessionActive()
        ? shadowWorld_.PersonalCap().levelCap
        : ShadowWorldManager::EvaluateLevelCap(localConfig0_, localBadgeMask_, hostEventWorkCache_.data()).levelCap;
    s.hostLevelCap = shadowWorld_.IsGuestSessionActive()
        ? shadowWorld_.HostCap().levelCap
        : s.personalLevelCap;
    s.pendingBattleInvite = pendingBattleInvite_;
    s.pendingBattleKind = lastBattleInvite_.battleKind;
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
