// ARM9 Thumb Native Gen 5 Battle Lockstep & Multi-Battle / PvP Launcher
// Loaded into zero-ref MainRAM 0x02002800..0x02002FFF (2048 bytes, PU region 1 RWX) by CoopMemoryBridge.
// Hooks:
//   - OV[12] EventBattle_Main pointers -> 0x02002800 (intercepts EVERY Wild, NPC, Gym, Story battle!)
//   - Overworld remote launch trigger  -> 0x02002804 (launches Guest Co-op 2v2 or PvP from ANY map!)
//   - OV[167] 0x02199A66 (PRNG init)   -> 0x02002808 (syncs exact 24-byte BattleRandomContext!)
//   - OV[167] 0x021B1B14 (ReturnData)  -> 0x0200280C (locksteps EVERY Move, Switch, Item, Forced Switch!)
//   - OV[167] 0x0219A39C (PvP client1) -> 0x02002810 (makes Guest client[1] human-controlled in 1v1 PvP!)

#include <stdint.h>

#define COOP_MAILBOX_ADDR          0x02003800u
#define COOP_RX_ACTION_COPY_ADDR   0x02002F80u

// Permanent ARM9 constructors & event system (verified in Pokemon.Legend.Black.2.Beta.4.0.2.nds)
#define ARM9_GAMESYS_SET_EVENT     0x02016AECu
#define ARM9_BTL_SETUP_CREATE      0x02017C60u
#define ARM9_TRAINER_DATA_CREATE   0x02017E04u
#define ARM9_BTL_SETUP_INIT_COMMON 0x02017F38u
#define ARM9_POKE_PARTY_CREATE     0x0201FD00u
#define ARM9_INIT_RANDOM_CTX       0x02044098u

// OV[12] Field Common battle launcher (always resident in Overworld)
#define OV12_EVENT_BATTLE_CUSTOM   0x02168924u
#define OV12_EVENT_BATTLE_MAIN     0x02168BACu

// OV[167] BattleServer / BattleClient / BattleAdapter
#define OV167_BTL_CLIENT_CREATE    0x021B1674u
#define OV167_ADAPTER_RETURN_DATA  0x021D4C38u

typedef struct {
    uint16_t seq;
    uint16_t cmd;
    uint16_t size;
    uint16_t pad;
    uint8_t  data[32];
} CoopBattleActionSlot;

