# SPDX-License-Identifier: MPL-2.0
"""tools/c1_stack.py, the second core's stack, on a made-up disassembly and IR: CPU1's loop reaches its jobs through the
mailbox's pointer, a job reaches a flash function through a far call's pointer (size_fns.py's @far.*), and the deepest
chain is counted with no list naming either; a call the IR's flow cannot follow, or a function with an indirect call
and no IR, still counts every taken function and fails unless waived; a recursion off CPU1's tree is not CPU1's."""
import importlib.util
import re
from pathlib import Path
import unittest

spec = importlib.util.spec_from_file_location("c1_stack", Path(__file__).resolve().parents[2] / "tools/c1_stack.py")
c1 = importlib.util.module_from_spec(spec)
spec.loader.exec_module(c1)


def dis(funcs, flash=0x2000000, ram=0x1C00000):
    """{name: [instruction or (bytes, instruction), ...]} -> (objdump -d's text, {name: address}); a name starting
    'ram:' goes in .ram_text, after the flash's .text and below it, as the build lays them out"""
    at, pc = {}, {"t": flash, "r": ram}
    for f, lines in funcs.items():
        k = "r" if f.startswith("ram:") else "t"
        at[f.removeprefix("ram:")] = pc[k]
        pc[k] += 4 * (len(lines) + 1) + 0x100
    out = []
    for sec, k in ((".text", "t"), (".ram_text", "r")):
        out.append(f"Disassembly of section {sec}:")
        for f, lines in funcs.items():
            if ("r" if f.startswith("ram:") else "t") != k:
                continue
            name = f.removeprefix("ram:")
            out.append(name + ":")
            a = at[name]
            for ln in lines + ["rts"]:
                raw, text = ln if isinstance(ln, tuple) else ("00 00 00 00", ln)
                for n, x in at.items():
                    text = text.replace(f"<{n}>", f"<{n} : {x:x} >")
                text = text.replace("TAB", str(a + 12))     # (the table's words just after its goto r)
                out.append(f" {a:x}:    {raw} \t{text}")
                a += len(raw.split())
    return "\n".join(out) + "\n", at


def layout_of(text, tables=(), words=()):
    """a layout dict from dis's text: tables [(name, start)], words [(address, value)]"""
    sd = c1.stack_depth
    sections, raw, funcs, fn, sec = {}, [], [], None, ".text"
    for ln in text.splitlines():
        h = re.match(r"Disassembly of section (\S+):", ln)
        if h:
            sec = h.group(1)
            continue
        fm = sd.FN.match(ln)
        if fm:
            fn = [sec, fm.group(1), None, None]
            funcs.append(fn)
            continue
        m = sd.INS.match(ln)
        if not m:
            continue
        a = int(m.group(1), 16)
        b = bytes(int(x, 16) for x in m.group(2).split())
        raw.append((sec, a, b))
        if sec not in sections:
            sections[sec] = [a, a]
        sections[sec][0] = min(sections[sec][0], a)
        sections[sec][1] = max(sections[sec][1], a + len(b))
        if fn and fn[0] == sec:
            if fn[2] is None:
                fn[2] = a
            fn[3] = a + len(b)
    data = {name: bytearray(hi - lo) for name, (lo, hi) in sections.items()}
    for name, a, b in raw:
        lo = sections[name][0]
        data[name][a - lo:a - lo + len(b)] = b

    def sec_of(addr):
        for name, (lo, hi) in sections.items():
            if lo <= addr < hi:
                return name
        raise AssertionError(f"address {addr:x} is in no section")
    for addr, value in words:
        name = sec_of(addr)
        lo = sections[name][0]
        data[name][addr - lo:addr - lo + 4] = value.to_bytes(4, "little")
    funcs_out = sorted((s, st, en, nm) for s, nm, st, en in funcs)
    tables_out = sorted((sec_of(st), st, nm) for nm, st in tables)
    labs = {(s, st) for s, st, en, nm in funcs_out} | {(s, st) for s, st, nm in tables_out}
    return {
        "sections": {name: (lo, hi) for name, (lo, hi) in sections.items()},
        "bytes": {name: (sections[name][0], bytes(buf)) for name, buf in data.items()},
        "funcs": funcs_out,
        "objects": [],
        "tables": tables_out,
        "labels": sorted(labs),
    }


