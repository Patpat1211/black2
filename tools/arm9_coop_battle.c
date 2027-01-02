// ARM9 Thumb Native Gen 5 Battle Lockstep, Multi-Seat (2P -> 3P/4P) Launcher & Following Pokemon Sync
// Loaded into zero-ref MainRAM 0x02002800..0x02002FFF (2048 bytes, PU region 1 RWX) by CoopMemoryBridge.
// Entry vector table at 0x02002800 (+0x00, +0x04, +0x08, +0x0C, +0x10):
//   +0x00 -> coop_event_battle_main_wrap (intercepts Wild, NPC, Gym, Story, E4 battles!)
//   +0x04 -> coop_overworld_ext_tick     (called every Overworld frame: syncs Following Pokemon 0x00FE/0x00ED + launches remote Co-op/PvP!)
//   +0x08 -> coop_btl_seed_hook          (syncs exact 24-byte BattleRandomContext!)
//   +0x0C -> coop_adapter_return_hook    (4-seat lockstep for Move/Switch/Bag/Ball/Run/ForcedSwitch + per-seat AI failover!)
//   +0x10 -> coop_pvp_client1_create     (makes Guest client[1] human-controlled in 1v1 PvP!)

#include <stdint.h>

#define COOP_MAILBOX_ADDR          0x02003800u
#define COOP_FOLLOWER_SCRATCH_ADDR 0x02003480u
#define COOP_RX_ACTION_COPY_ADDR   0x02002F80u

// Permanent ARM9 constructors & event system (verified in Pokemon.Legend.Black.2.Beta.4.0.2.nds)
#define ARM9_GAMESYS_SET_EVENT     0x02016AECu
#define ARM9_BTL_SETUP_CREATE      0x02017C60u
#define ARM9_BTL_SETUP_DELETE      0x02017C84u
#define ARM9_TRAINER_DATA_CREATE   0x02017E04u
#define ARM9_BTL_SETUP_INIT_COMMON 0x02017F38u
#define ARM9_POKE_PARTY_CREATE     0x0201FD00u
#define ARM9_INIT_RANDOM_CTX       0x02044098u

// OV[12] Field Common MMdl & battle launcher (always resident in Overworld)
#define OV12_ADD_MMDL_ADDR         0x02166874u
#define OV12_DEL_MMDL_ADDR         0x02166940u
#define OV12_SET_DRAW_STATUS_ADDR  0x021670F4u
#define OV12_SET_FOLLOWER_BIT_ADDR 0x02167670u
#define OV12_SET_POS_ADDR          0x02167BCCu
#define OV12_EVENT_BATTLE_CUSTOM   0x02168924u
#define OV12_EVENT_BATTLE_MAIN     0x02168BACu

// OV[167] BattleServer / BattleClient / BattleAdapter
#define OV167_BTL_CLIENT_CREATE    0x021B1674u
#define OV167_ADAPTER_RETURN_DATA  0x021D4C38u

#define LOCAL_FOLLOWER_OBJ_ID      0x00DFu
#define PARTNER_FOLLOWER_OBJ_ID    0x00EDu

typedef struct {
    uint16_t seq;
    uint16_t cmd;
    uint16_t size;
    uint16_t pad;
    uint8_t  data[32];
} CoopBattleActionSlot;

typedef struct {
    uint32_t writeIdx;
    uint32_t readIdx;
    uint16_t lastSeq;
    uint16_t expectedSeq;
    CoopBattleActionSlot slots[4];
} CoopBattleSeatRx;

typedef struct {
    uint16_t objId;      // +0x00
    uint16_t objCode;    // +0x02
    uint16_t moveCode;   // +0x04
    uint16_t eventType;  // +0x06
    uint16_t eventFlag;  // +0x08
    uint16_t scriptId;   // +0x0A
    uint16_t dir;        // +0x0C
    uint16_t param0;     // +0x0E
    uint16_t param1;     // +0x10
    uint16_t param2;     // +0x12
    uint16_t moveLimX;   // +0x14
    uint16_t moveLimZ;   // +0x16
    uint32_t pad18;      // +0x18
    uint16_t gx;         // +0x1C
    uint16_t gz;         // +0x1E
    int32_t  gyFx;       // +0x20
} MMdlHeader;

typedef struct {
    int32_t x;
    int32_t y;
    int32_t z;
} VecFx32;