typedef struct {
    uint32_t magic;                // +0x00
    uint32_t protocolVersion;      // +0x04
    uint32_t hostHeartbeatFrame;   // +0x08
    uint32_t romHeartbeatFrame;    // +0x0C
    uint32_t flags;                // +0x10
    uint8_t  pad14[0x75];          // +0x14..+0x88
    uint8_t  battleAiFailoverActive; // +0x89
    uint8_t  pad8A[0x2D];          // +0x8A..+0xB6
    uint8_t  enemyDoubleAiFlags;   // +0xB7
    uint16_t localMatrixId;        // +0xB8
    uint16_t partnerMatrixId;      // +0xBA
    uint32_t reservedBC;           // +0xBC

    // Native Battle Lockstep & Multi-Battle / PvP Control Block (+0xC0..+0x16F)
    uint8_t  battleLockstepActive; // +0xC0
    uint8_t  battleLockstepMode;   // +0xC1
    uint8_t  localBattleClientId;  // +0xC2
    uint8_t  partnerBattleClientId;// +0xC3
    uint8_t  battleHookState;      // +0xC4: 0=idle, 1=wait_partner, 2=alloc_partner, 3=solo, 4=fill_partner, 5=launch_coop, 6=in_battle
    uint8_t  remoteBattleLaunchReq;// +0xC5: 0=idle, 1=alloc_setup, 2=fill_parties, 3=start_event
    uint8_t  launchCompetitor;     // +0xC6
    uint8_t  launchRule;           // +0xC7
    uint8_t  launchMultiMode;      // +0xC8
    uint8_t  launchMyClientId;     // +0xC9
    uint8_t  launchPartyMask;      // +0xCA
    uint8_t  launchTrainerMask;    // +0xCB
    uint16_t launchBgmId;          // +0xCC
    uint16_t launchWinBgmId;       // +0xCE
    uint32_t capturedBtlSetupPtr;  // +0xD0
    uint32_t allocBtlSetupPtr;     // +0xD4
    uint32_t allocPartyPtr[4];     // +0xD8..+0xE7
    uint32_t allocTrainerPtr[4];   // +0xE8..+0xF7
    uint8_t  launchFieldSit[16];   // +0xF8..+0x107
    uint32_t battlePrngSeed[6];    // +0x108..+0x11F
    uint16_t txActionSeq;          // +0x120
    uint16_t txActionCmd;          // +0x122
    uint16_t txActionSize;         // +0x124
    uint16_t rxActionSeq;          // +0x126
    uint16_t expectedRxActionSeq;  // +0x128
    uint16_t rxActionSize;         // +0x12A
    uint8_t  txActionBuf[32];      // +0x12C..+0x14B
    uint8_t  rxActionBuf[32];      // +0x14C..+0x16B
    uint16_t battleEndedSeq;       // +0x16C
    uint8_t  launchNoExp;          // +0x16E
    uint8_t  autoInviteBattles;    // +0x16F

    // Lossless 8-slot TX & RX Ring Buffers (+0x170..+0x3FF)
    uint32_t txRingWriteIdx;       // +0x170
    uint32_t txRingReadIdx;        // +0x174
    uint32_t rxRingWriteIdx;       // +0x178
    uint32_t rxRingReadIdx;        // +0x17C
    CoopBattleActionSlot txRing[8];// +0x180..+0x2BF
    CoopBattleActionSlot rxRing[8];// +0x2C0..+0x3FF
} CoopBattleMailbox;

typedef int      (*EventBattleMainFn)(uint32_t ev, uint32_t* seq, uint32_t wk);
typedef uint32_t (*BtlSetupCreateFn)(uint32_t heapId);
typedef void     (*BtlSetupInitCommonFn)(uint32_t btlSetup, uint32_t gameData, const void* fieldSit);
typedef uint32_t (*PokePartyCreateFn)(uint32_t heapId);
typedef uint32_t (*TrainerDataCreateFn)(uint32_t heapId);
typedef uint32_t (*EventBattleCustomFn)(uint32_t gSys, uint32_t fSys, uint32_t btlSetup);
typedef void     (*GameSysSetEventFn)(uint32_t gSys, uint32_t ev);
typedef void     (*InitRandCtxFn)(uint32_t* randCtx);
typedef int      (*AdapterReturnFn)(uint32_t adapter, const void* dataPtr, uint32_t dataSize);

// Fixed 20-byte Thumb jump table at 0x02002800 (4 bytes per entry using 32-bit B.W / Thumb jump)
// Wait: ARMv5TE Thumb-1 doesn't have 32-bit B.W! Use 2-byte `b` (range +-2048B, fits entire 2KB arena!).
// Pad each slot to 4 bytes with `nop` so entry points are fixed at +0x00, +0x04, +0x08, +0x0C, +0x10!
__attribute__((naked, section(".vectors"), used))
void coop_battle_vectors(void) {
    __asm__ volatile(
        ".syntax unified\n"
        ".thumb\n"
        "b coop_event_battle_main_wrap\n"
        "nop\n"
        "b coop_remote_battle_launch\n"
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
            // Partner accepted! Allocate Heap-4 PokeParty[2] & TrainerData[2] for Partner!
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
            return 0; // Wait 1 frame for CoopMemoryBridge VBlank fill
        }
        if (st == 5u) {
            // CoopMemoryBridge finished upgrading BtlSetup for 2v2 Multi-Battle!
            box->txActionSeq = 0;
            box->rxActionSeq = 0;
            box->expectedRxActionSeq = 1;
            box->txRingWriteIdx = 0;
            box->txRingReadIdx = 0;
            box->rxRingWriteIdx = 0;
            box->rxRingReadIdx = 0;
            box->battleLockstepActive = 1;
            box->battleLockstepMode = 1; // Co-op Initiator
            box->battleHookState = 6u;   // In battle
        } else if (st == 3u) {
            // Proceed Solo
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
        box->battleEndedSeq++;
    }
    return done;
}

