#!/usr/bin/env python3
"""
Non-destructive verifier & Co-op ArenaHi patcher for Pokemon.Legend.Black.2.Beta.4.0.2.nds.

Usage:
  uv run python tools/rom_coop_patcher.py --verify Pokemon.Legend.Black.2.Beta.4.0.2.nds
  uv run python tools/rom_coop_patcher.py --patch Pokemon.Legend.Black.2.Beta.4.0.2.nds --out build/legend_coop.nds
"""

from __future__ import annotations

import argparse
import hashlib
import shutil
import struct
import sys
from pathlib import Path

EXPECTED_GAME_CODE = "IREO"
EXPECTED_TITLE_PREFIX = "LEGEND B2"
ARM9_RAM_BASE = 0x02004000
ARENA_HI_ARM9_OFF = 0x00077358
ORIGINAL_ARENA_HI = 0x023A83A0
COOP_MAILBOX_RAM = 0x023A7800

GET_LEVEL_CAP_ARM9_OFF = 0x000BB008
GET_LEVEL_CAP_RAM = 0x023BFC8C
LEVEL_CAP_TABLE_ARM9_OFF = 0x000BB190
LEVEL_CAP_TABLE_RAM = 0x023BFE14
EXPECTED_BADGE_CAPS = [13, 22, 30, 36, 45, 52, 64, 66]

EVENT_WORK_SIZE_ARM9_OFF = 0x00015198  # 0x02019198 - 0x02004000
EXPECTED_EVENT_WORK_SIZE = 0x04DE

TWL_AUTOLOAD_LIST_ARM9_OFF = 0x020DBE10 - ARM9_RAM_BASE
TWL_AUTOLOAD_END_ARM9_OFF = 0x020DC060 - ARM9_RAM_BASE


def verify_rom(rom_path: Path) -> dict:
    if not rom_path.is_file():
        raise FileNotFoundError(f"ROM not found: {rom_path}")

    with rom_path.open("rb") as f:
        hdr = f.read(512)
        if len(hdr) < 512:
            raise ValueError("ROM file is smaller than 512 bytes")

        title = hdr[0:12].decode("ascii", "replace").strip("\x00 ")
        game_code = hdr[12:16].decode("ascii", "replace")
        unit_code = hdr[0x12]
        arm9_off, arm9_entry, arm9_ram, arm9_sz = struct.unpack_from("<4I", hdr, 0x20)
        ov9_off, ov9_sz = struct.unpack_from("<2I", hdr, 0x50)

        if game_code != EXPECTED_GAME_CODE:
            raise ValueError(f"Expected GameCode {EXPECTED_GAME_CODE}, got {game_code}")
        if not title.startswith(EXPECTED_TITLE_PREFIX):
            raise ValueError(f"Expected Title starting with {EXPECTED_TITLE_PREFIX!r}, got {title!r}")
        if arm9_ram != ARM9_RAM_BASE:
            raise ValueError(f"Unexpected ARM9 load address: 0x{arm9_ram:08X}")

        f.seek(arm9_off)
        arm9 = f.read(arm9_sz)

        # Verify TWL Autoload count (37 x 16-byte entries)
        autoload_bytes = TWL_AUTOLOAD_END_ARM9_OFF - TWL_AUTOLOAD_LIST_ARM9_OFF
        autoload_count = autoload_bytes // 16
        if autoload_bytes % 16 != 0 or autoload_count != 37:
            raise ValueError(f"Unexpected TWL Autoload table count: {autoload_count}")

        # Verify GetCurrentLevelCap prologue (PUSH {r4-r6, lr}; MOVS r4, #100) and table
        cap_prologue = struct.unpack_from("<2H", arm9, GET_LEVEL_CAP_ARM9_OFF)
        if cap_prologue != (0xB570, 0x2464):
            raise ValueError(f"Unexpected GetCurrentLevelCap prologue: {[hex(x) for x in cap_prologue]}")

        flag_kyurem_lit = struct.unpack_from("<I", arm9, GET_LEVEL_CAP_ARM9_OFF + 0x5C)[0]
        table_ptr_lit = struct.unpack_from("<I", arm9, GET_LEVEL_CAP_ARM9_OFF + 0x60)[0]
        if flag_kyurem_lit != 0x0375:
            raise ValueError(f"Expected Kyurem flag literal 0x0375, got 0x{flag_kyurem_lit:X}")
        if table_ptr_lit != LEVEL_CAP_TABLE_RAM:
            raise ValueError(f"Expected LevelCap table pointer 0x{LEVEL_CAP_TABLE_RAM:08X}, got 0x{table_ptr_lit:08X}")

        badge_caps = list(arm9[LEVEL_CAP_TABLE_ARM9_OFF : LEVEL_CAP_TABLE_ARM9_OFF + 8])
        if badge_caps != EXPECTED_BADGE_CAPS:
            raise ValueError(f"Badge level cap table mismatch: {badge_caps}")

        # Verify EventWork_Size literal 0x04DE
        ev_size = struct.unpack_from("<H", arm9, EVENT_WORK_SIZE_ARM9_OFF)[0]
        if ev_size != EXPECTED_EVENT_WORK_SIZE:
            raise ValueError(f"Expected EventWork size 0x{EXPECTED_EVENT_WORK_SIZE:04X}, got 0x{ev_size:04X}")

        # Verify ArenaHi literal (original 0x023A83A0, legacy 0x023A7800/0x023A7000, or full ARM9 Co-op 0x0237F000)
        arena_hi = struct.unpack_from("<I", arm9, ARENA_HI_ARM9_OFF)[0]
        if arena_hi not in (ORIGINAL_ARENA_HI, COOP_MAILBOX_RAM, 0x023A7000, 0x0237F000):
            raise ValueError(f"Unexpected ArenaHi literal: 0x{arena_hi:08X}")

        # Verify custom overlays OV9[169], OV9[339], OV9[340], OV9[341]
        f.seek(ov9_off)
        ov9_table = f.read(ov9_sz)
        ov9_count = ov9_sz // 32
        custom_overlays = {}
        for oid in (169, 339, 340, 341):
            _, oram, orsz, obss, _, _, _, oflg = struct.unpack_from("<8I", ov9_table, oid * 32)
            custom_overlays[oid] = (oram, orsz, obss, oflg)

        if custom_overlays[169][0] != 0x06898020:
            raise ValueError(f"OV9[169] unexpected RAM base: 0x{custom_overlays[169][0]:08X}")

    sha256 = hashlib.sha256()
    with rom_path.open("rb") as f:
        while chunk := f.read(1024 * 1024):
            sha256.update(chunk)

    return {
        "title": title,
        "game_code": game_code,
        "unit_code": unit_code,
        "sha256": sha256.hexdigest(),
        "arm9_off": arm9_off,
        "arm9_sz": arm9_sz,
        "autoload_count": autoload_count,
        "ov9_count": ov9_count,
        "custom_overlays": custom_overlays,
        "badge_caps": badge_caps,
        "event_work_size": ev_size,
        "arena_hi": arena_hi,
    }


