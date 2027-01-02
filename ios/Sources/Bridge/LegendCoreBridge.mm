#import "LegendCoreBridge.h"
#include "MelonDSiOSBridge.h"

#include <array>
#include <cstring>
#include <memory>

static NSString *PlatformNameFromKind(legend::PlatformKind kind) {
    switch (kind) {
        case legend::PlatformKind::iOS: return @"iOS";
        case legend::PlatformKind::Android: return @"Android";
        case legend::PlatformKind::Desktop: return @"PC";
        default: return @"Unknown";
    }
}

static LegendPartyMonObjC *PartyMonToObjC(const legend::CoopPartyMonSummary &m) {
    LegendPartyMonObjC *obj = [[LegendPartyMonObjC alloc] init];
    obj.species = m.species;
    obj.level = m.level;
    obj.gender = m.gender;
    obj.heldItem = m.heldItem;
    obj.ability = m.ability;
    obj.nature = m.nature;
    obj.currentHp = m.currentHp;
    obj.maxHp = m.maxHp;
    char nickBuf[25] = {};
    std::memcpy(nickBuf, m.nickname, 24);
    char otBuf[21] = {};
    std::memcpy(otBuf, m.otName, 20);
    obj.nickname = [NSString stringWithUTF8String:nickBuf] ?: @"";
    obj.otName = [NSString stringWithUTF8String:otBuf] ?: @"";
    obj.moves = @[@(m.moves[0]), @(m.moves[1]), @(m.moves[2]), @(m.moves[3])];
    return obj;
}

@implementation LegendRomInfoObjC
@end

@implementation LegendDiscoveredRoomObjC
@end

@implementation LegendPartyMonObjC
@end

@implementation LegendCoopHudObjC
@end

@implementation LegendCoreBridge {
    std::unique_ptr<legend::MelonDSiOSBridge> _bridge;
    std::array<uint8_t, legend::RomConstants::kEventWorkSize> _localEventWorkBuffer;
}

- (instancetype)init {
    self = [super init];
    if (self) {
        _bridge = std::make_unique<legend::MelonDSiOSBridge>(legend::PlatformKind::iOS);
        _localEventWorkBuffer.fill(0);
    }
    return self;
}

- (LegendRomInfoObjC *)inspectRomAtPath:(NSString *)romPath {
    auto info = _bridge->InspectRomFile(romPath.UTF8String);
    LegendRomInfoObjC *out = [[LegendRomInfoObjC alloc] init];
    out.valid = info.valid;
    out.title = [NSString stringWithUTF8String:info.title.c_str()];
    out.gameCode = [NSString stringWithUTF8String:info.gameCode.c_str()];
    out.isLegendBlack2 = info.isLegendBlack2;
    out.hasArenaHiPatch = info.hasArenaHiPatch;
    out.errorMessage = [NSString stringWithUTF8String:info.errorMessage.c_str()];
    return out;
}

- (BOOL)loadRomAtPath:(NSString *)romPath savePath:(NSString *)savePath applyInMemoryCoopHook:(BOOL)applyHook {
    return _bridge->LoadRom(romPath.UTF8String, savePath.UTF8String, applyHook);
}

- (void)unloadRom {
    _bridge->UnloadRom();
}

- (BOOL)isRunning {
    return _bridge->IsRunning();
}

- (void)runFrame {
    _bridge->RunFrame();
}

- (const uint32_t *)topScreenPixels {
    return _bridge->TopScreenBuffer();
}

- (const uint32_t *)bottomScreenPixels {
    return _bridge->BottomScreenBuffer();
}

- (int32_t)readAudioSamples:(int16_t *)outInterleavedStereo maxFrames:(int32_t)maxFrames {
    if (maxFrames <= 0) return 0;
    return static_cast<int32_t>(_bridge->ReadAudioSamples(outInterleavedStereo, static_cast<size_t>(maxFrames)));
}

- (void)setButtonMask:(uint32_t)mask {
    _bridge->SetButtonMask(mask);
}

- (void)touchScreenX:(uint16_t)x y:(uint16_t)y {
    _bridge->TouchScreen(x, y);
}

- (void)releaseTouch {
    _bridge->ReleaseTouch();
}

- (void)setFastForwardMultiplier:(NSInteger)multiplier {
    _bridge->SetFastForwardMultiplier(static_cast<int>(multiplier));
}

- (BOOL)flushBatterySave {
    return _bridge->FlushBatterySave();
}

- (BOOL)isSaveStateAllowed {
    return _bridge->IsSaveStateAllowed();
}

- (nullable NSString *)saveStateToPath:(NSString *)path {
    std::string err;
    if (_bridge->SaveStateToFile(path.UTF8String, err)) {
        return nil;
    }
    return [NSString stringWithUTF8String:err.c_str()];
}

- (nullable NSString *)loadStateFromPath:(NSString *)path {
    std::string err;
    if (_bridge->LoadStateFromFile(path.UTF8String, err)) {
        return nil;
    }
    return [NSString stringWithUTF8String:err.c_str()];
}

