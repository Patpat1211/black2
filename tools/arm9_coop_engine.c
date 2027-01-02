// ARM9 Thumb Co-op Engine compiled with -Oz to:
//   - .entry  -> VA 0x02003600 (Autoload[37], max 388 bytes)
//   - .helper -> VA 0x023DAC14 (Autoload[4] free cave at arm9+0xB57D4, max 316 bytes)
// Hooked from TwlMain 60Hz loop 0x02005172 (originally calls empty bx lr stub 0x02005668).
// Uses Game Freak's own field_comm_actor.c recipe (MMdlSys_AddMMdl zoneId=0, comm-actor status
// bits 0x0E80 / 0x180000, MMdl_SetPos, MMdl_SetDrawStatus) + ZoneData_GetMatrixID so Partner
// renders & animates cleanly across ALL 600+ maps and seamless borders in the entire ROM hack!

#include <stdint.h>

#define COOP_MAILBOX_ADDR         0x02003800u
#define COOP_SCRATCH_ADDR         0x02003400u
#define COOP_MAGIC                0x4C424331u // "LBC1"

#define GLOBAL_GAMESYS_PTR        0x021410F4u
#define ARM9_GET_MATRIX_ID_ADDR   0x02018894u
#define OV36_SIG_ADDR             0x0217F600u
#define OV36_SIG_VAL              0x1C0DB5F8u
#define OV12_ADD_MMDL_ADDR        0x02166874u
#define OV12_ADD_MMDL_SIG         0x2300B508u
#define OV12_DEL_MMDL_ADDR        0x02166940u
#define OV12_SET_DRAW_STATUS_ADDR 0x021670F4u
#define OV12_SET_POS_ADDR         0x02167BCCu

#define PLAYER_OBJ_ID             0x00FFu
// NEVER use 0x00FE: Legend Black 2 uses 0x00FE for the Following Pokemon & Intro Mythical cutscene actor!
// 0x00EE (238) is completely unused (maps use 0..63, engine specials use 0xF8..0xFF) and fits Thumb imm8!
#define PARTNER_OBJ_ID            0x00EEu
#define NATE_OBJ_CODE             0x00E7u
#define ROSA_OBJ_CODE             0x00F0u

typedef struct {
    uint32_t magic;                // +0x00
    uint32_t protocolVersion;      // +0x04
    uint32_t hostHeartbeatFrame;   // +0x08
    uint32_t romHeartbeatFrame;    // +0x0C
    uint32_t flags;                // +0x10

    uint32_t gameDataPtr;          // +0x14
    uint32_t eventWorkPtr;         // +0x18
    uint32_t fieldSystemPtr;       // +0x1C
    uint32_t pokePartyPtr;         // +0x20
    uint32_t myStatusPtr;          // +0x24
    uint32_t zukanPtr;             // +0x28
    uint32_t partnerMmdlPtr;       // +0x2C

    uint16_t localMapId;           // +0x30
    int16_t  localX;               // +0x32
    int16_t  localY;               // +0x34
    int16_t  localZ;               // +0x36
    int32_t  localFxX;             // +0x38
    int32_t  localFxY;             // +0x3C
    int32_t  localFxZ;             // +0x40
    uint8_t  localDir;             // +0x44
    uint8_t  localMoveAnim;        // +0x45
    uint8_t  localMovementMode;    // +0x46
    uint8_t  localBadgeMask;       // +0x47
    uint16_t localConfig0;         // +0x48
    uint16_t localLeadSpecies;     // +0x4A
    uint8_t  localTrainerGender;   // +0x4C
    uint8_t  localTrainerAvatarClass; // +0x4D
    uint16_t localAvatarGraphicId; // +0x4E
    uint8_t  localInOverworld;     // +0x50
    uint8_t  partnerInteractDir;   // +0x51
    uint16_t partnerInteractSeq;   // +0x52

    uint8_t  partnerPresent;       // +0x54
    uint8_t  partnerDir;           // +0x55
    uint8_t  partnerMoveAnim;      // +0x56 (drawStatus: 0=idle, 3=walk, 0xA=run)
    uint8_t  partnerMovementMode;  // +0x57
    uint16_t partnerMapId;         // +0x58
    int16_t  partnerX;             // +0x5A
    int16_t  partnerY;             // +0x5C
    int16_t  partnerZ;             // +0x5E
    int32_t  partnerFxX;           // +0x60
    int32_t  partnerFxY;           // +0x64
    int32_t  partnerFxZ;           // +0x68
    uint16_t partnerLeadSpecies;   // +0x6C
    uint8_t  partnerBadgeCount;    // +0x6E
    uint8_t  partnerLevelCap;      // +0x6F
    uint8_t  partnerTrainerGender; // +0x70
    uint8_t  partnerTrainerAvatarClass; // +0x71
    uint16_t partnerAvatarGraphicId;    // +0x72

    uint8_t  pad74[0x44];          // +0x74..+0xB7
    uint16_t localMatrixId;        // +0xB8
    uint16_t partnerMatrixId;      // +0xBA
} CoopMailbox;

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
    uint16_t lastZoneId;
    uint16_t pad;
    VecFx32  vec;
    MMdlHeader hdr;
} CoopScratch;

