#!/usr/bin/env python3
"""
Compiles tools/arm9_coop_battle.c into raw ARM9 Thumb machine code linked at VA 0x02002800
(max 1920 bytes, leaving 0x02002F80..0x02002FFF free for COOP_RX_ACTION_COPY_ADDR).
Entry vector table at 0x02002800:
  +0x00 (Thumb 0x02002801): coop_event_battle_main_wrap
  +0x04 (Thumb 0x02002805): coop_remote_battle_launch
  +0x08 (Thumb 0x02002809): coop_btl_seed_hook
  +0x0C (Thumb 0x0200280D): coop_adapter_return_hook
  +0x10 (Thumb 0x02002811): coop_pvp_client1_create
"""
import os
import subprocess
import sys
from pathlib import Path

SCRATCH = Path(r"C:\Users\thai1\.gemini\antigravity\brain\ceb1b12c-a005-4fbf-89d9-304af5beb9a9\scratch")
REPO = Path(r"c:\Users\thai1\OneDrive\Máy tính\prroject")
ZIG_EXE = Path(r"C:\Users\thai1\AppData\Local\uv\cache\archive-v0\58YzOyBzid-P8Lf8\Lib\site-packages\ziglang\zig.exe")

os.environ["ZIG_GLOBAL_CACHE_DIR"] = str(SCRATCH / "zig-global-cache")
os.environ["ZIG_LOCAL_CACHE_DIR"] = str(SCRATCH / "zig-local-cache")
os.environ["TMP"] = str(SCRATCH / "zig-tmp")
os.environ["TEMP"] = str(SCRATCH / "zig-tmp")

ld_script = SCRATCH / "arm9_battle.ld"
ld_script.write_text("""
ENTRY(coop_battle_vectors)
SECTIONS {
    .battle 0x02002800 : {
        *(.vectors)
        *(.text*)
        *(.rodata*)
    }
    /DISCARD/ : { *(.ARM.*) *(.comment) *(.note*) }
}
""")

obj_path = SCRATCH / "arm9_coop_battle.o"
elf_path = SCRATCH / "arm9_coop_battle.elf"
bin_path = SCRATCH / "arm9_coop_battle.bin"

c_cmd = [
    str(ZIG_EXE), "cc",
    "-target", "thumb-freestanding-eabi",
    "-mcpu=arm946e_s", "-mthumb", "-Oz",
    "-ffreestanding", "-fno-builtin", "-fno-stack-protector", "-fno-exceptions",
    "-c", str(REPO / "tools" / "arm9_coop_battle.c"),
    "-o", str(obj_path),
]
p = subprocess.run(c_cmd, capture_output=True, text=True, cwd=str(SCRATCH / "zig-local-cache"))
if p.returncode != 0:
    print("COMPILE ERROR:\n", p.stderr)
    sys.exit(p.returncode)

l_cmd = [
    str(ZIG_EXE), "ld.lld",
    "-T", str(ld_script),
    "--gc-sections", "-e", "coop_battle_vectors",
    str(obj_path), "-o", str(elf_path),
]
p = subprocess.run(l_cmd, capture_output=True, text=True, cwd=str(SCRATCH / "zig-local-cache"))
if p.returncode != 0:
    print("LINK ERROR:\n", p.stderr)
    sys.exit(p.returncode)

p = subprocess.run(
    [str(ZIG_EXE), "objcopy", "-O", "binary", "-j", ".battle", str(elf_path), str(bin_path)],
    capture_output=True, text=True, cwd=str(SCRATCH / "zig-local-cache"),
)
if p.returncode != 0:
    print("OBJCOPY ERROR:\n", p.stderr)
    sys.exit(p.returncode)

b = bin_path.read_bytes()
print(f"Section .battle : {len(b):4d} / 1920 bytes")
if len(b) > 1920:
    print("ERROR: .battle exceeds 1920 bytes!")
    sys.exit(1)

# Emit a clean C++ header for CoopMemoryBridge
hdr = REPO / "core" / "include" / "CoopBattleArm9Blob.h"
lines = [
    "#pragma once",
    "#include <cstdint>",
    "#include <array>",
    "",
    "namespace legend {",
    f"// Compiled from tools/arm9_coop_battle.c linked at VA 0x02002800 ({len(b)} bytes)",
    f"static constexpr uint32_t kCoopBattleCodeRamAddr = 0x02002800u;",
    f"static constexpr std::array<uint8_t, {len(b)}> kCoopBattleArm9Code = {{",
]
for i in range(0, len(b), 16):
    chunk = b[i:i+16]
    lines.append("    " + ", ".join(f"0x{x:02x}" for x in chunk) + ",")
lines.append("};")
lines.append("} // namespace legend")
lines.append("")
hdr.write_text("\n".join(lines), encoding="utf-8")
print(f"Wrote {hdr}")
