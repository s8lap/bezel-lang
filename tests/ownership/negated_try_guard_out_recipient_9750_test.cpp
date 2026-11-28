// Spec-derived regression tests for issue #9750: a NEGATED (or short-circuit)
// Try* guard lost the fact its `out` recipient carries.
//
// #9734 tracks the recipient of a builtin borrow `out` (stdlib §4.9
// `OwningDictionary.TryGetValue(key: K, out value: V?): bool;  // out is
// borrow`, §4.11 `OwningStack.TryPeek(out item: T?): bool;  // out is borrow`)
// as a borrow, so `move` of it is rejected (§28.3.7: `var c := move b; //
// error: b is a borrow; there is nothing to transfer`, §28.8). The #892
// family tracks the recipient of an `out owned` slot (§4.11
// `OwningStack.TryPop(out owned item: T?)`, §22.4) as an owner with a §28.3
// discharge obligation. Neither fact reached the dataflow when the call sat
// under `not` (`if not d.TryGetValue(k, out b) then return; end`) or in the
// RIGHT operand of `and` / `or` (§7.7 / §17.2 short-circuit): the `move` was
// accepted and the stored element freed twice (heap-use-after-free), and the
// popped element leaked.
//
// Every row below was MEASURED red on r30-c1 (d345d44d8): the reject rows
// compiled clean (and the issue's repros heap-use-after-freed under ASan);
// the out-owned rows printed the value but never ran the destructor (stdout
// rows) or reported LeakSanitizer leaks (ASan rows). They need #9798 (an
// if-condition recipient lives to the end of the enclosing block, §22.4):
// with this fix alone the guard's recipient was disposed at the end of the
// `if` and the read after it threw NullReferenceException.
//
// per §28.3.7, §28.8, §28.3, §22.4 (v0.360)

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/run_under_asan.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

void expectRejected(const JitResult& r, const char* name = "b") {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, (std::string("`move` is not admitted on a borrow: `") + name +
            "` is a borrow and carries no obligation to transfer")
               .c_str()));
}

std::string program(const std::string& body) {
    return std::string(
               "module M; import System;\n"
               "class Pt\n"
               "  public v: int;\n"
               "  public constructor(v: int) this.v := v; end constructor;\n"
               "end Pt;\n"
               "public class Program\n"
               "  public static method Main(): int\n"
               "    var sum := 0;\n") +
           body +
           "    return 0;\n"
           "  end Main;\n"
           "end Program;\n";
}

}  // namespace

// ---------------------------------------------------------------------------
// The borrow `out` recipient (#9734's fact) under a negated guard.
// ---------------------------------------------------------------------------

// ROW 1 — the issue's repro: a PRE-DECLARED recipient, `if not … then return`.
BEZEL_TEST(ownership_negated_try_guard_out_9750,
           not_guard_predeclared_trygetvalue_move_is_rejected_spec_28_3_7) {
    expectRejected(runAotChecked(program(
        "    using var d := new OwningDictionary<string, Pt>();\n"
        "    d.Add(\"k\", new Pt(3));\n"
        "    var b: Pt? := null;\n"
        "    if not d.TryGetValue(\"k\", out b) then return 1; end;\n"
        "    using var y := move b;\n"
        "    sum += y!.v;\n")));
}

// ROW 2 — the INLINE `out var b` spelling of ROW 1.
BEZEL_TEST(ownership_negated_try_guard_out_9750,
           not_guard_inline_trygetvalue_move_is_rejected_spec_28_3_7) {
    expectRejected(runAotChecked(program(
        "    using var d := new OwningDictionary<string, Pt>();\n"
        "    d.Add(\"k\", new Pt(3));\n"
        "    if not d.TryGetValue(\"k\", out var b) then return 1; end;\n"
        "    using var y := move b;\n"
        "    sum += y!.v;\n")));
}

// ROW 3 — `OwningStack.TryPeek` (`// out is borrow`) under the negated guard.
BEZEL_TEST(ownership_negated_try_guard_out_9750,
           not_guard_owning_stack_trypeek_move_is_rejected_spec_28_3_7) {
    expectRejected(runAotChecked(program(
        "    using var st := new OwningStack<Pt>();\n"
        "    st.Push(new Pt(3));\n"
        "    if not st.TryPeek(out var b) then return 1; end;\n"
        "    using var y := move b;\n"
        "    sum += y!.v;\n")));
}