- (NSArray<NSString *> *)localIPv4Addresses {
    auto ips = legend::CoopTransportSocket::GetLocalIPv4Addresses();
    NSMutableArray<NSString *> *results = [NSMutableArray arrayWithCapacity:ips.size()];
    for (const auto &ip : ips) {
        [results addObject:[NSString stringWithUTF8String:ip.c_str()]];
    }
    return results;
}

- (void)setLocalTrainerName:(NSString *)name {
    _bridge->Coop().SetLocalTrainerName(name.UTF8String);
}

- (void)setLocalCharacterGender:(uint8_t)gender avatarGraphicId:(uint16_t)avatarGraphicId trainerAvatarClass:(uint8_t)avatarClass {
    _bridge->Coop().SetLocalCharacterProfile(gender, avatarGraphicId, avatarClass);
}

- (BOOL)startHostOnPort:(uint16_t)udpPort roomCode:(NSString *)roomCode enableLevelSync:(BOOL)levelSync enableWildSync:(BOOL)wildSync difficultyTier:(uint8_t)difficultyTier {
    auto tier = static_cast<legend::CoopDifficultyTier>(difficultyTier <= 2 ? difficultyTier : 1);
    return _bridge->Coop().StartHost(udpPort, roomCode.UTF8String, levelSync, wildSync, tier);
}

- (NSArray<LegendDiscoveredRoomObjC *> *)discoverLanRoomsOnPort:(uint16_t)udpPort timeoutMs:(uint32_t)timeoutMs {
    auto found = _bridge->Coop().DiscoverLanRooms(udpPort, timeoutMs);
    NSMutableArray<LegendDiscoveredRoomObjC *> *arr = [NSMutableArray arrayWithCapacity:found.size()];
    for (const auto &r : found) {
        LegendDiscoveredRoomObjC *item = [[LegendDiscoveredRoomObjC alloc] init];
        item.ip = [NSString stringWithUTF8String:r.endpoint.ip.c_str()];
        item.port = r.endpoint.port;
        item.platformName = PlatformNameFromKind(r.platform);
        item.trainerName = [NSString stringWithUTF8String:r.trainerName.c_str()];
        item.roomCode = [NSString stringWithUTF8String:r.roomCode.c_str()];
        item.romGameCode = [NSString stringWithUTF8String:r.romGameCode.c_str()];
        item.badgeCount = r.badgeCount;
        item.hostLevelCap = r.hostLevelCap;
        item.levelSyncEnabled = r.levelSyncEnabled;
        item.difficultyTier = static_cast<uint8_t>(r.difficultyTier);
        item.hostInBattle = r.hostInBattle;
        item.hostTrainerGender = r.hostTrainerGender;
        item.hostAvatarGraphicId = r.hostAvatarGraphicId;
        item.playerCount = r.playerCount;
        item.maxPlayers = r.maxPlayers;
        item.rttMs = r.rttMs;
        [arr addObject:item];
    }
    return arr;
}

- (BOOL)joinRoomAtIp:(NSString *)ip port:(uint16_t)port guestBadgeMask:(uint8_t)badgeMask guestConfig0:(uint16_t)config0 {
    legend::PeerEndpoint ep{ip.UTF8String, port};
    return _bridge->Coop().JoinRoom(ep, _localEventWorkBuffer.data(), badgeMask, config0, false);
}

- (void)leaveRoom {
    _bridge->Coop().LeaveRoom(_localEventWorkBuffer.data());
}

- (BOOL)consumeInGamePartnerInteractTrigger {
    return _bridge->Coop().ConsumeInGamePartnerInteractTrigger();
}

- (NSArray<LegendPartyMonObjC *> *)localLiveParty {
    auto party = _bridge->Coop().GetLocalLiveParty();
    NSMutableArray<LegendPartyMonObjC *> *arr = [NSMutableArray arrayWithCapacity:party.size()];
    for (const auto &m : party) {
        [arr addObject:PartyMonToObjC(m)];
    }
    return arr;
}

- (NSArray<LegendPartyMonObjC *> *)partnerLiveParty {
    auto party = _bridge->Coop().GetPartnerLiveParty();
    NSMutableArray<LegendPartyMonObjC *> *arr = [NSMutableArray arrayWithCapacity:party.size()];
    for (const auto &m : party) {
        [arr addObject:PartyMonToObjC(m)];
    }
    return arr;
}

- (void)sendInteractRequestKind:(uint8_t)kind {
    _bridge->Coop().SendInteractRequest(static_cast<legend::CoopInteractKind>(kind));
}

- (void)respondToPendingInteract:(BOOL)accept {
    _bridge->Coop().RespondToPendingInteract(accept);
}

- (void)selectTradeSlot:(int32_t)slotIndex confirmed:(BOOL)confirmed {
    _bridge->Coop().SelectTradeSlot(slotIndex, confirmed);
}