__attribute__((used))
void coop_remote_battle_launch(void) {
    volatile CoopBattleMailbox* box = (volatile CoopBattleMailbox*)COOP_MAILBOX_ADDR;
    uint8_t req = box->remoteBattleLaunchReq;
    if (req == 0u) return;

    uint32_t gSys = *(volatile uint32_t*)0x021410F4u;
    if ((gSys & 0xFFC00003u) != 0x02000000u) return;
    uint32_t fSys = *(volatile uint32_t*)(gSys + 0x14u);
    uint32_t gd   = *(volatile uint32_t*)(gSys + 0x1Cu);
    if ((fSys & 0xFFC00003u) != 0x02000000u || (gd & 0xFFC00003u) != 0x02000000u) return;

    if (req == 1u) {
        // Step 1: Allocate clean Heap-4 BtlSetup, PokeParty[0..3], and TrainerData[1..3]
        uint32_t setup = ((BtlSetupCreateFn)(ARM9_BTL_SETUP_CREATE | 1u))(4u);
        ((BtlSetupInitCommonFn)(ARM9_BTL_SETUP_INIT_COMMON | 1u))(setup, gd, (const void*)box->launchFieldSit);
        *(volatile uint32_t*)(setup + 0x00u) = box->launchCompetitor;
        *(volatile uint32_t*)(setup + 0x04u) = box->launchRule;
        *(volatile uint16_t*)(setup + 0x18u) = box->launchBgmId;
        *(volatile uint16_t*)(setup + 0x1Au) = box->launchWinBgmId;
        *(volatile uint8_t*)(setup + 0x20u)  = 0u; // Local adapter (lockstepped via BTL_ADAPTER_ReturnData!)
        *(volatile uint8_t*)(setup + 0x21u)  = box->launchMyClientId;
        *(volatile uint8_t*)(setup + 0x22u)  = box->launchMultiMode;

        uint8_t pmask = box->launchPartyMask;
        uint8_t tmask = box->launchTrainerMask;
        for (uint32_t i = 0; i < 4; ++i) {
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
        box->remoteBattleLaunchReq = 2u; // Signal CoopMemoryBridge to fill PokeParty & TrainerData bytes!
        return;
    }

    if (req == 3u) {
        // Step 3: CoopMemoryBridge filled all parties & trainers; launch EventBattle cleanly on gSys!
        uint32_t setup = box->allocBtlSetupPtr;
        box->remoteBattleLaunchReq = 0u;
        if (!setup) return;

        box->txActionSeq = 0;
        box->rxActionSeq = 0;
        box->expectedRxActionSeq = 1;
        box->txRingWriteIdx = 0;
        box->txRingReadIdx = 0;
        box->rxRingWriteIdx = 0;
        box->rxRingReadIdx = 0;
        box->battleLockstepMode = 2u;   // Remote launched (do not re-intercept at EventBattle_Main!)
        box->battleLockstepActive = 1u;

        uint32_t ev = ((EventBattleCustomFn)(OV12_EVENT_BATTLE_CUSTOM | 1u))(gSys, fSys, setup);
        if (ev) {
            uint32_t wk = *(volatile uint32_t*)(ev + 0x0Cu);
            if (wk) {
                *(volatile uint32_t*)(wk + 0x18u) = box->launchNoExp ? 1u : 0u;
                *(volatile uint32_t*)(wk + 0x20u) = 0u; // Let EventBattle free Heap-4 BtlSetup cleanly on exit!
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
int coop_adapter_return_hook(uint32_t adapter, const uint8_t* dataPtr, uint32_t dataSize) {
    volatile CoopBattleMailbox* box = (volatile CoopBattleMailbox*)COOP_MAILBOX_ADDR;
    if (!box->battleLockstepActive || dataSize == 0u) {
        return ((AdapterReturnFn)(OV167_ADAPTER_RETURN_DATA | 1u))(adapter, dataPtr, dataSize);
    }

    // Verified from OV[167] 0x021D7070 BTL_CLIENT 15-command table:
    // ONLY 4 commands have BOTH Human (type0) and AI (type1) handlers:
    //   0x02 = Shooter/Launcher point select
    //   0x03 = Turn Action Select (Fight / Switch / Bag / Poké Ball / Run)
    //   0x05 = Forced Switch after Faint!
    //   0x06 = Forced Switch mid-turn (U-turn / Volt Switch / Baton Pass / Eject Button / Parting Shot!)
    // All other commands (0x01, 0x04, 0x07, 0x08, 0x0A..0x10) have AI == NULL and are local-only ACKs!
    uint16_t cmd = *(volatile uint16_t*)(adapter + 0x10u);
    if (cmd != 2u && cmd != 3u && cmd != 5u && cmd != 6u) {
        return ((AdapterReturnFn)(OV167_ADAPTER_RETURN_DATA | 1u))(adapter, dataPtr, dataSize);
    }

    uint8_t cid = *(volatile uint8_t*)(adapter + 0x0Du);

    if (cid == box->localBattleClientId) {
        uint32_t n = dataSize <= 32u ? dataSize : 32u;
        uint32_t wIdx = box->txRingWriteIdx;
        volatile CoopBattleActionSlot* slot = &box->txRing[wIdx & 7u];
        uint16_t nextSeq = (uint16_t)(box->txActionSeq + 1u);
        slot->seq = nextSeq;
        slot->cmd = cmd;
        slot->size = (uint16_t)n;
        slot->pad = 0;
        for (uint32_t i = 0; i < n; ++i) {
            slot->data[i] = dataPtr[i];
        }
        box->txActionSeq = nextSeq;
        box->txRingWriteIdx = wIdx + 1u;
        return ((AdapterReturnFn)(OV167_ADAPTER_RETURN_DATA | 1u))(adapter, dataPtr, dataSize);
    }

    if (cid == box->partnerBattleClientId) {
        uint32_t rIdx = box->rxRingReadIdx;
        if (rIdx != box->rxRingWriteIdx) {
            volatile CoopBattleActionSlot* slot = &box->rxRing[rIdx & 7u];
            uint32_t n = slot->size;
            if (n > 32u) n = 32u;
            volatile uint8_t* dst = (volatile uint8_t*)COOP_RX_ACTION_COPY_ADDR;
            for (uint32_t i = 0; i < n; ++i) {
                dst[i] = slot->data[i];
            }
            box->rxActionSeq = slot->seq;
            box->expectedRxActionSeq = (uint16_t)(slot->seq + 1u);
            box->rxRingReadIdx = rIdx + 1u;
            return ((AdapterReturnFn)(OV167_ADAPTER_RETURN_DATA | 1u))(adapter, (const void*)COOP_RX_ACTION_COPY_ADDR, n);
        }
        if (box->battleAiFailoverActive) {
            // Partner disconnected > 3.5s -> seamless native Partner AI takeover!
            return ((AdapterReturnFn)(OV167_ADAPTER_RETURN_DATA | 1u))(adapter, dataPtr, dataSize);
        }
        // Still waiting for partner's decision over UDP: return 0 so DS runs at 60 FPS and retries next frame!
        return 0;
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