// ROW 4 — the move in the ELSE branch, the edge the call returned true on.
BEZEL_TEST(ownership_negated_try_guard_out_9750,
           not_guard_else_branch_move_is_rejected_spec_28_3_7) {
    expectRejected(runAotChecked(program(
        "    using var d := new OwningDictionary<string, Pt>();\n"
        "    d.Add(\"k\", new Pt(3));\n"
        "    var b: Pt? := null;\n"
        "    if not d.TryGetValue(\"k\", out b) then sum += 1; else\n"
        "      using var y := move b;\n"
        "      sum += y!.v;\n"
        "    end;\n")));
}

// ROW 5 — an alias of the recipient after the guard (`var c := b!`).
BEZEL_TEST(ownership_negated_try_guard_out_9750,
           not_guard_alias_of_recipient_move_is_rejected_spec_28_3_7) {
    expectRejected(runAotChecked(program(
        "    using var d := new OwningDictionary<string, Pt>();\n"
        "    d.Add(\"k\", new Pt(3));\n"
        "    var b: Pt? := null;\n"
        "    if not d.TryGetValue(\"k\", out b) then return 1; end;\n"
        "    var c := b!;\n"
        "    using var y := move c;\n"
        "    sum += y.v;\n")), "c");
}

// ROW 6 — the inline recipient in the RIGHT operand of `and` (§17.2: it runs
// only when the left is true, and the meet with the skipped path dropped it).
BEZEL_TEST(ownership_negated_try_guard_out_9750,
           and_right_operand_inline_trygetvalue_move_is_rejected_spec_28_3_7) {
    expectRejected(runAotChecked(program(
        "    using var d := new OwningDictionary<string, Pt>();\n"
        "    d.Add(\"k\", new Pt(3));\n"
        "    if sum = 0 and d.TryGetValue(\"k\", out var b) then\n"
        "      using var y := move b;\n"
        "      sum += y!.v;\n"
        "    end;\n")));
}

// ROW 7 — `or not …` guard: after it the call ran and returned true.
BEZEL_TEST(ownership_negated_try_guard_out_9750,
           or_not_guard_inline_trygetvalue_move_is_rejected_spec_28_3_7) {
    expectRejected(runAotChecked(program(
        "    using var d := new OwningDictionary<string, Pt>();\n"
        "    d.Add(\"k\", new Pt(3));\n"
        "    if sum > 5 or not d.TryGetValue(\"k\", out var b) then return 1; end;\n"
        "    using var y := move b;\n"
        "    sum += y!.v;\n")));
}

// ROW 8 — a `while not …` guard: the loop's skip edge is the edge the call
// returned TRUE on, so it keeps the borrow (it took the pre-condition state).
BEZEL_TEST(ownership_negated_try_guard_out_9750,
           while_not_guard_trypeek_move_is_rejected_spec_28_3_7) {
    expectRejected(runAotChecked(program(
        "    using var st := new OwningStack<Pt>();\n"
        "    var b: Pt? := null;\n"
        "    while not st.TryPeek(out b) do st.Push(new Pt(1)); end;\n"
        "    using var y := move b;\n"
        "    sum += y!.v;\n")));
}

// ---------------------------------------------------------------------------
// The `out owned` recipient (#892 family). Every row READS the recipient after
// the guard: §22.4 (v0.360) scopes it to "the enclosing block, from the call
// onward ... after the call", so the popped element must still be alive at
// the read and be disposed exactly once afterwards. The runAot rows pin
// stdout with a destructor that prints (the element dies AFTER the read); the
// ASan rows run 200 iterations and sum the value read after the guard, so a
// per-iteration leak, a premature dispose (#9798: a null read) and a double
// free are all visible.
// ---------------------------------------------------------------------------

