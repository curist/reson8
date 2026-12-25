# SPDX-License-Identifier: MPL-2.0
"""tools/cache_ram_reach.py on a made-up IR: an object in .cache_ram that only the first core reads passes; one the second
core names, gets as an argument, from a global, a struct's field or a call's return fails, and so does one whose address
reaches a register or inline assembly, or that has an initial value; a length made of its address does not."""
import importlib.util
from pathlib import Path
import unittest

spec = importlib.util.spec_from_file_location("cache_ram_reach",
                                              Path(__file__).resolve().parents[2] / "tools/cache_ram_reach.py")
cr = importlib.util.module_from_spec(spec)
spec.loader.exec_module(cr)

# CPU1's loop calls the job the first core put in @mb; @S's first field is a pointer (its tag !10), @T's another's (!13)
HEAD = '''@obj = global [64 x i8] zeroinitializer, section ".cache_ram", align 4
@plain = global [64 x i8] zeroinitializer, align 4
@mb = global ptr null, align 4
@held = global ptr null, align 4
@S = global [8 x i8] zeroinitializer, align 4
@T = global [8 x i8] zeroinitializer, align 4
@far.0 = internal global ptr @helper, align 4
define void @fm1_cpu1_main() {
  %1 = load ptr, ptr @mb, align 4, !tbaa !5
  call void %1()
  ret void
}
define void @boot() {
  store ptr @job, ptr @mb, align 4, !tbaa !5
  ret void
}
define i8 @helper(ptr noundef %0) {
  %2 = load i8, ptr %0, align 1, !tbaa !4
  ret i8 %2
}
define ptr @same(ptr noundef returned %0) {
  ret ptr %0
}
'''
TAIL = '''
!1 = !{!"tbaa"}
!2 = !{!"omnipotent char", !1, i64 0}
!3 = !{!"any pointer", !2, i64 0}
!4 = !{!2, !2, i64 0}
!5 = !{!3, !3, i64 0}
!9 = !{!"s_t", !3, i64 0, !2, i64 4}
!10 = !{!9, !3, i64 0}
!12 = !{!"t_t", !3, i64 0, !2, i64 4}
!13 = !{!12, !3, i64 0}
'''
IDLE = "define void @job() {\n  ret void\n}\n"


def run(body, head=HEAD):
    return cr.check([head + body + TAIL])[1]


def job(*lines):
    return "define void @job() {\n" + "".join(f"  {x}\n" for x in lines) + "  ret void\n}\n"


def first(*lines):
    return "define void @main_loop() {\n" + "".join(f"  {x}\n" for x in lines) + "  ret void\n}\n"


class Reach(unittest.TestCase):
    def bad(self, body, *words):
        p = run(body)
        self.assertTrue(p, body)
        for w in words:
            self.assertIn(w, " ".join(p))

    def test_first_core_only(self):
        self.assertEqual(run(IDLE + first("store i8 1, ptr @obj, align 1, !tbaa !4")), [])

    def test_shared_helper(self):
        """a helper both cores call: only the second core's own arguments count"""
        self.assertEqual(run(job("%1 = call i8 @helper(ptr noundef @plain)") +
                             first("%1 = call i8 @helper(ptr noundef @obj)")), [])

    def test_named(self):
        self.bad(job("store i8 1, ptr getelementptr inbounds (i8, ptr @obj, i32 4), align 1, !tbaa !4"), "job")

    def test_argument(self):
        self.bad(job("%1 = call i8 @helper(ptr noundef @obj)"), "helper")

    def test_far_call(self):
        self.bad(job("%1 = load volatile ptr, ptr @far.0, align 4", "%2 = call i8 %1(ptr noundef @obj)"), "helper")

    def test_through_a_global(self):
        self.bad(job("%1 = load ptr, ptr @held, align 4, !tbaa !5", "%2 = load i8, ptr %1, align 1, !tbaa !4") +
                 first("store ptr @obj, ptr @held, align 4, !tbaa !5"), "job")

    def test_through_a_field(self):
        put = first("store ptr @obj, ptr @S, align 4, !tbaa !10")
        self.bad(job("%1 = load ptr, ptr @S, align 4, !tbaa !10", "store i8 0, ptr %1, align 1, !tbaa !4") + put, "job")
        self.assertEqual(run(job("%1 = load ptr, ptr @T, align 4, !tbaa !13", "store i8 0, ptr %1, align 1, !tbaa !4") +
                             put), [])

    def test_through_a_return(self):
        self.bad(job("%1 = call ptr @same(ptr noundef @obj)", "store i8 0, ptr %1, align 1, !tbaa !4"), "job")

    def test_register(self):
        self.bad(IDLE + first("%1 = getelementptr inbounds i8, ptr @obj, i32 4", "%2 = ptrtoint ptr %1 to i32",
                              "store volatile i32 %2, ptr inttoptr (i32 72972 to ptr), align 4"), "integer", "main_loop")
        self.bad(IDLE + first("store volatile i32 ptrtoint (ptr @obj to i32), ptr inttoptr (i32 72972 to ptr), align 4"),
                 "integer")

    def test_length(self):
        self.assertEqual(run(IDLE + first("%1 = getelementptr inbounds i8, ptr @obj, i32 4", "%2 = ptrtoint ptr %1 to i32",
                                          "%3 = sub i32 %2, ptrtoint (ptr @obj to i32)")), [])

    def test_asm(self):
        self.bad(IDLE + first('call void asm sideeffect "flushinv [$0]", "r"(ptr @obj)'), "asm")

    def test_initial_value(self):
        head = HEAD.replace('@obj = global [64 x i8] zeroinitializer', '@obj = global [2 x i8] c"ab"')
        self.assertIn("initial value", " ".join(run(IDLE, head)))

    def test_nothing_placed(self):
        self.assertEqual(run(job("store i8 1, ptr @obj, align 1, !tbaa !4"),
                             HEAD.replace(', section ".cache_ram"', "")), [])


if __name__ == "__main__":
    unittest.main()