def patch_rom_copy(in_rom: Path, out_rom: Path) -> None:
    if in_rom.resolve() == out_rom.resolve():
        raise ValueError("Refusing to overwrite source ROM in-place; specify a different --out path.")

    info = verify_rom(in_rom)
    out_rom.parent.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(in_rom, out_rom)

    patch_offset = info["arm9_off"] + ARENA_HI_ARM9_OFF
    with out_rom.open("r+b") as f:
        f.seek(patch_offset)
        cur = struct.unpack("<I", f.read(4))[0]
        if cur != ORIGINAL_ARENA_HI:
            raise ValueError(f"Expected ArenaHi 0x{ORIGINAL_ARENA_HI:08X} before patch, found 0x{cur:08X}")
        f.seek(patch_offset)
        f.write(struct.pack("<I", COOP_MAILBOX_RAM))


def main() -> int:
    parser = argparse.ArgumentParser(description="Pokemon Legend Black 2 ROM verifier & Co-op ArenaHi patcher")
    parser.add_argument("--verify", type=Path, help="Verify ROM binary layout without modifying it")
    parser.add_argument("--patch", type=Path, help="Source ROM to copy and apply Co-op ArenaHi patch to")
    parser.add_argument("--out", type=Path, help="Destination path for patched ROM copy")
    args = parser.parse_args()

    if args.verify:
        info = verify_rom(args.verify)
        print(f"VERIFIED OK: {args.verify.name}")
        print(f"  Title={info['title']} GameCode={info['game_code']} UnitCode=0x{info['unit_code']:02X}")
        print(f"  SHA256={info['sha256']}")
        print(f"  ARM9: off=0x{info['arm9_off']:X} size=0x{info['arm9_sz']:X} TWL_Autoloads={info['autoload_count']} OV9={info['ov9_count']}")
        print(f"  GetCurrentLevelCap=0x{GET_LEVEL_CAP_RAM:08X} Table=0x{LEVEL_CAP_TABLE_RAM:08X}")
        print(f"  BadgeCaps={info['badge_caps']}")
        print("  Post8BadgeCaps=(69, 79@0x0375, 100@0x0960)")
        print(f"  EventWorkSize=0x{info['event_work_size']:04X}")
        print(f"  ArenaHi=0x{info['arena_hi']:08X}")
        return 0

    if args.patch:
        if not args.out:
            parser.error("--out is required with --patch")
        patch_rom_copy(args.patch, args.out)
        patched = verify_rom(args.out)
        print(f"PATCHED OK: {args.out} (ArenaHi=0x{patched['arena_hi']:08X}, LBC1 reserved 0x{COOP_MAILBOX_RAM:08X}..0x{ORIGINAL_ARENA_HI-1:08X})")
        return 0

    parser.print_help()
    return 1


if __name__ == "__main__":
    sys.exit(main())