namespace {

std::string traced(const std::string& body) {
    return std::string(
               "module M; import System;\n"
               "class Pt\n"
               "  public v: int;\n"
               "  public constructor(v: int) this.v := v; end constructor;\n"
               "  destructor Console.WriteLine(\"dtor \" + this.v.ToString());"
               " end destructor;\n"
               "end Pt;\n"
               "public class Program\n"
               "  public static method Main(): int\n"
               "    var sum := 0;\n"
               "    using var st := new OwningStack<Pt>();\n"
               "    st.Push(new Pt(7));\n") +
           body +
           "    return 0;\n"
           "  end Main;\n"
           "end Program;\n";
}

void expectStdout(const JitResult& r, const char* want) {
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string(want));
}

// The program returns 0 only if every iteration read its own element after
// the guard (0 + 1 + ... + 199 = 19900).
std::string popLoop(const std::string& guardAndRead) {
    return std::string(
               "module M; import System;\n"
               "class Pt\n"
               "  public v: int;\n"
               "  public constructor(v: int) this.v := v; end constructor;\n"
               "end Pt;\n"
               "public class Program\n"
               "  public static method Main(): int\n"
               "    var sum := 0;\n"
               "    using var st := new OwningStack<Pt>();\n"
               "    var i := 0;\n"
               "    while i < 200 do\n"
               "      st.Push(new Pt(i));\n") +
           guardAndRead +
           "      i += 1;\n"
           "    end;\n"
           "    if sum = 19900 then return 0; end;\n"
           "    return 2;\n"
           "  end Main;\n"
           "end Program;\n";
}

}  // namespace

// ROW 9 — the issue's TryPop guard, `if not st.TryPop(out var b) then
// return 1; end;`, then a read of `b`: prints 7, then the element dies at the
// end of Main (on the base it was never disposed).
BEZEL_TEST(ownership_negated_try_guard_out_9750,
           not_guard_trypop_read_after_guard_then_disposed_spec_22_4_28_3) {
    expectStdout(
        runAot(traced(
            "    if not st.TryPop(out var b) then return 1; end;\n"
            "    Console.WriteLine(b!.v);\n")),
        "7\ndtor 7\n");
}

// ROW 10 — ROW 9 in a 200x loop under ASan + LSan.
BEZEL_TEST(ownership_negated_try_guard_out_9750,
           not_guard_trypop_read_after_guard_loop_asan_clean_spec_22_4_28_3) {
    BEZEL_EXPECT_EQ(
        bezel::test::runUnderAsanValue(
            popLoop("      if not st.TryPop(out var b) then return 1; end;\n"
                    "      sum += b!.v;\n"),
            0, "bezel_9750_not_trypop_read"),
        0);
}

// ROW 11 — a PRE-DECLARED recipient under the `not` guard (§22.4: plain
// `out x` against `out owned` "adopts owned on every normal-return path").
BEZEL_TEST(ownership_negated_try_guard_out_9750,
           not_guard_predeclared_trypop_read_after_guard_spec_22_4_28_3) {
    expectStdout(
        runAot(traced(
            "    var b: Pt? := null;\n"
            "    if not st.TryPop(out b) then return 1; end;\n"
            "    Console.WriteLine(b!.v);\n")),
        "7\ndtor 7\n");
}

// ROW 12 — the inline recipient in the RIGHT operand of `and` (§17.2
// short-circuit: the call ran on the true edge); the recipient is nullable, so
// a read after the `if` is legal on both edges (§22.4).
BEZEL_TEST(ownership_negated_try_guard_out_9750,
           and_right_operand_trypop_read_after_if_loop_asan_clean_spec_22_4) {
    BEZEL_EXPECT_EQ(
        bezel::test::runUnderAsanValue(
            popLoop("      if i >= 0 and st.TryPop(out var b) then sum += 0;"
                    " end;\n"
                    "      if b <> null then sum += b.v; end;\n"),
            0, "bezel_9750_and_trypop_read"),
        0);
}

// ROW 13 — `or` with a negated right operand: the guard is false only when
// the call ran and returned true, so `b` holds the element after the guard.
BEZEL_TEST(ownership_negated_try_guard_out_9750,
           or_not_trypop_guard_read_after_guard_spec_22_4_28_3) {
    expectStdout(
        runAot(traced(
            "    if sum > 5 or not st.TryPop(out var b) then return 1; end;\n"
            "    Console.WriteLine(b!.v);\n")),
        "7\ndtor 7\n");
}
