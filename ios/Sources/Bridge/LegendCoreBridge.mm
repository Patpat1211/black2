#import "LegendCoreBridge.h"
#include "MelonDSiOSBridge.h"

#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <array>
#include <memory>

static NSString *PlatformNameFromKind(legend::PlatformKind kind) {
    switch (kind) {
        case legend::PlatformKind::iOS: return @"iOS";
        case legend::PlatformKind::Android: return @"Android";
        case legend::PlatformKind::Desktop: return @"PC";
        default: return @"Unknown";
    }
}

@implementation LegendRomInfoObjC
@end

@implementation LegendDiscoveredRoomObjC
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
    NSMutableArray<NSString *> *results = [NSMutableArray array];
    struct ifaddrs *interfaces = nullptr;
    if (getifaddrs(&interfaces) == 0 && interfaces != nullptr) {
        for (struct ifaddrs *ifa = interfaces; ifa != nullptr; ifa = ifa->ifa_next) {
            if (!ifa->ifa_addr || ifa->ifa_addr->sa_family != AF_INET) continue;
            if ((ifa->ifa_flags & IFF_UP) == 0 || (ifa->ifa_flags & IFF_LOOPBACK) != 0) continue;
            NSString *ifName = [NSString stringWithUTF8String:ifa->ifa_name];
            if (![ifName hasPrefix:@"en"] && ![ifName hasPrefix:@"bridge"]) continue;
            char addrBuf[INET_ADDRSTRLEN] = {};
            const auto *sin = reinterpret_cast<const struct sockaddr_in *>(ifa->ifa_addr);
            if (inet_ntop(AF_INET, &sin->sin_addr, addrBuf, sizeof(addrBuf)) != nullptr) {
                NSString *ip = [NSString stringWithUTF8String:addrBuf];
                if (![results containsObject:ip]) {
                    [results addObject:ip];
                }
            }
        }
        freeifaddrs(interfaces);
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

- (void)sendBattleInviteKind:(uint8_t)battleKind trainerOrSpeciesId:(uint16_t)targetId {
    _bridge->Coop().SendBattleInvite(battleKind, targetId);
}

- (void)acceptPendingBattleInvite {
    _bridge->Coop().AcceptPendingBattleInvite();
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
    hud.difficultyTier = static_cast<uint8_t>(s.difficultyTier);
    hud.maxPartyPerPlayer = s.maxPartyPerPlayer;
    hud.partnerPartyCount = s.partnerPartyCount;
    hud.rttMs = s.rttMs;
    hud.localMapId = s.localMapId;
    hud.partnerMapId = s.partnerMapId;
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
    hud.roomCode = [NSString stringWithUTF8String:s.roomCode.c_str()];
    hud.partnerName = [NSString stringWithUTF8String:s.partnerName.c_str()];
    hud.partnerPlatformName = PlatformNameFromKind(s.partnerPlatform);
    return hud;
}

@end