typedef struct {
    VecFx32 vec;
    MMdlHeader hdr;
} FollowerScratch;

typedef struct {
    uint32_t magic;                  // +0x00
    uint32_t protocolVersion;        // +0x04
    uint32_t hostHeartbeatFrame;     // +0x08
    uint32_t romHeartbeatFrame;      // +0x0C
    uint32_t flags;                  // +0x10
    uint8_t  pad14[0x40];            // +0x14..+0x53
    uint8_t  partnerPresent;         // +0x54
    uint8_t  pad55[0x34];            // +0x55..+0x88
    uint8_t  battleAiFailoverActive; // +0x89
    uint8_t  pad8A[0x2D];            // +0x8A..+0xB6
    uint8_t  enemyDoubleAiFlags;     // +0xB7
    uint16_t localMatrixId;          // +0xB8
    uint16_t partnerMatrixId;        // +0xBA
    uint32_t reservedBC;             // +0xBC

    // Native Battle Lockstep & Multi-Battle / PvP Control Block (+0xC0..+0x16F)
    uint8_t  battleLockstepActive;   // +0xC0
    uint8_t  battleLockstepMode;     // +0xC1
    uint8_t  localBattleClientId;    // +0xC2
    uint8_t  partnerBattleClientId;  // +0xC3
    uint8_t  battleHookState;        // +0xC4: 0=idle, 1=wait_partner, 2=alloc_partner, 3=solo, 4=fill_partner, 5=launch_coop, 6=in_battle
    uint8_t  remoteBattleLaunchReq;  // +0xC5: 0=idle, 1=alloc_setup, 2=fill_parties, 3=start_event, 4=abort_free
    uint8_t  launchCompetitor;       // +0xC6
    uint8_t  launchRule;             // +0xC7
    uint8_t  launchMultiMode;        // +0xC8
    uint8_t  launchMyClientId;       // +0xC9
    uint8_t  launchPartyMask;        // +0xCA
    uint8_t  launchTrainerMask;      // +0xCB
    uint16_t launchBgmId;            // +0xCC
    uint16_t launchWinBgmId;         // +0xCE
    uint32_t capturedBtlSetupPtr;    // +0xD0
    uint32_t allocBtlSetupPtr;       // +0xD4
    uint32_t allocPartyPtr[4];       // +0xD8..+0xE7
    uint32_t allocTrainerPtr[4];     // +0xE8..+0xF7
    uint8_t  launchFieldSit[16];     // +0xF8..+0x107
    uint32_t battlePrngSeed[6];      // +0x108..+0x11F
    uint16_t txActionSeq;            // +0x120
    uint16_t txActionCmd;            // +0x122
    uint16_t txActionSize;           // +0x124
    uint16_t rxActionSeq;            // +0x126
    uint16_t expectedRxActionSeq;    // +0x128
    uint16_t rxActionSize;           // +0x12A
    uint8_t  txActionBuf[32];        // +0x12C..+0x14B
    uint8_t  rxActionBuf[32];        // +0x14C..+0x16B
    uint16_t battleEndedSeq;         // +0x16C
    uint8_t  launchNoExp;            // +0x16E
    uint8_t  autoInviteBattles;      // +0x16F

    // Lossless 8-slot TX Ring + 4-Seat RX Rings (+0x170..+0x56F)
    uint32_t txRingWriteIdx;         // +0x170
    uint32_t txRingReadIdx;          // +0x174
    uint32_t reserved178;            // +0x178
    uint32_t reserved17C;            // +0x17C
    CoopBattleActionSlot txRing[8];  // +0x180..+0x2BF
    CoopBattleSeatRx rxSeats[4];     // +0x2C0..+0x56F

    // Multi-Seat Lockstep & Launch Control Flags (+0x570..+0x57F)
    uint8_t  remoteClientMask;       // +0x570
    uint8_t  remoteAiFailoverMask;   // +0x571
    uint8_t  launchIsPvp;            // +0x572
    uint8_t  reserved573;            // +0x573
    uint32_t reserved574[3];         // +0x574..+0x57F

    // Following Pokemon Sync Block (+0x580..+0x5AF)
    uint8_t  localFollowerPresent;     // +0x580
    uint8_t  localFollowerDir;         // +0x581
    uint16_t localFollowerObjCode;     // +0x582
    uint16_t localFollowerParam0;      // +0x584
    uint16_t localFollowerDrawStatus;  // +0x586
    int32_t  localFollowerFxX;         // +0x588
    int32_t  localFollowerFxY;         // +0x58C
    int32_t  localFollowerFxZ;         // +0x590
    uint32_t localFollowerMmdlPtr;     // +0x594

    uint8_t  partnerFollowerPresent;    // +0x598
    uint8_t  partnerFollowerDir;        // +0x599
    uint16_t partnerFollowerObjCode;    // +0x59A
    uint16_t partnerFollowerParam0;     // +0x59C
    uint16_t partnerFollowerDrawStatus; // +0x59E
    int32_t  partnerFollowerFxX;        // +0x5A0
    int32_t  partnerFollowerFxY;        // +0x5A4
    int32_t  partnerFollowerFxZ;        // +0x5A8
    uint32_t partnerFollowerMmdlPtr;    // +0x5AC
} CoopBattleMailbox;

