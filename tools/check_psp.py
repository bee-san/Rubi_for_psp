#!/usr/bin/env python3
"""The PSP build's gates (docs/design.md §14): what a built module imports, that no newlib is linked in, and the
stack frames gcc reports (-fstack-usage).

  python3 tools/check_psp.py --module resident build/psp/release/rubi.elf --su plugin [--nm psp-nm]
"""
import argparse
import shutil
import subprocess
import sys
from pathlib import Path

# The libraries each module may import. Kernel modules use kernel exports only: a *ForUser library or a user
# library would be the game's API, and some of them take the game's memory.
ALLOWED = {
    "resident": {
        "IoFileMgrForKernel", "SysMemForKernel", "SysclibForKernel", "ThreadManForKernel", "ModuleMgrForKernel",
        "LoadCoreForKernel", "UtilsForKernel", "InterruptManagerForKernel", "KDebugForKernel", "StdioForKernel",
        "SystemCtrlForKernel", "sceCtrl_driver", "sceDisplay_driver", "scePower_driver", "sceReg_driver",
        "sceGe_driver", "sceSyscon_driver", "sceImpose_driver", "LoadExecForKernel",
    },
}
ALLOWED["ui"] = ALLOWED["resident"]
NEWLIB = {"malloc", "_malloc_r", "free", "_free_r", "printf", "_printf_r", "sprintf", "fopen", "_sbrk", "sbrk",
          "_sbrk_r", "__sinit", "_impure_ptr"}
FRAME_MAX = {"resident": 1024, "ui": 4096}
# The syslib exports the module manager reads (NIDs: the first 4 bytes of SHA-1 of the name, little-endian):
# module_start, module_stop, module_info, module_start_thread_parameter. A link with --gc-sections drops them.
SYSLIB_NIDS = {"module_start": 0xD632ACDB, "module_stop": 0xCEE8593C, "module_info": 0xF01D73A7,
               "module_start_thread_parameter": 0x0F7C276C}


def symbols(nm: str, elf: Path) -> dict:
    out = subprocess.run([nm, str(elf)], check=True, capture_output=True, text=True).stdout
    syms = {}
    for line in out.splitlines():
        parts = line.split()
        if len(parts) >= 2:
            syms[parts[-1]] = parts[-2]
    return syms


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--module", nargs=2, action="append", metavar=("NAME", "ELF"), required=True)
    ap.add_argument("--su", action="append", default=[], help="directory with the module's .su files")
    ap.add_argument("--nm", default=shutil.which("psp-nm") or "psp-nm")
    args = ap.parse_args()
    errors = []
    for name, elf in args.module:
        syms = symbols(args.nm, Path(elf))
        prx = Path(elf).with_suffix(".prx")
        blob = prx.read_bytes() if prx.exists() else Path(elf).read_bytes()
        for export, nid in SYSLIB_NIDS.items():
            if nid.to_bytes(4, "little") not in blob:
                errors.append(f"{name}: {prx.name if prx.exists() else elf} does not export {export} (NID 0x{nid:08X})")
        libs = sorted(s[len("__stub_module_"):] for s in syms if s.startswith("__stub_module_"))
        print(f"  {name} ({elf}) imports: {', '.join(libs) or 'nothing'}")
        for lib in libs:
            if lib not in ALLOWED[name]:
                errors.append(f"{name}: imports {lib}, which is not allowed for this module")
        for s in sorted(NEWLIB & set(syms)):
            if syms[s] in ("T", "t", "D", "d", "B", "b"):
                errors.append(f"{name}: defines {s}: newlib is linked in (kernel modules use the kernel's libc)")
        limit = FRAME_MAX[name]
        biggest = (0, "")
        for d in args.su:
            for su in sorted(Path(d).rglob("*.su")):
                for line in su.read_text().splitlines():
                    parts = line.rsplit(None, 2)
                    if len(parts) != 3:
                        continue
                    where, size, kind = parts
                    size = int(size)
                    if "dynamic" in kind:
                        errors.append(f"{name}: {where}: a dynamic stack frame ({kind})")
                    if size > limit:
                        errors.append(f"{name}: {where}: a {size} B stack frame, over {limit} B")
                    biggest = max(biggest, (size, where))
        if args.su:
            print(f"  {name}: biggest stack frame {biggest[0]} B ({biggest[1]}), limit {limit} B")
    for e in errors:
        print(f"ERROR {e}")
    print("psp checks: " + ("FAIL" if errors else "PASS"))
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main())