- (void)cancelActiveTrade {
    _bridge->Coop().CancelActiveTrade();
}

- (void)clearTradeCompletedNotice {
    _bridge->Coop().ClearTradeCompletedNotice();
}

- (void)setAutoInviteBattles:(BOOL)enabled {
    _bridge->Coop().SetAutoInviteBattles(enabled);
}

- (void)sendBattleInviteKind:(uint8_t)battleKind trainerOrSpeciesId:(uint16_t)targetId {
    _bridge->Coop().SendBattleInvite(battleKind, targetId);
}

- (void)acceptPendingBattleInvite {
    _bridge->Coop().AcceptPendingBattleInvite();
}

- (void)declinePendingBattleInvite {
    _bridge->Coop().DeclinePendingBattleInvite();
}

- (void)soloOverridePendingBattle {
    _bridge->Coop().SoloOverridePendingBattle();
}

- (void)endCoopBattle {
    _bridge->Coop().EndCoopBattle();
}

- (LegendCoopHudObjC *)coopHudStatus {
    auto s = _bridge->Coop().GetHudStatus();
    LegendCoopHudObjC *hud = [[LegendCoopHudObjC alloc] init];
    hud.connected = s.connected;
    hud.isHost = s.isHost;
    hud.inCoopBattle = s.inCoopBattle;
    hud.standbyHostInBattle = s.standbyHostInBattle;
    hud.aiFailoverActive = s.aiFailoverActive;
    hud.guestAheadShieldActive = s.guestAheadShieldActive;
    hud.battleLevelSyncActive = s.battleLevelSyncActive;
    hud.saveStateLocked = s.saveStateLocked;
    hud.romHookActive = s.romHookActive;
    hud.localInOverworld = s.localInOverworld;
    hud.sameMapAsPartner = s.sameMapAsPartner;
    hud.partnerMmdlVisible = s.partnerMmdlVisible;
    hud.partnerFollowerVisible = s.partnerFollowerVisible;
    hud.autoInviteBattles = s.autoInviteBattles;
    hud.difficultyTier = static_cast<uint8_t>(s.difficultyTier);
    hud.maxPartyPerPlayer = s.maxPartyPerPlayer;
    hud.partnerPartyCount = s.partnerPartyCount;
    hud.rttMs = s.rttMs;
    hud.localMapId = s.localMapId;
    hud.partnerMapId = s.partnerMapId;
    hud.localMatrixId = s.localMatrixId;
    hud.partnerMatrixId = s.partnerMatrixId;
    hud.localX = s.localX;
    hud.localY = s.localY;
    hud.partnerX = s.partnerX;
    hud.partnerY = s.partnerY;
    hud.localTrainerGender = s.localTrainerGender;
    hud.localAvatarGraphicId = s.localAvatarGraphicId;
    hud.partnerTrainerGender = s.partnerTrainerGender;
    hud.partnerAvatarGraphicId = s.partnerAvatarGraphicId;
    hud.personalLevelCap = s.personalLevelCap;
    hud.hostLevelCap = s.hostLevelCap;
    hud.effectiveBattleCap = s.effectiveBattleCap;
    hud.pendingBattleInvite = s.pendingBattleInvite;
    hud.pendingBattleKind = s.pendingBattleKind;
    hud.outgoingBattleInvitePending = s.outgoingBattleInvitePending;
    hud.outgoingBattleKind = s.outgoingBattleKind;
    hud.nativeBattleLockstepActive = s.nativeBattleLockstepActive;
    hud.nativeBattleIsPvp = s.nativeBattleIsPvp;

    hud.pendingInteractKind = s.pendingInteractKind;
    hud.outgoingInteractKind = s.outgoingInteractKind;
    hud.tradeSessionActive = s.tradeSessionActive;
    hud.localTradeSlot = s.localTradeSlot;
    hud.partnerTradeSlot = s.partnerTradeSlot;
    hud.localTradeConfirmed = s.localTradeConfirmed;
    hud.partnerTradeConfirmed = s.partnerTradeConfirmed;
    if (s.partnerTradeSlot >= 0 && s.partnerTradeOffer.species > 0) {
        hud.partnerTradeOffer = PartyMonToObjC(s.partnerTradeOffer);
    } else {
        hud.partnerTradeOffer = nil;
    }
    hud.tradeCompletedNotice = [NSString stringWithUTF8String:s.tradeCompletedNotice.c_str()] ?: @"";
    hud.lastErrorMessage = [NSString stringWithUTF8String:s.lastErrorMessage.c_str()] ?: @"";

    hud.roomCode = [NSString stringWithUTF8String:s.roomCode.c_str()] ?: @"";
    hud.partnerName = [NSString stringWithUTF8String:s.partnerName.c_str()] ?: @"";
    hud.partnerPlatformName = PlatformNameFromKind(s.partnerPlatform);
    return hud;
}

@end