typedef int      (*EventBattleMainFn)(uint32_t ev, uint32_t* seq, uint32_t wk);
typedef uint32_t (*BtlSetupCreateFn)(uint32_t heapId);
typedef void     (*BtlSetupDeleteFn)(uint32_t btlSetup);
typedef void     (*BtlSetupInitCommonFn)(uint32_t btlSetup, uint32_t gameData, const void* fieldSit);
typedef uint32_t (*PokePartyCreateFn)(uint32_t heapId);
typedef uint32_t (*TrainerDataCreateFn)(uint32_t heapId);
typedef uint32_t (*EventBattleCustomFn)(uint32_t gSys, uint32_t fSys, uint32_t btlSetup);
typedef void     (*GameSysSetEventFn)(uint32_t gSys, uint32_t ev);
typedef void     (*InitRandCtxFn)(uint32_t* randCtx);
typedef int      (*AdapterReturnFn)(uint32_t adapter, const void* dataPtr, uint32_t dataSize);
typedef uint32_t (*AddMmdlFn)(uint32_t mmdlSys, const MMdlHeader* hdr, uint16_t zoneId);
typedef void     (*DelMmdlFn)(uint32_t mmdl);
typedef void     (*SetPosFn)(uint32_t mmdl, const VecFx32* vec, uint16_t dir);
typedef void     (*SetDrawStatusFn)(uint32_t mmdl, uint16_t status);
typedef void     (*SetFollowerBitFn)(uint32_t mmdl, uint32_t val);

static inline int is_ram_ptr(uint32_t p) {
    return (p & 0xFFC00003u) == 0x02000000u;
}

static void reset_battle_rings(volatile CoopBattleMailbox* box) {
    box->txActionSeq = 0;
    box->rxActionSeq = 0;
    box->expectedRxActionSeq = 1;
    box->txRingWriteIdx = 0;
    box->txRingReadIdx = 0;
    for (uint32_t s = 0; s < 4u; ++s) {
        box->rxSeats[s].writeIdx = 0;
        box->rxSeats[s].readIdx = 0;
        box->rxSeats[s].lastSeq = 0;
        box->rxSeats[s].expectedSeq = 1;
    }
}

__attribute__((naked, section(".vectors"), used))
void coop_battle_vectors(void) {
    __asm__ volatile(
        ".syntax unified\n"
        ".thumb\n"
        "b coop_event_battle_main_wrap\n"
        "nop\n"
        "b coop_overworld_ext_tick\n"
        "nop\n"
        "b coop_btl_seed_hook\n"
        "nop\n"
        "b coop_adapter_return_hook\n"
        "nop\n"
        "b coop_pvp_client1_create\n"
        "nop\n"
    );
}

