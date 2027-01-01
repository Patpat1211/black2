#!/usr/bin/env python3
"""
Compiles tools/arm9_coop_engine.c into raw ARM9 Thumb machine code for:
  - .entry  -> VA 0x02003600 (max 388 bytes, Autoload[37])
  - .helper -> VA 0x023DAC14 (max 316 bytes, Autoload[4] free cave at arm9+0xB57D4)
Outputs verified hex blobs + C++ header/source snippet for CoopRomPatcher & patch_coop_rom.py!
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

ld_script = SCRATCH / "arm9_coop.ld"
ld_script.write_text("""
ENTRY(coop_arm9_on_frame)
SECTIONS {
    .entry 0x02003600 : {
        *(.entry)
        *(.text*)
        *(.rodata*)
    }
    .helper 0x023DAC14 : {
        *(.helper)
    }
    /DISCARD/ : { *(.ARM.*) *(.comment) *(.note*) }
}
""")

obj_path = SCRATCH / "arm9_coop_engine.o"
elf_path = SCRATCH / "arm9_coop_engine.elf"
entry_bin = SCRATCH / "arm9_coop_entry.bin"
helper_bin = SCRATCH / "arm9_coop_helper.bin"

c_cmd = [
    str(ZIG_EXE), "cc",
    "-target", "thumb-freestanding-eabi",
    "-mcpu=arm946e_s", "-mthumb", "-Oz",
    "-ffreestanding", "-fno-builtin", "-fno-stack-protector", "-fno-exceptions",
    "-c", str(REPO / "tools" / "arm9_coop_engine.c"),
    "-o", str(obj_path),
]
p = subprocess.run(c_cmd, capture_output=True, text=True, cwd=str(SCRATCH / "zig-local-cache"))
if p.returncode != 0:
    print("COMPILE ERROR:\n", p.stderr)
    sys.exit(p.returncode)

l_cmd = [
    str(ZIG_EXE), "ld.lld",
    "-T", str(ld_script),
    "--gc-sections", "-e", "coop_arm9_on_frame",
    str(obj_path), "-o", str(elf_path),
]
p = subprocess.run(l_cmd, capture_output=True, text=True, cwd=str(SCRATCH / "zig-local-cache"))
if p.returncode != 0:
    print("LINK ERROR:\n", p.stderr)
    sys.exit(p.returncode)

for sec, out_p, max_sz in [(".entry", entry_bin, 388), (".helper", helper_bin, 316)]:
    p = subprocess.run(
        [str(ZIG_EXE), "objcopy", "-O", "binary", "-j", sec, str(elf_path), str(out_p)],
        capture_output=True, text=True, cwd=str(SCRATCH / "zig-local-cache"),
    )
    if p.returncode != 0:
        print(f"OBJCOPY {sec} ERROR:\n", p.stderr)
        sys.exit(p.returncode)
    b = out_p.read_bytes()
    print(f"Section {sec:8s}: {len(b):3d} / {max_sz} bytes")
    print(f"  HEX: {b.hex()}")
    cpp_bytes = ",".join(f"0x{x:02x}" for x in b)
    print(f"  CPP({len(b)}): {cpp_bytes}")
    if len(b) > max_sz:
        print(f"ERROR: {sec} exceeds {max_sz} bytes!")
        sys.exit(1)
