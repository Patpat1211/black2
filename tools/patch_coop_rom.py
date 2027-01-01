#!/usr/bin/env python3
"""
Direct .nds ROM Co-op Patcher for Pokemon.Legend.Black.2.Beta.4.0.2.nds -> Pokemon.Legend.Black.2.Coop.nds.
Leaves the source ROM 100% untouched.

Exact binary patch (ZERO NitroFS/FAT offset shifts — same file size!):
  1. Keep ArenaHi untouched at 0x023A83A0 (Gen 5 GFL_HeapInit allocates 100% of 0x02205880..0x023A83A0!).
     Uses the zero-ref 3 KB zone 0x02003400..0x02003FFF (directly below arm9_ram 0x02004000, RWX in PU region 1).
  2. Write 276-byte ARM9 Thumb helper (.helper) into free cave arm9+0xB57D4 (VA 0x023DAC14).
  3. Insert 388-byte Autoload[37] payload (.entry -> VA 0x02003600) at arm9+0xD7E10,
     shift the 37-entry Autoload table + 12-byte 0xDEC00621 module footer forward by +0x184,
     append Autoload[37] = { 0x02003600, 0x00000184, 0, 0 },
     update _start_ModuleParams (arm9+0xFB0 += 0x184, arm9+0xFB4 += 0x194),
     update NDS header arm9_size (0x2C: 0xD806C -> 0xD8200) and header CRC16 (0x15E).
  4. Hook TwlMain 60Hz loop at arm9+0x1172 (VA 0x02005172):
     BL 0x02005668 (00 f0 79 fa, empty bx lr stub) -> BL 0x02003600 (fe f7 45 fa)!
"""

from __future__ import annotations

import argparse
import hashlib
import shutil
import struct
import sys
from pathlib import Path

ARM9_FILE_OFF = 0x4000
ARM9_ORIG_SIZE = 0xD806C
ARM9_PATCHED_SIZE = 0xD8200
ARENA_HI_ARM9_OFF = 0x77358
ORIG_ARENA_HI = 0x023A83A0

MODULE_PARAMS_LIST_START_OFF = 0xFB0
MODULE_PARAMS_LIST_END_OFF = 0xFB4
ORIG_AUTOLOAD_LIST_START_VA = 0x020DBE10
ORIG_AUTOLOAD_LIST_END_VA = 0x020DC060
AUTOLOAD_PAYLOAD_END_OFF = 0xD7E10  # 0x020DBE10 - 0x02004000
AUTOLOAD_TABLE_BYTES = 0x250        # 37 * 16 bytes
MODULE_FOOTER_BYTES = 12            # 0xDEC00621 trailer (0xD8060..0xD806C)

COOP_ENTRY_VA = 0x02003600
COOP_ENTRY_SLOT_SIZE = 0x184        # 388 bytes (+ 16B autoload entry = 404B = 0x194 = 0xDC200 - 0xDC06C!)
COOP_HELPER_ARM9_OFF = 0xB57D4      # VA 0x023DAC14 (316 bytes free cave in Autoload[4])

FRAME_HOOK_ARM9_OFF = 0x1172        # VA 0x02005172 (TwlMain 60Hz loop)
FRAME_HOOK_ORIG_BYTES = bytes.fromhex("00f079fa")     # BL 0x02005668 (empty bx lr stub)
FRAME_HOOK_PATCHED_BYTES = bytes.fromhex("fef745fa")  # BL 0x02003600

# Compiled from tools/arm9_coop_engine.c via zig cc -target thumb-freestanding-eabi -mcpu=arm946e_s -mthumb -Oz
COOP_ENTRY_CODE = bytes.fromhex(
    "f0b581b03d4a11683d48814208d000210b00d1501b1dc02bfbd1106003205060"
    "d068401cd060374b0020187336480068364e0100314001246706b9425cd14569"
    "c16908003040b84256d16b20800008585161d561906101003140b94210d12c49"
    "411811622b494118516215231b02c31893622123c95c234b19722749405cd870"
    "28003040b84237d1244800682449884232d124480068244988422dd1286c0100"
    "3140b94228d1016ca94225d1c1690e40be4221d11e000b89ff2b1dd13473e823"
    "eb5a13868b8973810b8b03241c4034708b8f40240c5b5386cb8fd38694864b6c"
    "93638b6c1364cb6cd363ca6a521c531e9a417270d7f38efa01b0f0bd00380002"
    "3143424c44380002f41014020300c0ff008fffff0095ffff0412000000f61702"
    "f8b50d1c7468160208b50023"
)

