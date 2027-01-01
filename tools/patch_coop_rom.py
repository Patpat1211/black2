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
    "f0b583b04d4e31684d48814208d000210a00b150121dc02afbd1306004207060"
    "f068401cf06047490020087346490b68464c1a00224001214d06aa427cd15a69"
    "0292df693b002340ab4275d10a020192bb18ac229b587761029af261b3611a00"
    "2240aa4210d13a4a9a183262394a9a18726215273f02df19b7622127d25d314f"
    "3a72354a9a5cfa70029a2240aa4253d1324a1268324b9a424ed1324a1268324b"
    "9a4249d1029a176c3a002240aa4243d13a6c029b9a423fd1fa691440ac423bd1"
    "150040232a58d20703d02c182289ff2a04d0019a80185b1ef4d12de0002c2bd0"
    "18480173e8200299085a30861f490a88904204d008801e4988471e490880a089"
    "104a5081208b032101401170a08f7086e08ff0864020205ab086606cb063a06c"
    "3064e06cf063e06a401c411e8841507038002900d7f36efa03b0f0bd00380002"
    "3143424c44380002f41014020300c0ff008fffff0095ffff0412000000f61702"
    "f8b50d1c7468160208b500230034000295880102b8380002"
)

COOP_HELPER_CODE = bytes.fromhex(
    "f0b585b00c000390402001252a0200212368db0702d02389fe2b03d0a418401e"
    "f6d10c003d4a1678d78b002f05d1107f002801d0f02700e0e7273949002c0bd0"
    "002e02d0a089b84209d03649cc31200014008847324922000024002e54d05369"
    "002b00d14b69507803263040049068062d4d002c30d100960190029300202b49"
    "02008b18d860121d242afad1fe208881cf8104980883214ad088088510894885"
    "0298c8620c3100221e4b0398984704002840019988420bd11d20c00121680143"
    "21600098c004616801430198616000e00800124a1249029b2540854214d12068"
    "0f00042188432060d068104908604b60106988600e4b20001500049a9847a978"
    "0c4a2000904739000c600b480168002901d0401d804705b0f0bdc04654380002"
    "2c380002756816020300c0ff04340002cd7b1602f570160200280002"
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
