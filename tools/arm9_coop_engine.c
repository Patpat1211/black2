// ARM9 Thumb Co-op Engine compiled with -Oz to:
//   - .entry  -> VA 0x02003600 (Autoload[37], max 388 bytes)
//   - .helper -> VA 0x023DAC14 (Autoload[4] free cave at arm9+0xB57D4, max 316 bytes)
// Hooked from TwlMain 60Hz loop 0x02005172 (originally calls empty bx lr stub 0x02005668).

#include <stdint.h>

#define COOP_MAILBOX_ADDR    0x02003800u
#define COOP_SCRATCH_ADDR    0x02003400u
#define COOP_MAGIC           0x4C424331u // "LBC1"

#define GLOBAL_GAMESYS_PTR   0x021410F4u
#define OV36_SIG_ADDR        0x0217F600u
#define OV36_SIG_VAL         0x1C0DB5F8u
#define OV12_ADD_MMDL_ADDR   0x02166874u
#define OV12_ADD_MMDL_SIG    0x2300B508u
#define OV12_DEL_MMDL_ADDR   0x02166940u
#define OV12_SET_DIR_ADDR    0x0216708Cu
#define ORIG_FRAME_HOOK_ADDR 0x023BBAD4u
#define REG_KEYINPUT_ADDR    0x04000130u

#define PARTNER_OBJ_ID       0x00FEu
#define NATE_OBJ_CODE        0x00E7u
#define ROSA_OBJ_CODE        0x00F0u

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
    uint8_t  partnerMoveAnim;      // +0x56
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
    uint16_t prevKey;
    uint16_t interactCooldown;
    MMdlHeader hdr;
} CoopScratch;

typedef void     (*OrigHookFn)(uint32_t r0, uint32_t r1, uint32_t r2, uint32_t r3);
typedef uint32_t (*AddMmdlFn)(uint32_t mmdlSys, const MMdlHeader* hdr, uint16_t zoneId);
typedef void     (*DelMmdlFn)(uint32_t mmdl);
typedef void     (*SetDirFn)(uint32_t mmdl, uint16_t dir);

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
    uint16_t zoneId = box->localMapId;

    // 1. Scan MMdl[1..63] for existing Partner MMdl (objId == 0x00FE)
    uint32_t pm = 0;
    for (uint32_t i = 1; i < 64; ++i) {
        uint32_t m = mmdlArr + (i << 8);
        if ((*(volatile uint32_t*)m & 1u) && *(volatile uint16_t*)(m + 0x08u) == PARTNER_OBJ_ID) {
            pm = m;
            break;
        }
    }

    int want = box->partnerPresent && (box->partnerMapId == zoneId);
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
            pm = ((AddMmdlFn)(OV12_ADD_MMDL_ADDR | 1u))(mmdlSys, (const MMdlHeader*)&sc->hdr, zoneId);
        }

        if (is_ram_aligned(pm)) {
            int16_t px = box->partnerX;
            int16_t py = box->partnerY;
            int16_t pz = box->partnerZ;
            // Update both gposPrev (+0x36..+0x3A) and gpos (+0x3C..+0x40) + fx32 (+0x44..+0x4C)
            *(volatile int16_t*)(pm + 0x36u) = px;
            *(volatile int16_t*)(pm + 0x38u) = pz;
            *(volatile int16_t*)(pm + 0x3Au) = py;
            *(volatile int16_t*)(pm + 0x3Cu) = px;
            *(volatile int16_t*)(pm + 0x3Eu) = pz;
            *(volatile int16_t*)(pm + 0x40u) = py;
            *(volatile int32_t*)(pm + 0x44u) = box->partnerFxX;
            *(volatile int32_t*)(pm + 0x48u) = fxZ;
            *(volatile int32_t*)(pm + 0x4Cu) = box->partnerFxY;
            if ((*(volatile uint16_t*)(pm + 0x18u) & 3u) != pdir) {
                ((SetDirFn)(OV12_SET_DIR_ADDR | 1u))(pm, pdir);
            }
        }
    }

    box->partnerMmdlPtr = pm;
}

__attribute__((section(".entry"), used))
void coop_arm9_on_frame(void) {
    // Called every 60Hz frame from TwlMain 0x02005172 right after GameSys_Main (0x02005328).
    // Original target 0x02005668 is an empty `bx lr` debug stub, so no trampoline is needed!
    volatile CoopMailbox* box = (volatile CoopMailbox*)COOP_MAILBOX_ADDR;
    if (box->magic != COOP_MAGIC) {
        uint32_t* p = (uint32_t*)box;
        for (int i = 0; i < 48; ++i) p[i] = 0;
        box->magic = COOP_MAGIC;
        box->protocolVersion = 3;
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
    if (!is_ram_aligned(mmdlArr) || *(volatile uint16_t*)(mmdlArr + 0x08u) != 0x00FFu) return;

    box->localInOverworld = 1;
    box->localMapId = *(volatile uint16_t*)(fSys + 0xE8u);
    box->localAvatarGraphicId = *(volatile uint16_t*)(mmdlArr + 0x0Cu);
    // Exact MMdl_GetDirDisp offset verified from ov[12] 0x02167078 = +0x18!
    uint8_t d = (uint8_t)(*(volatile uint16_t*)(mmdlArr + 0x18u) & 3u);
    box->localDir = d;
    int16_t lx = *(volatile int16_t*)(mmdlArr + 0x3Cu);
    int16_t ly = *(volatile int16_t*)(mmdlArr + 0x40u);
    box->localX = lx;
    box->localZ = *(volatile int16_t*)(mmdlArr + 0x3Eu);
    box->localY = ly;
    box->localFxX = *(volatile int32_t*)(mmdlArr + 0x44u);
    box->localFxZ = *(volatile int32_t*)(mmdlArr + 0x48u);
    box->localFxY = *(volatile int32_t*)(mmdlArr + 0x4Cu);
    box->localMoveAnim = (*(volatile uint32_t*)(mmdlArr + 0x2Cu) != 0xFFFFFFFFu) ? 1u : 0u;

    coop_sync_partner_mmdl(box, mmdlSys, mmdlArr);
}