typedef uint16_t (*GetMatrixIdFn)(uint16_t zoneId);
typedef uint32_t (*AddMmdlFn)(uint32_t mmdlSys, const MMdlHeader* hdr, uint16_t zoneId);
typedef void     (*DelMmdlFn)(uint32_t mmdl);
typedef void     (*SetPosFn)(uint32_t mmdl, const VecFx32* vec, uint16_t dir);
typedef void     (*SetDrawStatusFn)(uint32_t mmdl, uint16_t status);

static inline int is_ram_aligned(uint32_t p) {
    return (p & 0xFFC00003u) == 0x02000000u;
}

__attribute__((section(".helper"), noinline))
static void coop_sync_partner_mmdl(
    volatile CoopMailbox* box,
    uint32_t mmdlSys,
    uint32_t mmdlArr
) {
    volatile CoopScratch* sc = (volatile CoopScratch*)COOP_SCRATCH_ADDR;

    // 1. Scan MMdl[0..63] for existing Partner MMdl (objId == 0x00FE)
    uint32_t pm = 0;
    for (uint32_t i = 0; i < 64; ++i) {
        uint32_t m = mmdlArr + (i << 8);
        if ((*(volatile uint32_t*)m & 1u) && *(volatile uint16_t*)(m + 0x08u) == PARTNER_OBJ_ID) {
            pm = m;
            break;
        }
    }

    // Host bridge sets box->partnerPresent = 1 ONLY when partner is on the same zone OR same
    // Unova seamless Matrix 0 AND within active 3D chunk range (|dx|<=16, |dy|<=16)!
    uint8_t want = box->partnerPresent;
    uint16_t code = box->partnerAvatarGraphicId;
    if (!code) code = box->partnerTrainerGender ? ROSA_OBJ_CODE : NATE_OBJ_CODE;

    if (pm && (!want || *(volatile uint16_t*)(pm + 0x0Cu) != code)) {
        ((DelMmdlFn)(OV12_DEL_MMDL_ADDR | 1u))(pm);
        pm = 0;
    }

    if (want) {
        int32_t fxZ = box->partnerFxZ;
        if (!fxZ) fxZ = box->localFxZ;
        uint16_t pdir = (uint16_t)(box->partnerDir & 3u);

        if (!pm) {
            uint32_t* p = (uint32_t*)&sc->hdr;
            for (int k = 0; k < 9; ++k) p[k] = 0;
            sc->hdr.objId = PARTNER_OBJ_ID;
            sc->hdr.objCode = code;
            sc->hdr.dir = pdir;
            sc->hdr.gx = (uint16_t)box->partnerX;
            sc->hdr.gz = (uint16_t)box->partnerY;
            sc->hdr.gyFx = fxZ;
            // Spawn with zoneId=0 exactly like Game Freak's field_comm_actor.c (0x0218AFE2)!
            pm = ((AddMmdlFn)(OV12_ADD_MMDL_ADDR | 1u))(mmdlSys, (const MMdlHeader*)&sc->hdr, 0u);
            if (is_ram_aligned(pm)) {
                // Exact field_comm_actor.c multiplayer status bits:
                // bit0 |= 0x0E80 (no collision, no auto-hide, no pause), bit1 |= 0x180000 (no zone auto-delete!)
                *(volatile uint32_t*)(pm + 0x00u) |= 0x00000E80u;
                *(volatile uint32_t*)(pm + 0x04u) |= 0x00180000u;
            }
        }

        if (is_ram_aligned(pm)) {
            *(volatile uint32_t*)(pm + 0x00u) &= ~0x00000004u; // Keep visible (never vanished!)
            sc->vec.x = box->partnerFxX;
            sc->vec.y = fxZ;
            sc->vec.z = box->partnerFxY;
            ((SetPosFn)(OV12_SET_POS_ADDR | 1u))(pm, (const VecFx32*)&sc->vec, pdir);
            ((SetDrawStatusFn)(OV12_SET_DRAW_STATUS_ADDR | 1u))(pm, box->partnerMoveAnim);
        }
    }

    box->partnerMmdlPtr = pm;
    if (*(volatile uint32_t*)0x02002800u) {
        ((void (*)(void))0x02002805u)();
    }
}

