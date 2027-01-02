#import <Foundation/Foundation.h>

NS_ASSUME_NONNULL_BEGIN

@interface LegendRomInfoObjC : NSObject
@property (nonatomic, assign) BOOL valid;
@property (nonatomic, copy) NSString *title;
@property (nonatomic, copy) NSString *gameCode;
@property (nonatomic, assign) BOOL isLegendBlack2;
@property (nonatomic, assign) BOOL hasArenaHiPatch;
@property (nonatomic, copy) NSString *errorMessage;
@end

@interface LegendDiscoveredRoomObjC : NSObject
@property (nonatomic, copy) NSString *ip;
@property (nonatomic, assign) uint16_t port;
@property (nonatomic, copy) NSString *platformName;
@property (nonatomic, copy) NSString *trainerName;
@property (nonatomic, copy) NSString *roomCode;
@property (nonatomic, copy) NSString *romGameCode;
@property (nonatomic, assign) uint8_t badgeCount;
@property (nonatomic, assign) uint8_t hostLevelCap;
@property (nonatomic, assign) BOOL levelSyncEnabled;
@property (nonatomic, assign) uint8_t difficultyTier;
@property (nonatomic, assign) BOOL hostInBattle;
@property (nonatomic, assign) uint8_t hostTrainerGender;
@property (nonatomic, assign) uint16_t hostAvatarGraphicId;
@property (nonatomic, assign) uint8_t playerCount;
@property (nonatomic, assign) uint8_t maxPlayers;
@property (nonatomic, assign) uint32_t rttMs;
@end

@interface LegendPartyMonObjC : NSObject
@property (nonatomic, assign) uint16_t species;
@property (nonatomic, assign) uint8_t level;
@property (nonatomic, assign) uint8_t gender;
@property (nonatomic, assign) uint16_t heldItem;
@property (nonatomic, assign) uint8_t ability;
@property (nonatomic, assign) uint8_t nature;
@property (nonatomic, assign) uint16_t currentHp;
@property (nonatomic, assign) uint16_t maxHp;
@property (nonatomic, copy) NSString *nickname;
@property (nonatomic, copy) NSString *otName;
@property (nonatomic, copy) NSArray<NSNumber *> *moves;
@end

@interface LegendCoopHudObjC : NSObject
@property (nonatomic, assign) BOOL connected;
@property (nonatomic, assign) BOOL isHost;
@property (nonatomic, assign) BOOL inCoopBattle;
@property (nonatomic, assign) BOOL standbyHostInBattle;
@property (nonatomic, assign) BOOL aiFailoverActive;
@property (nonatomic, assign) BOOL guestAheadShieldActive;
@property (nonatomic, assign) BOOL battleLevelSyncActive;
@property (nonatomic, assign) BOOL saveStateLocked;
@property (nonatomic, assign) BOOL romHookActive;
@property (nonatomic, assign) BOOL localInOverworld;
@property (nonatomic, assign) BOOL sameMapAsPartner;
@property (nonatomic, assign) BOOL partnerMmdlVisible;
@property (nonatomic, assign) BOOL partnerFollowerVisible;
@property (nonatomic, assign) BOOL autoInviteBattles;
@property (nonatomic, assign) uint8_t difficultyTier;
@property (nonatomic, assign) uint8_t maxPartyPerPlayer;
@property (nonatomic, assign) uint8_t partnerPartyCount;
@property (nonatomic, assign) uint32_t rttMs;
@property (nonatomic, assign) uint16_t localMapId;
@property (nonatomic, assign) uint16_t partnerMapId;
@property (nonatomic, assign) uint16_t localMatrixId;
@property (nonatomic, assign) uint16_t partnerMatrixId;
@property (nonatomic, assign) int16_t localX;
@property (nonatomic, assign) int16_t localY;
@property (nonatomic, assign) int16_t partnerX;
@property (nonatomic, assign) int16_t partnerY;
@property (nonatomic, assign) uint8_t localTrainerGender;
@property (nonatomic, assign) uint16_t localAvatarGraphicId;
@property (nonatomic, assign) uint8_t partnerTrainerGender;
@property (nonatomic, assign) uint16_t partnerAvatarGraphicId;
@property (nonatomic, assign) uint8_t personalLevelCap;
@property (nonatomic, assign) uint8_t hostLevelCap;
@property (nonatomic, assign) uint8_t effectiveBattleCap;
@property (nonatomic, assign) BOOL pendingBattleInvite;
@property (nonatomic, assign) uint8_t pendingBattleKind;
@property (nonatomic, assign) BOOL outgoingBattleInvitePending;
@property (nonatomic, assign) uint8_t outgoingBattleKind;
@property (nonatomic, assign) BOOL nativeBattleLockstepActive;
@property (nonatomic, assign) BOOL nativeBattleIsPvp;

// Joined-World In-Game Partner Interaction & Live Trade
@property (nonatomic, assign) uint8_t pendingInteractKind;
@property (nonatomic, assign) uint8_t outgoingInteractKind;
@property (nonatomic, assign) BOOL tradeSessionActive;
@property (nonatomic, assign) int32_t localTradeSlot;
@property (nonatomic, assign) int32_t partnerTradeSlot;
@property (nonatomic, assign) BOOL localTradeConfirmed;
@property (nonatomic, assign) BOOL partnerTradeConfirmed;
@property (nonatomic, strong, nullable) LegendPartyMonObjC *partnerTradeOffer;
@property (nonatomic, copy) NSString *tradeCompletedNotice;
@property (nonatomic, copy) NSString *lastErrorMessage;

@property (nonatomic, copy) NSString *roomCode;
@property (nonatomic, copy) NSString *partnerName;
@property (nonatomic, copy) NSString *partnerPlatformName;
@end