__attribute__((used))
int coop_event_battle_main_wrap(uint32_t ev, uint32_t* seq, uint32_t wk) {
    volatile CoopBattleMailbox* box = (volatile CoopBattleMailbox*)COOP_MAILBOX_ADDR;
    if (*seq == 0 && box->battleLockstepMode == 0 && (box->flags & 1u) && box->autoInviteBattles) {
        uint32_t btlSetup = *(volatile uint32_t*)(wk + 0x08u);
        uint8_t st = box->battleHookState;
        if (st == 0u) {
            box->capturedBtlSetupPtr = btlSetup;
            box->battleHookState = 1u; // Waiting for Partner accept/decline or solo override
            return 0;
        }
        if (st == 1u) {
            return 0;
        }
        if (st == 2u) {
            uint32_t p2 = ((PokePartyCreateFn)(ARM9_POKE_PARTY_CREATE | 1u))(4u);
            uint32_t t2 = ((TrainerDataCreateFn)(ARM9_TRAINER_DATA_CREATE | 1u))(4u);
            box->allocPartyPtr[2] = p2;
            box->allocTrainerPtr[2] = t2;
            *(volatile uint32_t*)(btlSetup + 0x2Cu) = p2; // party[2]
            *(volatile uint32_t*)(btlSetup + 0x50u) = t2; // trainerData[2]
            box->battleHookState = 4u; // Ready for CoopMemoryBridge to fill Partner's 3 mons & upgrade BtlSetup!
            return 0;
        }
        if (st == 4u) {
            return 0;
        }
        if (st == 5u) {
            reset_battle_rings(box);
            box->battleLockstepActive = 1u;
            box->battleLockstepMode = 1u; // Co-op Initiator
            box->battleHookState = 6u;    // In battle
        } else if (st == 3u) {
            box->battleHookState = 0u;
            box->battleLockstepActive = 0u;
        }
    }

    int done = ((EventBattleMainFn)(OV12_EVENT_BATTLE_MAIN | 1u))(ev, seq, wk);
    if (done) {
        box->battleLockstepActive = 0;
        box->battleLockstepMode = 0;
        box->battleHookState = 0;
        box->capturedBtlSetupPtr = 0;
        box->remoteClientMask = 0;
        box->remoteAiFailoverMask = 0;
        box->battleEndedSeq++;
    }
    return done;
}

static void sync_following_pokemon_mmdl(volatile CoopBattleMailbox* box, uint32_t fSys) {
    uint32_t mmdlSys = *(volatile uint32_t*)(fSys + 0x40u);
    if (!is_ram_ptr(mmdlSys)) return;
    uint32_t mmdlArr = *(volatile uint32_t*)(mmdlSys + 0x1Cu);
    if (!is_ram_ptr(mmdlArr)) return;

    uint32_t localFm = 0;
    uint32_t partnerFm = 0;
    for (uint32_t i = 0; i < 64u; ++i) {
        uint32_t m = mmdlArr + (i << 8);
        if (*(volatile uint32_t*)m & 1u) {
            uint16_t oid = *(volatile uint16_t*)(m + 0x08u);
            if (oid == LOCAL_FOLLOWER_OBJ_ID) {
                localFm = m;
            } else if (oid == PARTNER_FOLLOWER_OBJ_ID) {
                partnerFm = m;
            }
        }
    }

    // 1. Export Local Following Pokemon (0x00FE) live telemetry (objCode, shiny/form param0, drawStatus bounce, fx32 coords!)
    box->localFollowerMmdlPtr = localFm;
    if (localFm && ((*(volatile uint32_t*)(localFm + 0x00u) & 4u) == 0u)) {
        box->localFollowerPresent = 1u;
        box->localFollowerObjCode = *(volatile uint16_t*)(localFm + 0x0Cu);
        box->localFollowerParam0 = *(volatile uint16_t*)(localFm + 0x14u);
        box->localFollowerDir = (uint8_t)(*(volatile uint16_t*)(localFm + 0x18u) & 3u);
        box->localFollowerDrawStatus = *(volatile uint16_t*)(localFm + 0x2Au);
        box->localFollowerFxX = *(volatile int32_t*)(localFm + 0x44u);
        box->localFollowerFxZ = *(volatile int32_t*)(localFm + 0x48u);
        box->localFollowerFxY = *(volatile int32_t*)(localFm + 0x4Cu);
    } else {
        box->localFollowerPresent = 0u;
    }

    // 2. Spawn / Animate Partner's Following Pokemon (0x00ED) with exact native ROM bounce (moveCode=0x30 + bit 0x20!)
    uint8_t want = (box->partnerPresent && box->partnerFollowerPresent && box->partnerFollowerObjCode != 0u) ? 1u : 0u;
    uint16_t code = box->partnerFollowerObjCode;
    uint16_t param0 = box->partnerFollowerParam0;

    if (partnerFm && (!want || *(volatile uint16_t*)(partnerFm + 0x0Cu) != code || *(volatile uint16_t*)(partnerFm + 0x14u) != param0)) {
        ((DelMmdlFn)(OV12_DEL_MMDL_ADDR | 1u))(partnerFm);
        partnerFm = 0;
    }

    if (want) {
        volatile FollowerScratch* sc = (volatile FollowerScratch*)COOP_FOLLOWER_SCRATCH_ADDR;
        uint16_t fdir = (uint16_t)(box->partnerFollowerDir & 3u);
        if (!partnerFm) {
            uint32_t* p = (uint32_t*)&sc->hdr;
            for (int k = 0; k < 9; ++k) p[k] = 0;
            sc->hdr.objId = PARTNER_FOLLOWER_OBJ_ID;
            sc->hdr.objCode = code;
            sc->hdr.moveCode = 0x00u; // Exact moveCode used by Legend Black 2 local Following Pokemon (0x00DF)!
            sc->hdr.dir = fdir;
            sc->hdr.gx = (uint16_t)(box->partnerFollowerFxX >> 16);
            sc->hdr.gz = (uint16_t)(box->partnerFollowerFxY >> 16);
            sc->hdr.gyFx = box->partnerFollowerFxZ;
            partnerFm = ((AddMmdlFn)(OV12_ADD_MMDL_ADDR | 1u))(mmdlSys, (const MMdlHeader*)&sc->hdr, 0u);
            if (is_ram_ptr(partnerFm)) {
                *(volatile uint16_t*)(partnerFm + 0x14u) = param0;
                // Match exact Legend Black 2 Follower bits (0x8000 continuous bounce + 0x0E80 comm no-collide/no-pause + 0x180000 no zone delete!)
                *(volatile uint32_t*)(partnerFm + 0x00u) |= 0x00008E80u;
                *(volatile uint32_t*)(partnerFm + 0x04u) |= 0x00180000u;
            }
        }
        if (is_ram_ptr(partnerFm)) {
            *(volatile uint32_t*)(partnerFm + 0x00u) &= ~0x00000004u;
            sc->vec.x = box->partnerFollowerFxX;
            sc->vec.y = box->partnerFollowerFxZ;
            sc->vec.z = box->partnerFollowerFxY;
            ((SetPosFn)(OV12_SET_POS_ADDR | 1u))(partnerFm, (const VecFx32*)&sc->vec, fdir);
            ((SetDrawStatusFn)(OV12_SET_DRAW_STATUS_ADDR | 1u))(partnerFm, box->partnerFollowerDrawStatus);
        }
    }
    box->partnerFollowerMmdlPtr = partnerFm;
}