__attribute__((section(".entry"), used))
void coop_arm9_on_frame(void) {
    // Called every 60Hz frame from TwlMain 0x02005172 right after GameSys_Main (0x02005328).
    volatile CoopMailbox* box = (volatile CoopMailbox*)COOP_MAILBOX_ADDR;
    volatile CoopScratch* sc = (volatile CoopScratch*)COOP_SCRATCH_ADDR;
    if (box->magic != COOP_MAGIC) {
        uint32_t* p = (uint32_t*)box;
        for (int i = 0; i < 48; ++i) p[i] = 0;
        box->magic = COOP_MAGIC;
        box->protocolVersion = 4;
    }
    box->romHeartbeatFrame++;
    box->localInOverworld = 0;

    uint32_t gSys = *(volatile uint32_t*)GLOBAL_GAMESYS_PTR;
    if (!is_ram_aligned(gSys)) return;

    uint32_t fSys = *(volatile uint32_t*)(gSys + 0x14u);
    uint32_t gd   = *(volatile uint32_t*)(gSys + 0x1Cu);
    if (!is_ram_aligned(gd)) return;

    uint32_t evwk = *(volatile uint32_t*)(gd + 0x1ACu);
    box->gameDataPtr = gd;
    box->fieldSystemPtr = fSys;
    box->eventWorkPtr = evwk;

    if (is_ram_aligned(evwk)) {
        uint32_t sb = evwk - 0x1FF00u;
        box->pokePartyPtr = sb + 0x18E00u;
        box->myStatusPtr  = sb + 0x19400u;
        box->zukanPtr     = sb + 0x21400u;
        box->localTrainerGender = *(volatile uint8_t*)(sb + 0x19421u);
        box->localBadgeMask     = *(volatile uint8_t*)(sb + 0x21104u);
    }

    if (!is_ram_aligned(fSys)) return;
    if (*(volatile uint32_t*)OV36_SIG_ADDR != OV36_SIG_VAL) return;
    if (*(volatile uint32_t*)OV12_ADD_MMDL_ADDR != OV12_ADD_MMDL_SIG) return;

    uint32_t mmdlSys = *(volatile uint32_t*)(fSys + 0x40u);
    if (!is_ram_aligned(mmdlSys)) return;
    if (*(volatile uint32_t*)(mmdlSys + 0x40u) != fSys) return;
    uint32_t mmdlArr = *(volatile uint32_t*)(mmdlSys + 0x1Cu);
    if (!is_ram_aligned(mmdlArr)) return;

    // Universal Player MMdl scan across all 64 slots (never assume slot 0!)
    uint32_t player = 0;
    for (uint32_t i = 0; i < 64; ++i) {
        uint32_t m = mmdlArr + (i << 8);
        if ((*(volatile uint32_t*)m & 1u) && *(volatile uint16_t*)(m + 0x08u) == PLAYER_OBJ_ID) {
            player = m;
            break;
        }
    }
    if (!player) return;

    box->localInOverworld = 1;
    uint16_t zoneId = *(volatile uint16_t*)(fSys + 0xE8u);
    box->localMapId = zoneId;
    if (zoneId != sc->lastZoneId) {
        sc->lastZoneId = zoneId;
        box->localMatrixId = ((GetMatrixIdFn)(ARM9_GET_MATRIX_ID_ADDR | 1u))(zoneId);
    }
    box->localAvatarGraphicId = *(volatile uint16_t*)(player + 0x0Cu);
    box->localDir = (uint8_t)(*(volatile uint16_t*)(player + 0x18u) & 3u);
    box->localX = *(volatile int16_t*)(player + 0x3Cu);
    box->localZ = *(volatile int16_t*)(player + 0x3Eu);
    box->localY = *(volatile int16_t*)(player + 0x40u);
    box->localFxX = *(volatile int32_t*)(player + 0x44u);
    box->localFxZ = *(volatile int32_t*)(player + 0x48u);
    box->localFxY = *(volatile int32_t*)(player + 0x4Cu);
    box->localMoveAnim = (*(volatile uint32_t*)(player + 0x2Cu) != 0xFFFFFFFFu) ? 1u : 0u;

    coop_sync_partner_mmdl(box, mmdlSys, mmdlArr);
}