FUNCS = {
    # (in the flash first: a table of words read by a goto r, whose reach must end with its own section)
    "busy": ["[--sp] = {rets}", "if (r3 > 1) goto 40 <busy>", "r9 = TAB <immediate>", "r3 = [r9+r3<<2]",
             "goto r3", ("00 00 00 00", "<table>"), ("00 00 00 00", "<table>")],
    "job_a": ["[--sp] = {rets}", "sp += -100", "call 4 <leaf>"],
    "deep_far": ["sp += -2000"],
    "leaf": ["sp += -12"],
    "cpu0_loop": ["[--sp] = {rets}", "sp += -16", "call 4 <cpu0_loop>"],
    "ram:fm1_cpu1_main": ["[--sp] = {rets}", "sp += -8", "call r1"],
    "ram:job_b": ["[--sp] = {rets}", "sp += -40", "r1 = [r7+4]", "call r1"],
}
TBAA = """
!12 = !{!"any pointer", !14, i64 0}
!14 = !{!"omnipotent char", !15, i64 0}
!15 = !{!"Simple C/C++ TBAA"}
!20 = !{!12, !12, i64 0}
"""
IR = """
@mb = internal global ptr null
@far.deep_far = internal global ptr @deep_far, align 4
define void @fm1_cpu1_main() {
  %1 = load ptr, ptr @mb, align 4, !tbaa !20
  call void %1(i32 noundef 0)
  ret void
}
define void @hand_out() {
  store ptr @job_a, ptr @mb, align 4, !tbaa !20
  store ptr @job_b, ptr @mb, align 4, !tbaa !20
  ret void
}
define void @job_a(i32 %0) {
  call void @leaf()
  ret void
}
define void @job_b(i32 %0) {
  %2 = load volatile ptr, ptr @far.deep_far, align 4
  call void %2(i32 noundef 1)
  ret void
}
define void @deep_far(i32 %0) {
  ret void
}
define void @leaf() {
  ret void
}
define void @busy(i32 %0) {
  ret void
}
""" + TBAA
DEEP = (4 + 8) + (4 + 40) + 2000           # fm1_cpu1_main > job_b > deep_far


class C1StackTest(unittest.TestCase):
    @staticmethod
    def busy_layout(text, at):
        table = at["busy"] + 20
        L = layout_of(text, tables=[(".Ljta0", table)],
                      words=[(table, at["busy"]), (table + 4, at["busy"])])
        end = table + 8
        L["funcs"] = sorted((s, st, end if nm == "busy" else en, nm) for s, st, en, nm in L["funcs"])
        return L

    def run_check(self, funcs=FUNCS, ir=IR, waive=None, layout=True):
        text, at = dis(funcs)
        if not layout:
            return c1.check(text, set(), [ir], {}, layout=None, waive=waive or {})
        return c1.check(text, set(), [ir], {}, layout=self.busy_layout(text, at), waive=waive or {})

    def test_jobs_and_far_calls_followed_through_their_pointers(self):
        used, chain, problems = self.run_check()
        self.assertEqual(used, DEEP)
        self.assertEqual([c.split()[0] for c in chain], ["fm1_cpu1_main", "job_b", "deep_far"])
        self.assertEqual(problems, [])

    def test_the_ram_code_below_the_flash_is_read(self):
        # (the flash's last table must not swallow .ram_text, which sits lower: fm1_cpu1_main's own frame counted)
        used, chain, _ = self.run_check()
        self.assertEqual(chain[0], "fm1_cpu1_main 12")

    def test_a_call_the_flow_cannot_follow_counts_all_and_fails(self):
        ir = IR.replace("%2 = load volatile ptr, ptr @far.deep_far, align 4", "%2 = inttoptr i32 1234 to ptr")
        used, _, problems = self.run_check(ir=ir)
        self.assertGreaterEqual(used, DEEP)                 # (every taken function of its signature: deep_far too)
        self.assertTrue(any("job_b" in p for p in problems), problems)
        used, _, problems = self.run_check(ir=ir, waive={"job_b": "test"})
        self.assertGreaterEqual(used, DEEP)                 # (a waiver silences, never shrinks)
        self.assertEqual(problems, [])

    def test_an_indirect_call_with_no_ir_counts_all_and_fails(self):
        ir = IR.replace("define void @job_b(i32 %0) {\n  %2 = load volatile ptr, ptr @far.deep_far, align 4\n"
                        "  call void %2(i32 noundef 1)\n", "define void @job_b(i32 %0) {\n")
        ir = ir.replace("define void @job_b(i32 %0) {\n", "declare void @job_b(i32)\ndefine void @job_b_gone() {\n")
        text, at = dis(FUNCS)
        L = self.busy_layout(text, at)
        used, _, problems = c1.check(text, {at["deep_far"], at["job_b"], at["job_a"]}, [ir], {}, layout=L,
                                     waive={})
        self.assertGreaterEqual(used, DEEP)
        self.assertTrue(any(p.startswith("indirect, all taken: job_b") for p in problems), problems)

    def test_a_recursion_counts_only_on_cpu1s_tree(self):
        _, _, problems = self.run_check()
        self.assertFalse(any("cpu0_loop" in p for p in problems))     # (CPU0's: stack_check's, not this)
        funcs = dict(FUNCS, leaf=["sp += -12", "call 4 <leaf_b>"], leaf_b=["sp += -4", "call 4 <leaf>"])
        _, _, problems = self.run_check(funcs=funcs)
        self.assertTrue(any(p.startswith("recursion: leaf") for p in problems), problems)

    def test_a_table_error_becomes_a_problem(self):
        used, chain, problems = self.run_check(layout=False)
        self.assertEqual((used, chain), (0, []))
        self.assertEqual(len(problems), 1)
        self.assertTrue(problems[0].startswith("tables' ends: "), problems)


if __name__ == "__main__":
    unittest.main()
