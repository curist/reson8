# SPDX-License-Identifier: MPL-2.0
"""LLVM's disassembly must stay visible to the firmware's own safety checks (tools/build.py).

The checks read JieLi's objdump form: a function's symbols at their own lines, branches to relative targets, and
absolute constants as `<immediate>`. llvm-objdump prints function headers with an address and lower-case symbol
names, and calls/gotos with a signed offset, so `llvm_disassembly()` rewrites them into that form; an empty
disassembly must never pass a check (a build that lost its disassembly would "pass" every one of them).
Run from the repository root:
  python3 tests/llvm_disassembly_test.py
"""
import importlib.util
import re
from pathlib import Path

spec = importlib.util.spec_from_file_location("fm1_build", Path(__file__).resolve().parents[1] / "tools/build.py")
build = importlib.util.module_from_spec(spec)
spec.loader.exec_module(build)

SYMS = ("02000120 g F .text 0 _start\n"
        "01c08000 g .bss 0 _bss_end\n"
        "01c20000 g .pool 0 _pool_start\n01c20000 g .pool 0 _pool_end\n")
RAM = " 1c00000: 80 00 \trts\n"
fails = []


def ok(cond, what):
    print(("  ok   " if cond else "  FAIL ") + what)
    if not cond:
        fails.append(what)


def main():
    build.CONF = {}
    # the regions the size checks measure against (a linker script's: origin, length)
    build.LAYOUT = {"RAMTEXT": (0x01C20000, 24 * 1024), "RAM": (0x01C26000, 20 * 1024),
                    "POOL": (0x01C2B000, 200 * 1024)}

    # a function header and a relative call: the checks need both the symbol line and an absolute target
    raw = "02000120 <_start>:\n 2000120: 04 81 80 00  \tcall -8\n"
    dis = build.llvm_disassembly(raw)
    ok("_start:" in dis, "the function's name stands at its line")
    ok("<target: 0200011c >" in dis, "a relative call becomes an absolute target the checks can read")
    ok(build.LINE.match(dis.splitlines()[1]) is not None, "the instruction line matches the checks' pattern")

    # a call to a named function: JieLi's objdump annotates it with the target, and boot_pack's dependency check
    # reads the symbol out of that annotation (base/tools/boot_pack.py)
    raw = "02034618 <boot_rc>:\n 2034618: 80 ea 3b 01  \tcall 630 <boot_rc_bit>\n"
    dis = build.llvm_disassembly(raw)
    ok("call 630 <boot_rc_bit : 02034892 >" in dis, "a named call reads as JieLi's objdump prints it")
    ok(re.search(r"(?:\bcall|\bgoto) -?\d+ <([\w.]+)(?:\+[^ :]+)? :", dis) is not None,
       "the boot decoder's dependency check resolves the call's symbol")

    # an absolute constant kept in a register and then used as an address: marked, and the ROM check refuses it
    raw = ("02000120 <load>:\n 2000120: 00 00 00 00 00 00 \tr0 = -4194304\n"
           " 2000126: 04 00 \tr1 = [r0+4]\n")
    dis = build.llvm_disassembly(raw)
    ok("<immediate>" in dis, "a constant is marked as an immediate")
    errors, _ = build.check(bytes.fromhex("04818000"), SYMS, dis, RAM)
    ok(any("reference to ROM address 0xffc00000" in e for e in errors), "the ROM check still sees the constant")

    # JieLi's tool names -> the LLVM package's binaries (the names fm1-base's build.py actually asks for)
    for name, want in (("pi32v2/bin/clang", "bin/clang"), ("pi32v2/bin/ld", "bin/ld.lld"),
                       ("common/bin/objdump", "bin/llvm-objdump"), ("common/bin/objcopy", "bin/llvm-objcopy"),
                       ("common/bin/llvm-ar", "bin/llvm-ar"), ("common/bin/llvm-nm", "bin/llvm-nm"),
                       ("common/bin/llvm-link", "bin/llvm-link"), ("common/bin/llvm-readelf", "bin/llvm-readelf")):
        ok(build.llvm_tool_name(name) == want, f"{name} runs as {want}")

    # (RESON-8) RAM code that leaves for the flash with a jump, not a call: a tail call, or a piece the machine outliner
    # took out of it. The second core's code may, but not to an outlined piece: size_fns.py marks it nooutline
    app = build.llvm_disassembly("02000120 <_start>:\n 2000120: 04 81 80 00  \tcall -8\n")
    syms = SYMS + ("01c00000 g .ram_text 0 _rt_start\n01c00100 g .ram_text 0 _rt_end\n"
                   "01c00080 g .ram_text 0 _c1_start\n01c00100 g .ram_text 0 _c1_end\n")

    def ram_errors(*lines):
        errors, _ = build.check(bytes.fromhex("04818000"), syms, app, RAM + "\n".join(lines) + "\n")
        return [e for e in errors if e.startswith(".ram_text")]
    ok(not ram_errors(" 1c00002: 80 00 80 00 \tgoto 4 <fl_a+0x8 : 01c0000a >"), "RAM code may jump within the RAM")
    ok(ram_errors(" 1c00002: 80 00 80 00 \tgoto 4 <ui_x : 02004000 >"), "the flash driver's jump into the flash is refused")
    ok(ram_errors(" 1c00002: 80 00 80 00 \tif (r0 == 0) goto 4 <ui_x : 02004000 >"), "a conditional one too")
    ok(not ram_errors(" 1c00082: 80 00 80 00 \tgoto 4 <job : 02004000 >"), "the second core's RAM code may")
    ok(ram_errors(" 1c00082: 80 00 80 00 \tcall 4 <OUTLINED_FUNCTION_2_5 : 02004000 >"),
       "but no RAM code goes to an outlined piece")

    # an empty disassembly cannot pass anything
    errors, _ = build.check(bytes.fromhex("04818000"), SYMS, "", "")
    ok(any("no disassembled app instructions" in e for e in errors), "an empty app disassembly fails")
    ok(any("no disassembled RAM instructions" in e for e in errors), "an empty RAM disassembly fails")


if __name__ == "__main__":
    main()
    raise SystemExit(1 if fails else 0)