__attribute__((used))
void coop_overworld_ext_tick(void) {
    volatile CoopBattleMailbox* box = (volatile CoopBattleMailbox*)COOP_MAILBOX_ADDR;
    uint32_t gSys = *(volatile uint32_t*)0x021410F4u;
    if (!is_ram_ptr(gSys)) return;
    uint32_t fSys = *(volatile uint32_t*)(gSys + 0x14u);
    uint32_t gd   = *(volatile uint32_t*)(gSys + 0x1Cu);
    if (!is_ram_ptr(fSys) || !is_ram_ptr(gd)) return;

    // Always keep Following Pokemon (local 0x00FE & partner 0x00ED) synced every Overworld frame!
    sync_following_pokemon_mmdl(box, fSys);

    uint8_t req = box->remoteBattleLaunchReq;
    if (req == 0u) return;

    if (req == 4u) {
        // Clean Heap-4 abort if disconnected/timed out during remote launch setup!
        uint32_t setup = box->allocBtlSetupPtr;
        box->allocBtlSetupPtr = 0u;
        box->remoteBattleLaunchReq = 0u;
        if (is_ram_ptr(setup)) {
            ((BtlSetupDeleteFn)(ARM9_BTL_SETUP_DELETE | 1u))(setup);
        }
        return;
    }

    if (req == 1u) {
        uint32_t setup = ((BtlSetupCreateFn)(ARM9_BTL_SETUP_CREATE | 1u))(4u);
        ((BtlSetupInitCommonFn)(ARM9_BTL_SETUP_INIT_COMMON | 1u))(setup, gd, (const void*)box->launchFieldSit);
        *(volatile uint32_t*)(setup + 0x00u) = box->launchCompetitor;
        *(volatile uint32_t*)(setup + 0x04u) = box->launchRule;
        *(volatile uint16_t*)(setup + 0x18u) = box->launchBgmId;
        *(volatile uint16_t*)(setup + 0x1Au) = box->launchWinBgmId;
        *(volatile uint8_t*)(setup + 0x20u)  = 0u;
        *(volatile uint8_t*)(setup + 0x21u)  = box->launchMyClientId;
        *(volatile uint8_t*)(setup + 0x22u)  = box->launchMultiMode;

        uint8_t pmask = box->launchPartyMask;
        uint8_t tmask = box->launchTrainerMask;
        for (uint32_t i = 0; i < 4u; ++i) {
            uint32_t pp = 0;
            uint32_t td = 0;
            if (pmask & (1u << i)) {
                pp = ((PokePartyCreateFn)(ARM9_POKE_PARTY_CREATE | 1u))(4u);
            }
            if (tmask & (1u << i)) {
                td = ((TrainerDataCreateFn)(ARM9_TRAINER_DATA_CREATE | 1u))(4u);
            }
            box->allocPartyPtr[i] = pp;
            box->allocTrainerPtr[i] = td;
            *(volatile uint32_t*)(setup + 0x24u + (i << 2)) = pp;
            *(volatile uint32_t*)(setup + 0x48u + (i << 2)) = td;
        }
        box->allocBtlSetupPtr = setup;
        box->remoteBattleLaunchReq = 2u;
        return;
    }

    if (req == 3u) {
        // Safety guard: NEVER clobber an active gSys->event (e.g. Bag/Menu/NPC talk/Warp)!
        if (*(volatile uint32_t*)(gSys + 0x18u) != 0u) return;

        uint32_t setup = box->allocBtlSetupPtr;
        box->remoteBattleLaunchReq = 0u;
        if (!is_ram_ptr(setup)) return;

        reset_battle_rings(box);
        box->battleLockstepMode = 2u;
        box->battleLockstepActive = 1u;

        uint32_t ev = ((EventBattleCustomFn)(OV12_EVENT_BATTLE_CUSTOM | 1u))(gSys, fSys, setup);
        if (ev) {
            uint32_t wk = *(volatile uint32_t*)(ev + 0x0Cu);
            if (is_ram_ptr(wk)) {
                // CRITICAL FIX FOR POST-BATTLE BLACK SCREEN!
                // OV12_EVENT_BATTLE_CUSTOM sets wk+0x14 = 1 (skip FieldFadeIn)!
                // Clearing wk+0x14 = 0 makes EventBattle_Main Case 10 (0x02168DFA) run EVENT_FieldFadeIn cleanly!
                *(volatile uint32_t*)(wk + 0x14u) = 0u;
                // Set wk+0x18 = 1 so Guest temporary party & PvP loser NEVER whiteout to PokeCenter!
                *(volatile uint32_t*)(wk + 0x18u) = 1u;
                // Set wk+0x20 = 0 so EventBattle_Main frees Heap-4 BtlSetup cleanly on exit!
                *(volatile uint32_t*)(wk + 0x20u) = 0u;
                // On PvP, set bit 2 on wk+0x28 so winning PvP NEVER marks Trainer #1 defeated in SaveData!
                if (box->launchIsPvp) {
                    *(volatile uint32_t*)(wk + 0x28u) |= 4u;
                }
            }
            ((GameSysSetEventFn)(ARM9_GAMESYS_SET_EVENT | 1u))(gSys, ev);
        }
    }
}