COOP_HELPER_CODE = bytes.fromhex(
    "f0b585b002900120049000020c183b4b9d883f2100272268d20702d02289fe2a"
    "03d02418491ef6d13c00354e3078002803d0b088401b474247410195f58b002d"
    "05d1307f002801d0f02500e0e725002c0ad0002f02d0a089a84208d02949cc31"
    "20001c00884723000024002f43d070690390002801d158690390777803200090"
    "0740002c16d100201f4902008850121d242afbd1fe2008804d808f81f0888883"
    "3089c88303980862164b0298019a98470400124b154820400499490688421ad1"
    "f08831897289e08622876187a087e28740202152f06860640398a0643069e064"
    "208b00990840b84205d0094a200039001d0090472b001c6005b0f0bd2c380002"
    "5438000275681602043400020300c0ff8d701602"
)

assert len(COOP_ENTRY_CODE) <= COOP_ENTRY_SLOT_SIZE
assert len(COOP_HELPER_CODE) <= 316


def nds_crc16(data: bytes) -> int:
    crc = 0xFFFF
    for b in data:
        crc ^= b
        for _ in range(8):
            if crc & 1:
                crc = (crc >> 1) ^ 0xA001
            else:
                crc >>= 1
    return crc & 0xFFFF


def patch_nds_rom(src_rom: Path, dst_rom: Path) -> None:
    if src_rom.resolve() == dst_rom.resolve():
        raise ValueError("Refusing to overwrite source ROM in-place!")

    if not src_rom.is_file():
        raise FileNotFoundError(f"Source ROM not found: {src_rom}")

    # Copy full 469 MB ROM cleanly first (fast OS copy), then patch ARM9 in place inside dst_rom
    dst_rom.parent.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(src_rom, dst_rom)

    with dst_rom.open("r+b") as f:
        hdr = bytearray(f.read(512))
        game_code = hdr[12:16].decode("ascii", "replace")
        arm9_off, arm9_entry, arm9_ram, arm9_sz = struct.unpack_from("<4I", hdr, 0x20)
        ov9_off = struct.unpack_from("<I", hdr, 0x50)[0]

        if game_code != "IREO":
            raise ValueError(f"Unsupported GameCode: {game_code} (expected IREO)")
        if arm9_off != ARM9_FILE_OFF or arm9_sz != ARM9_ORIG_SIZE:
            raise ValueError(f"Unexpected ARM9 header: off=0x{arm9_off:X} sz=0x{arm9_sz:X}")
        if ov9_off < ARM9_FILE_OFF + ARM9_PATCHED_SIZE:
            raise ValueError(f"Not enough padding before ov9_off=0x{ov9_off:X}")

        f.seek(arm9_off)
        arm9 = bytearray(f.read(ARM9_ORIG_SIZE))
        arm9.extend(b"\x00" * (ARM9_PATCHED_SIZE - ARM9_ORIG_SIZE))

        # Sanity checks before patching
        cur_arena = struct.unpack_from("<I", arm9, ARENA_HI_ARM9_OFF)[0]
        if cur_arena != ORIG_ARENA_HI:
            raise ValueError(f"Unexpected ArenaHi 0x{cur_arena:08X}")
        if bytes(arm9[FRAME_HOOK_ARM9_OFF : FRAME_HOOK_ARM9_OFF + 4]) != FRAME_HOOK_ORIG_BYTES:
            raise ValueError("Unexpected original frame hook bytes at 0x02005172")
        ls_va, le_va = struct.unpack_from("<2I", arm9, MODULE_PARAMS_LIST_START_OFF)
        if ls_va != ORIG_AUTOLOAD_LIST_START_VA or le_va != ORIG_AUTOLOAD_LIST_END_VA:
            raise ValueError(f"Unexpected ModuleParams autoload list: 0x{ls_va:08X}..0x{le_va:08X}")

        # 1. Keep ArenaHi untouched (0x023A83A0) so Gen 5 GFL_HeapInit retains 100% of its master heap.

        # 2. Write .helper into Autoload[4] free cave (VA 0x023DAC14)
        arm9[COOP_HELPER_ARM9_OFF : COOP_HELPER_ARM9_OFF + len(COOP_HELPER_CODE)] = COOP_HELPER_CODE

        # 3. Shift Autoload table (37 entries = 0x250B) + 12B module footer forward and insert Autoload[37] payload!
        orig_table = bytes(arm9[AUTOLOAD_PAYLOAD_END_OFF : AUTOLOAD_PAYLOAD_END_OFF + AUTOLOAD_TABLE_BYTES])
        orig_footer = bytes(
            arm9[
                AUTOLOAD_PAYLOAD_END_OFF + AUTOLOAD_TABLE_BYTES :
                AUTOLOAD_PAYLOAD_END_OFF + AUTOLOAD_TABLE_BYTES + MODULE_FOOTER_BYTES
            ]
        )
        assert orig_footer[:4] == b"\x21\x06\xc0\xde"

        entry_padded = COOP_ENTRY_CODE + b"\x00" * (COOP_ENTRY_SLOT_SIZE - len(COOP_ENTRY_CODE))
        new_autoload_entry = struct.pack("<4I", COOP_ENTRY_VA, COOP_ENTRY_SLOT_SIZE, 0, 0)

        pos = AUTOLOAD_PAYLOAD_END_OFF
        arm9[pos : pos + COOP_ENTRY_SLOT_SIZE] = entry_padded
        pos += COOP_ENTRY_SLOT_SIZE
        arm9[pos : pos + AUTOLOAD_TABLE_BYTES] = orig_table
        pos += AUTOLOAD_TABLE_BYTES
        arm9[pos : pos + 16] = new_autoload_entry
        pos += 16
        arm9[pos : pos + MODULE_FOOTER_BYTES] = orig_footer
        pos += MODULE_FOOTER_BYTES
        assert pos == ARM9_PATCHED_SIZE

        # Update _start_ModuleParams autoload_list_start & autoload_list_end
        struct.pack_into(
            "<2I",
            arm9,
            MODULE_PARAMS_LIST_START_OFF,
            ORIG_AUTOLOAD_LIST_START_VA + COOP_ENTRY_SLOT_SIZE,
            ORIG_AUTOLOAD_LIST_END_VA + COOP_ENTRY_SLOT_SIZE + 16,
        )

        # 4. Patch TwlMain 60Hz loop 0x02005172: BL 0x02005668 -> BL 0x02003600
        arm9[FRAME_HOOK_ARM9_OFF : FRAME_HOOK_ARM9_OFF + 4] = FRAME_HOOK_PATCHED_BYTES

        # 5. Update NDS header arm9_size & recompute header CRC16 (0x15E)
        struct.pack_into("<I", hdr, 0x2C, ARM9_PATCHED_SIZE)
        hdr_crc = nds_crc16(bytes(hdr[:0x15E]))
        struct.pack_into("<H", hdr, 0x15E, hdr_crc)

        f.seek(0)
        f.write(hdr)
        f.seek(arm9_off)
        f.write(arm9)

    print(f"[OK] Patched ROM written to {dst_rom} ({dst_rom.stat().st_size:,} bytes)")
    print(f"     ArenaHi=0x{ORIG_ARENA_HI:08X} (untouched) Entry=0x{COOP_ENTRY_VA:08X} ({len(COOP_ENTRY_CODE)}B) Helper=0x023DAC14 ({len(COOP_HELPER_CODE)}B) HeaderCRC16=0x{hdr_crc:04X}")


def main() -> int:
    repo = Path(__file__).resolve().parent.parent
    parser = argparse.ArgumentParser(description="Patch Pokemon Legend Black 2 ROM with native ARM9 Co-op Engine")
    parser.add_argument(
        "--src",
        type=Path,
        default=repo / "Pokemon.Legend.Black.2.Beta.4.0.2.nds",
        help="Original unmodified ROM path",
    )
    parser.add_argument(
        "--out",
        type=Path,
        default=repo / "Pokemon.Legend.Black.2.Coop.nds",
        help="Output patched Co-op ROM path",
    )
    args = parser.parse_args()
    patch_nds_rom(args.src, args.out)
    return 0


if __name__ == "__main__":
    sys.exit(main())
