#pragma once

#include <cstddef>
#include <cstdint>

namespace legend {

enum class CoopRomPatchStatus {
    NotApplicable,   // Not Pokemon Legend Black 2 (IREO) or unexpected ARM9 layout
    AlreadyPatched,  // ROM already carries the LBC1 ARM9 Co-op Engine patch (e.g. Pokemon.Legend.Black.2.Coop.nds)
    PatchedNow,      // Applied full ARM9 Autoload[37] + Helper + Frame Hook + ArenaHi + Header CRC16 in-memory
};

class CoopRomPatcher {
public:
    // Applies the exact ARM9 Thumb Co-op Engine patch in-memory to a loaded ROM buffer.
    // Idempotent: safe to call on both original Pokemon.Legend.Black.2.Beta.4.0.2.nds
    // and pre-patched Pokemon.Legend.Black.2.Coop.nds!
    static CoopRomPatchStatus ApplyInMemory(uint8_t* romBuffer, size_t romFileSize);

    // Computes standard Nintendo DS header CRC16 (Modbus poly 0xA001, init 0xFFFF) over bytes 0x000..0x15D.
    static uint16_t ComputeNdsHeaderCrc16(const uint8_t* header, size_t len = 0x15E);
};

} // namespace legend