__attribute__((used))
void coop_btl_seed_hook(uint32_t* randCtx) {
    ((InitRandCtxFn)(ARM9_INIT_RANDOM_CTX | 1u))(randCtx);
    volatile CoopBattleMailbox* box = (volatile CoopBattleMailbox*)COOP_MAILBOX_ADDR;
    if (box->battleLockstepActive) {
        for (int i = 0; i < 6; ++i) {
            randCtx[i] = box->battlePrngSeed[i];
        }
    }
}

__attribute__((used))
int coop_adapter_return_hook(uint32_t adapter, uint8_t* dataPtr, uint32_t dataSize) {
    volatile CoopBattleMailbox* box = (volatile CoopBattleMailbox*)COOP_MAILBOX_ADDR;
    if (!box->battleLockstepActive || dataSize == 0u) {
        return ((AdapterReturnFn)(OV167_ADAPTER_RETURN_DATA | 1u))(adapter, dataPtr, dataSize);
    }

    uint16_t cmd = *(volatile uint16_t*)(adapter + 0x10u);
    uint8_t cid = *(volatile uint8_t*)(adapter + 0x0Du);

    // Wild faint "Use next Pokemon / Run?" (cmd 0x0007) has AI == NULL: force 0 (continue battle)
    // so Host & Guest never diverge on a Human-only prompt (players can still RUN via lockstepped cmd 0x0003!).
    if (cmd == 7u && cid == box->localBattleClientId && dataPtr) {
        dataPtr[0] = 0u;
        return ((AdapterReturnFn)(OV167_ADAPTER_RETURN_DATA | 1u))(adapter, dataPtr, dataSize);
    }

    // ONLY 4 commands in OV[167] 0x021D7070 have BOTH Human & AI handlers:
    //   0x02 = Shooter/Launcher, 0x03 = Turn Action (Move/Switch/Bag/Ball/Run),
    //   0x05 = Forced Switch after Faint, 0x06 = Mid-turn Forced Switch (U-turn/Volt Switch/Baton Pass/Eject Button)
    if (cmd != 2u && cmd != 3u && cmd != 5u && cmd != 6u) {
        return ((AdapterReturnFn)(OV167_ADAPTER_RETURN_DATA | 1u))(adapter, dataPtr, dataSize);
    }

    if (cid == box->localBattleClientId) {
        uint32_t n = dataSize <= 32u ? dataSize : 32u;
        uint32_t wIdx = box->txRingWriteIdx;
        volatile CoopBattleActionSlot* slot = &box->txRing[wIdx & 7u];
        uint16_t nextSeq = (uint16_t)(box->txActionSeq + 1u);
        slot->seq = nextSeq;
        slot->cmd = cmd;
        slot->size = (uint16_t)n;
        slot->pad = cid;
        for (uint32_t i = 0; i < n; ++i) {
            slot->data[i] = dataPtr[i];
        }
        box->txActionSeq = nextSeq;
        box->txRingWriteIdx = wIdx + 1u;
        return ((AdapterReturnFn)(OV167_ADAPTER_RETURN_DATA | 1u))(adapter, dataPtr, dataSize);
    }

    // Scalable 4-seat remote lockstep check (supports 2P, 3P, AND 4P battles seamlessly!)
    if (cid < 4u && ((box->remoteClientMask & (1u << cid)) || cid == box->partnerBattleClientId)) {
        volatile CoopBattleSeatRx* seat = &box->rxSeats[cid];
        uint32_t rIdx = seat->readIdx;
        if (rIdx != seat->writeIdx) {
            volatile CoopBattleActionSlot* slot = &seat->slots[rIdx & 3u];
            uint32_t n = slot->size;
            if (n > 32u) n = 32u;
            volatile uint8_t* dst = (volatile uint8_t*)COOP_RX_ACTION_COPY_ADDR;
            for (uint32_t i = 0; i < n; ++i) {
                dst[i] = slot->data[i];
            }
            seat->lastSeq = slot->seq;
            seat->expectedSeq = (uint16_t)(slot->seq + 1u);
            box->rxActionSeq = slot->seq;
            box->expectedRxActionSeq = seat->expectedSeq;
            seat->readIdx = rIdx + 1u;
            return ((AdapterReturnFn)(OV167_ADAPTER_RETURN_DATA | 1u))(adapter, (const void*)COOP_RX_ACTION_COPY_ADDR, n);
        }
        if ((box->remoteAiFailoverMask & (1u << cid)) || box->battleAiFailoverActive) {
            // Disconnected seat -> seamless native Gen 5 AI takeover for ONLY this seat!
            return ((AdapterReturnFn)(OV167_ADAPTER_RETURN_DATA | 1u))(adapter, dataPtr, dataSize);
        }
        return 0; // Wait at 60 FPS for remote human decision
    }

    return ((AdapterReturnFn)(OV167_ADAPTER_RETURN_DATA | 1u))(adapter, dataPtr, dataSize);
}

// Called from OV[167] 0x0219A39C (1v1 PvP Guest client[1] creation) to set [sp+8] (isAI) = 0!
__attribute__((naked, used))
void coop_pvp_client1_create(void) {
    __asm__ volatile(
        ".syntax unified\n"
        ".thumb\n"
        "push {r0, r1}\n"
        "movs r0, #0\n"
        "str r0, [sp, #16]\n"
        "ldr r0, 1f\n"
        "mov r12, r0\n"
        "pop {r0, r1}\n"
        "bx r12\n"
        ".align 2\n"
        "1: .word 0x021B1675\n"
    );
}