@interface LegendCoreBridge : NSObject

- (instancetype)init;
- (LegendRomInfoObjC *)inspectRomAtPath:(NSString *)romPath NS_SWIFT_NAME(inspectRom(atPath:));
- (BOOL)loadRomAtPath:(NSString *)romPath savePath:(NSString *)savePath applyInMemoryCoopHook:(BOOL)applyHook NS_SWIFT_NAME(loadRom(atPath:savePath:applyInMemoryCoopHook:));
- (void)unloadRom NS_SWIFT_NAME(unloadRom());
- (BOOL)isRunning NS_SWIFT_NAME(isRunning());

- (void)runFrame NS_SWIFT_NAME(runFrame());
- (const uint32_t *)topScreenPixels NS_SWIFT_NAME(topScreenPixels());
- (const uint32_t *)bottomScreenPixels NS_SWIFT_NAME(bottomScreenPixels());
- (int32_t)readAudioSamples:(int16_t *)outInterleavedStereo maxFrames:(int32_t)maxFrames NS_SWIFT_NAME(readAudioSamples(_:maxFrames:));

- (void)setButtonMask:(uint32_t)mask NS_SWIFT_NAME(setButtonMask(_:));
- (void)touchScreenX:(uint16_t)x y:(uint16_t)y NS_SWIFT_NAME(touchScreenX(_:y:));
- (void)releaseTouch NS_SWIFT_NAME(releaseTouch());
- (void)setFastForwardMultiplier:(NSInteger)multiplier NS_SWIFT_NAME(setFastForwardMultiplier(_:));

- (BOOL)flushBatterySave NS_SWIFT_NAME(flushBatterySave());
- (BOOL)isSaveStateAllowed NS_SWIFT_NAME(isSaveStateAllowed());
- (nullable NSString *)saveStateToPath:(NSString *)path NS_SWIFT_NAME(saveState(toPath:));
- (nullable NSString *)loadStateFromPath:(NSString *)path NS_SWIFT_NAME(loadState(fromPath:));

// Network & Real-Time Co-op (iOS <-> iOS and iOS <-> Android)
- (NSArray<NSString *> *)localIPv4Addresses NS_SWIFT_NAME(localIPv4Addresses());
- (void)setLocalTrainerName:(NSString *)name NS_SWIFT_NAME(setLocalTrainerName(_:));
- (void)setLocalCharacterGender:(uint8_t)gender avatarGraphicId:(uint16_t)avatarGraphicId trainerAvatarClass:(uint8_t)avatarClass NS_SWIFT_NAME(setLocalCharacter(gender:avatarGraphicId:trainerAvatarClass:));
- (BOOL)startHostOnPort:(uint16_t)udpPort roomCode:(NSString *)roomCode enableLevelSync:(BOOL)levelSync enableWildSync:(BOOL)wildSync difficultyTier:(uint8_t)difficultyTier NS_SWIFT_NAME(startHost(onPort:roomCode:enableLevelSync:enableWildSync:difficultyTier:));
- (NSArray<LegendDiscoveredRoomObjC *> *)discoverLanRoomsOnPort:(uint16_t)udpPort timeoutMs:(uint32_t)timeoutMs NS_SWIFT_NAME(discoverLanRooms(onPort:timeoutMs:));
- (BOOL)joinRoomAtIp:(NSString *)ip port:(uint16_t)port guestBadgeMask:(uint8_t)badgeMask guestConfig0:(uint16_t)config0 NS_SWIFT_NAME(joinRoom(atIp:port:guestBadgeMask:guestConfig0:));
- (void)leaveRoom NS_SWIFT_NAME(leaveRoom());

// Joined-World In-Game Interaction (A-button facing partner) & Live 220-Byte Gen 5 Trade
- (BOOL)consumeInGamePartnerInteractTrigger NS_SWIFT_NAME(consumeInGamePartnerInteractTrigger());
- (NSArray<LegendPartyMonObjC *> *)localLiveParty NS_SWIFT_NAME(localLiveParty());
- (NSArray<LegendPartyMonObjC *> *)partnerLiveParty NS_SWIFT_NAME(partnerLiveParty());
- (void)sendInteractRequestKind:(uint8_t)kind NS_SWIFT_NAME(sendInteractRequest(kind:));
- (void)respondToPendingInteract:(BOOL)accept NS_SWIFT_NAME(respondToPendingInteract(_:));
- (void)selectTradeSlot:(int32_t)slotIndex confirmed:(BOOL)confirmed NS_SWIFT_NAME(selectTradeSlot(_:confirmed:));
- (void)cancelActiveTrade NS_SWIFT_NAME(cancelActiveTrade());
- (void)clearTradeCompletedNotice NS_SWIFT_NAME(clearTradeCompletedNotice());

- (void)setAutoInviteBattles:(BOOL)enabled NS_SWIFT_NAME(setAutoInviteBattles(_:));
- (void)sendBattleInviteKind:(uint8_t)battleKind trainerOrSpeciesId:(uint16_t)targetId NS_SWIFT_NAME(sendBattleInvite(kind:trainerOrSpeciesId:));
- (void)acceptPendingBattleInvite NS_SWIFT_NAME(acceptPendingBattleInvite());
- (void)declinePendingBattleInvite NS_SWIFT_NAME(declinePendingBattleInvite());
- (void)soloOverridePendingBattle NS_SWIFT_NAME(soloOverridePendingBattle());
- (void)endCoopBattle NS_SWIFT_NAME(endCoopBattle());
- (LegendCoopHudObjC *)coopHudStatus NS_SWIFT_NAME(coopHudStatus());

@end

NS_ASSUME_NONNULL_END
