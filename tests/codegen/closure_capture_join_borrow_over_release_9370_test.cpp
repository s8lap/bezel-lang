// Regression tests for issue #9370 — a function-typed local bound from a `??`
// (or a conditional) JOIN OF BORROWED operands and then CAPTURED by a lambda is
// released TWICE: the capture cell's destructor releases a reference the
// frame never took, and the source's own release drops it a second time
// (`refcount over-release (closure)`, exit 134).
//
// WHAT THE DOCUMENTS REQUIRE.
//
//   * §28.9 (v0.360) *Runtime-managed types*: a function-typed value's
//     "heap-allocated closure object" is under the runtime's lifetime, and
//     the runtime's §28.9 check is a HARD one — a second release for one
//     reference terminates the program ("refcount over-release (closure) —
//     two releases for one reference; terminating per §28.9").
//   * §28.3.4 (v0.360) *Producers*, the `a ?? b` row: the `??` result is "the
//     MEET of the ownership states of `a` and `b`" — "borrowed ⊓ borrowed =
//     **borrowed** with the union of sources". So a join of two borrowed
//     operands (two plain field reads) is a BORROW: the bound local holds the
//     SOURCE's reference and takes none of its own. §28.3.4's `??` row also
//     says the `??` operands are BORROWING POSITIONS (§28.3.4's *Consuming
//     positions for an owned-local read*): the join consumes neither binding.
//   * §27.5 (v0.360): "Captured variables are heap-allocated in a closure
//     object" — the capture CELL owns one reference to the captured value,
//     and its destructor gives it back. That is the same model a captured
//     PARAMETER uses (#2689): the capture takes its OWN +1 and the cell's
//     destructor drops exactly that one.
//
// THE DEFECT.
//
// The bind of a `??` join of borrows emits NO `bz_closure_retain` — the local
// owns nothing (MEASURED from the emitted LLVM IR: `BEZEL_DUMP_IR=1
// ./build/bezelc -o x.elf x.bzl 2>x.ll`, the join's bind block has no retain,
// while the `var d := h.F;` bind block has one). But the CAPTURE of that local
// still emitted the cell's `bz_closure_release` on the sema type being
// `Function`. The reference the destructor dropped was the FIELD's own — and
// the field's disposal dropped it again.
//
// MEASURED on the base (`r30-c1` @ 7e5482078) with the issue's own repro:
//
//   "bezel: fatal: refcount over-release (closure) — two releases for one
//    reference; terminating per §28.9"
//   exit 134
//
// The issue's own table (all MEASURED on the base):
//
//   | body                                              | result                  |
//   |---------------------------------------------------|-------------------------|
//   | `var d := hn?.F ?? h.F;` captured, `k(1)`          | over-release, exit 134  |
//   | `var d := (if i >= 0 then h.F else h.Lend);`      | over-release, exit 134  |
//   | `var d := hn?.Lend ?? h.F;` captured               | over-release, exit 134  |
//   | `var d := h.F;` captured (no join)                | clean, prints 40200     |
//   | `var d := hn?.Lend ?? h.F;` NOT captured           | clean, prints 40200     |
//
// THE FIX — AT THE CAPTURE.
//
// The first capture of a function-typed local whose slot owns NO reference of
// its own takes a reference of its OWN there, exactly as a captured PARAMETER
// does (#2689). The capture's reference and the capture cell's destructor
// release are then a matched pair, and the SOURCE's own reference is
// untouched. Every capture of such a local takes its own +1 (the first here,
// the later ones in the `alreadyBoxed` arm), so N captures ⇒ N references ⇒
// N destructor releases.
//
// The capture retains ONLY when the slot owns no reference: a local bound from
// a plain field read (`var d := h.F;`) owns its own +1 (the bind retains it),
// and a local bound from a producer (a lambda literal, a method reference) owns
// the producer's +1; for those the capture adds nothing, and the cell's
// destructor drops the ONE reference that is there. The last row is the
// CONTROL for exactly that distinction.
//
// WHY THE ORACLE IS `runAotChecked`. The subject is a DOUBLE RELEASE, and
// `runAotChecked` is the oracle that sees it: the checked AOT path runs the
// generated module under AddressSanitizer and LeakSanitizer and reports an
// abort as `ran == false`. `runAot` would also see the abort (it is the
// runtime's own §28.9 check, not the sanitizer's), but `runAotChecked` also
// pins that the FIX does not leak — the capture's +1 must have exactly one
// twin, and the row says so.
//
// WHY EVERY ROW LOOPS 200 TIMES. The issue's repro loops 200 times, and the
// over-release fires on the FIRST iteration, so the loop is not needed to make
// the abort visible — it is there so the row also pins that the FIX leaks
// nothing over a long run (200 captures × 200 iterations of the surrounding
// scope), and so the row matches the issue's own measurement.
//
// THE OWNED-OPERAND ROWS (#9370's third shape) AND THEIR `if`-MERGE TWIN.
//
// The join's right arm (or the merge's then arm) is a local that owns a closure
// of its own, so the join's arms are a field read (a borrow) and a local read
// (a borrow of that local) — the meet is still a borrow, and the bound local
// still owns no reference.
//
// On the base these rows over-release (exit 134). On the tip of the FIRST
// attempt at this fix (#9370's original commit) they COMPLETED — the
// over-release was gone — but LEAKED 64 B per iteration: the escape walker
// reads the operand's read of the owned local as an ESCAPE of it, so that
// local's own cell was never released, and the capture's new +1 had nothing to
// pair with.
//
// THE FIX-FORWARD (#9370, this commit) makes the ownership PAIR EXACTLY ONCE:
// the capture's +1 is the CAPTURE's reference, and the SOURCE (the owned local)
// keeps its own and releases it at its own scope end (§28.9: the closure
// object is released exactly once). That is what the forwarded-bind pass
// decides for a `??` operand (fix #8717's level 1) — and, with this commit,
// for an `if`-MERGE arm as well (the merge of two borrowed arms takes no
// reference of its own, §28.3.4's "borrowed ⊓ borrowed = borrowed").
//
// So these rows now use the CHECKED oracle (`runAotChecked`), which asserts
// that LEAK SANITIZER counts nothing: the owned local's cell is released
// exactly once, by its own scope end.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

// The issue's LITERAL repro, VERBATIM from #9370's body: a function-typed
// local bound from a `??` JOIN OF TWO BORROWED FIELD READS, captured by a
// lambda and called, 200 times. `k(1) = 101` and `h.F(0) = 100`, so the
// program prints 40200.
const char* kIssueRepro =
    "module M;\n"
    "public class Hx\n"
    "  public F: (int) -> int;\n"
    "  public constructor() F := lambda(x: int): int => x + 100; end constructor;\n"
    "end Hx;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var t := 0;\n"
    "    for var i in 0 ..< 200 do\n"
    "      using var h := new Hx();\n"
    "      var hn: Hx? := h;\n"
    "      var d := hn?.F ?? h.F; var k := lambda(x: int): int => d(x); t := t + k(1);\n"
    "      t := t + h.F(0);\n"
    "    end for;\n"
    "    Console.WriteLine(t);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The TWO-CAPTURE row: the same join, captured by TWO lambdas. Each capture
// takes its own +1 and each capture cell's destructor releases exactly that
// one, so the local's reference count is 2 and must be released 2 times —
// once per cell. `k(1) = 101` and `k2(2) = 102` and `h.F(0) = 100`, so the
// program prints 200 x 303 = 60600.
//
// RED on the base: the first cell's destructor already over-releases.
const char* kTwoCaptures =
    "module M;\n"
    "public class Hx\n"
    "  public F: (int) -> int;\n"
    "  public constructor() F := lambda(x: int): int => x + 100; end constructor;\n"
    "end Hx;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var t := 0;\n"
    "    for var i in 0 ..< 200 do\n"
    "      using var h := new Hx();\n"
    "      var hn: Hx? := h;\n"
    "      var d := hn?.F ?? h.F;\n"
    "      var k := lambda(x: int): int => d(x);\n"
    "      var k2 := lambda(x: int): int => d(x);\n"
    "      t := t + k(1) + k2(2);\n"
    "      t := t + h.F(0);\n"
    "    end for;\n"
    "    Console.WriteLine(t);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The `if`-SPELLING whose else arm is ITSELF a `??` join of borrows: the
// conditional's meet is a borrow of the meet of the arms' borrows, so the
// bound local still owns no reference of its own.
//
// RED on the base: over-release, exit 134.
const char* kIfArmIsJoin =
    "module M;\n"
    "public class Hx\n"
    "  public F: (int) -> int;\n"
    "  public G: (int) -> int;\n"
    "  public constructor()\n"
    "    F := lambda(x: int): int => x + 100;\n"
    "    G := lambda(x: int): int => x + 200;\n"
    "  end constructor;\n"
    "end Hx;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var t := 0;\n"
    "    for var i in 0 ..< 200 do\n"
    "      using var h := new Hx();\n"
    "      var hn: Hx? := h;\n"
    "      var d := (if i >= 0 then h.F else (hn?.G ?? h.G));\n"
    "      var k := lambda(x: int): int => d(x); t := t + k(1);\n"
    "      t := t + h.F(0);\n"
    "    end for;\n"
    "    Console.WriteLine(t);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The `if`-SPELLING whose else arm is a NULLABLE field read: the conditional's
// arms are a plain field read and a nullable one, the meet is a borrow, and
// the bound local is nullable (hence the `d!` at the call).
//
// RED on the base: over-release, exit 134.
const char* kIfArmIsNullable =
    "module M;\n"
    "public class Hx\n"
    "  public F: (int) -> int;\n"
    "  public G: (int) -> int;\n"
    "  public constructor()\n"
    "    F := lambda(x: int): int => x + 100;\n"
    "    G := lambda(x: int): int => x + 200;\n"
    "  end constructor;\n"
    "end Hx;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var t := 0;\n"
    "    for var i in 0 ..< 200 do\n"
    "      using var h := new Hx();\n"
    "      var hn: Hx? := h;\n"
    "      var d := (if i >= 0 then h.F else hn?.G);\n"
    "      var k := lambda(x: int): int => d!(x); t := t + k(1);\n"
    "      t := t + h.F(0);\n"
    "    end for;\n"
    "    Console.WriteLine(t);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The `as`-CAST spelling: §17.4's `x as T` is "Borrowed (source: same as
// `x`'s source …). The cast does not move from `x`", so the cast arm of the
// join is a borrow too and the bound local owns no reference.
//
// RED on the base: over-release, exit 134.
const char* kAsCastJoin =
    "module M;\n"
    "public class Hx\n"
    "  public F: (int) -> int;\n"
    "  public constructor() F := lambda(x: int): int => x + 100; end constructor;\n"
    "end Hx;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var t := 0;\n"
    "    for var i in 0 ..< 200 do\n"
    "      using var h := new Hx();\n"
    "      var hn: Hx? := h;\n"
    "      var d := (hn?.F as (int) -> int) ?? h.F;\n"
    "      var k := lambda(x: int): int => d(x); t := t + k(1);\n"
    "      t := t + h.F(0);\n"
    "    end for;\n"
    "    Console.WriteLine(t);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The CONTROL: a function-typed local bound from a PLAIN FIELD READ and
// captured. The bind of a borrowed read takes the local's OWN +1, so the
// capture cell's destructor drops exactly that one and the capture must NOT
// add a second.
//
// GREEN on the base and on the tip; RED under a fix that retains at EVERY
// capture of a function-typed local without asking whether the slot owns a
// reference of its own — that fix over-retains here and leaks 200 cells.
const char* kPlainBindCaptured =
    "module M;\n"
    "public class Hx\n"
    "  public F: (int) -> int;\n"
    "  public constructor() F := lambda(x: int): int => x + 100; end constructor;\n"
    "end Hx;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var t := 0;\n"
    "    for var i in 0 ..< 200 do\n"
    "      using var h := new Hx();\n"
    "      var hn: Hx? := h;\n"
    "      var d := h.F; var k := lambda(x: int): int => d(x); t := t + k(1);\n"
    "      t := t + h.F(0);\n"
    "    end for;\n"
    "    Console.WriteLine(t);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The OWNED-OPERAND row: the join's right arm is a local that owns a closure
// of its own, so the join's arms are a field read (a borrow) and a local read
// (a borrow of that local) — the meet is still a borrow, and the bound local
// still owns no reference.
//
// RED on the base: over-release, exit 134.
//
// The owned local's own cell must be released EXACTLY ONCE — by its own scope
// end — while the capture's +1 is the capture's own reference (dropped by the
// capture cell's destructor). So the row is CHECKED: LeakSanitizer must count
// nothing.
const char* kJoinOwnedOperand =
    "module M;\n"
    "public class Hx\n"
    "  public F: (int) -> int;\n"
    "  public constructor() F := lambda(x: int): int => x + 100; end constructor;\n"
    "end Hx;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var t := 0;\n"
    "    for var i in 0 ..< 200 do\n"
    "      using var h := new Hx();\n"
    "      var hn: Hx? := h;\n"
    "      var o := lambda(x: int): int => x + 7;\n"
    "      var d := hn?.F ?? o; var k := lambda(x: int): int => d(x); t := t + k(1);\n"
    "      t := t + h.F(0);\n"
    "    end for;\n"
    "    Console.WriteLine(t);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The OWNED-OPERAND row's LEFT-ARM twin: the join's LEFT arm is the local
// that owns a closure of its own. The join then yields that local's own cell
// on every iteration (`o` is never null), so the owned local's cell is the
// one the capture retains and the capture cell's destructor drops.
//
// `k(1) = 8` (the owned local is `x + 7`) and `h.F(0) = 100`, so the program
// prints 200 x 108 = 21600.
//
// RED on the base: over-release, exit 134.
const char* kJoinOwnedOperandLeft =
    "module M;\n"
    "public class Hx\n"
    "  public F: (int) -> int;\n"
    "  public constructor() F := lambda(x: int): int => x + 100; end constructor;\n"
    "end Hx;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var t := 0;\n"
    "    for var i in 0 ..< 200 do\n"
    "      using var h := new Hx();\n"
    "      var hn: Hx? := h;\n"
    "      var o: ((int) -> int)? := lambda(x: int): int => x + 7;\n"
    "      var d := o ?? h.F; var k := lambda(x: int): int => d(x); t := t + k(1);\n"
    "      t := t + h.F(0);\n"
    "    end for;\n"
    "    Console.WriteLine(t);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The `if`-MERGE whose THEN arm is the local that owns a closure of its own:
// the merge's arms are a local read (a borrow) and a `??` join of two field
// reads (a borrow), so the merge holds NO reference of its own
// (§28.3.4's "borrowed ⊓ borrowed = borrowed") and the bound local owns none.
//
// `i >= 0` holds on every iteration, so the merge yields the owned local's own
// cell: `k(1) = 8` and `h.F(0) = 100`, so the program prints 200 x 108 =
// 21600.
//
// RED on the base: over-release, exit 134.
const char* kIfArmIsOwnedLocal =
    "module M;\n"
    "public class Hx\n"
    "  public F: (int) -> int;\n"
    "  public G: (int) -> int;\n"
    "  public constructor() F := lambda(x: int): int => x + 100; G := lambda(x: int): int => x + 200; end constructor;\n"
    "end Hx;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var t := 0;\n"
    "    for var i in 0 ..< 200 do\n"
    "      using var h := new Hx();\n"
    "      var hn: Hx? := h;\n"
    "      var o := lambda(x: int): int => x + 7;\n"
    "      var d := (if i >= 0 then o else (hn?.G ?? h.G)); var k := lambda(x: int): int => d(x); t := t + k(1);\n"
    "      t := t + h.F(0);\n"
    "    end for;\n"
    "    Console.WriteLine(t);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// Every diagnostic the harness produced, concatenated — the sanitizer report
// the AOT harness embeds in the diagnostic message when ASan / LSan fires,
// and the runtime's own §28.9 over-release message.
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary = bezel::test::aot_detail::parseLeakSummary(
        text, leakedBytes, leakedAllocs);
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocs << " allocation(s) / "
                  << leakedBytes << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(sawSummary ? leakedAllocs : 0ull, 0ull);
    BEZEL_EXPECT_EQ(sawSummary ? leakedBytes : 0ull, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

// The program ran to completion: it compiled, the sanitizer leg really ran
// (a toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the exact expected output,
// and neither AddressSanitizer nor the runtime's §28.9 over-release check
// fired. `runAotChecked` reports an abort and any sanitizer report as
// `ran == false`.
void expectClean(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
    assertNoLeak(r);
}

}  // namespace

// ── THE ISSUE'S OWN REPRO ────────────────────────────────────────────────────
// §28.9 + §28.3.4 + §27.5 (v0.360): a function-typed local bound from a `??`
// join of two BORROWED operands owns no reference; the capture of it must take
// its own +1 so that the capture cell's destructor has a twin.
//
// RED on the base: "refcount over-release (closure) … terminating per §28.9",
// exit 134. GREEN with the fix: the program prints 40200 and leaks nothing.
BEZEL_TEST(closure_capture_join_borrow_over_release_9370,
           issue_repro_join_of_borrows_captured_once) {
    expectClean(runAotChecked(kIssueRepro), 0, "40200\n");
}

// The TWO-CAPTURE row: N captures ⇒ N references ⇒ N destructor releases.
BEZEL_TEST(closure_capture_join_borrow_over_release_9370,
           join_of_borrows_captured_by_two_lambdas) {
    expectClean(runAotChecked(kTwoCaptures), 0, "60600\n");
}

// The `if`-SPELLING whose else arm is itself a `??` join of borrows.
BEZEL_TEST(closure_capture_join_borrow_over_release_9370,
           if_expression_whose_else_arm_is_a_join_of_borrows) {
    expectClean(runAotChecked(kIfArmIsJoin), 0, "40200\n");
}

// The `if`-SPELLING whose else arm is a NULLABLE field read.
BEZEL_TEST(closure_capture_join_borrow_over_release_9370,
           if_expression_whose_else_arm_is_a_nullable_field_read) {
    expectClean(runAotChecked(kIfArmIsNullable), 0, "40200\n");
}

// The `as`-CAST spelling of the same forwarded bind (§17.4: a cast is a
// borrow).
BEZEL_TEST(closure_capture_join_borrow_over_release_9370,
           as_cast_of_a_borrow_inside_a_join) {
    expectClean(runAotChecked(kAsCastJoin), 0, "40200\n");
}

// ── THE CONTROL ──────────────────────────────────────────────────────────────
// The BOUND-FIELD twin of the first row: a function-typed local bound from a
// plain field read, captured. Its slot OWNS its reference (the bind retains
// it), so the capture must add none. Green on the BASE as well as on the tip;
// RED under a fix that retains at every capture of a function-typed local
// without asking whether the slot already owns a reference.
BEZEL_TEST(closure_capture_join_borrow_over_release_9370,
           plain_field_read_bind_captured_control) {
    expectClean(runAotChecked(kPlainBindCaptured), 0, "40200\n");
}

// The OWNED-OPERAND row: the join's right arm is a local that owns a closure
// of its own. RED on the base (over-release, exit 134). On the tip the
// over-release is GONE, the program prints 40200, and the owned local's cell is
// released EXACTLY ONCE (by its own scope end) — the row is CHECKED, so
// LeakSanitizer must count nothing.
BEZEL_TEST(closure_capture_join_borrow_over_release_9370,
           join_whose_operand_owns_a_closure) {
    expectClean(runAotChecked(kJoinOwnedOperand), 0, "40200\n");
}

// The OWNED-OPERAND row's LEFT-ARM twin: the join's LEFT arm is the local
// that owns a closure of its own, so the join yields that local's own cell on
// every iteration. The owned local's cell must be released exactly once (by
// its own scope end) and the capture's reference by the capture cell's
// destructor — so the row is CHECKED.
BEZEL_TEST(closure_capture_join_borrow_over_release_9370,
           join_whose_left_operand_owns_a_closure) {
    expectClean(runAotChecked(kJoinOwnedOperandLeft), 0, "21600\n");
}

// The `if`-MERGE whose THEN arm is the local that owns a closure of its own:
// the merge of two borrowed arms holds no reference of its own, so the bound
// local owns none — and the owned local's cell must be released exactly once
// (by its own scope end) while the capture's reference is dropped by the
// capture cell's destructor. The row is CHECKED.
BEZEL_TEST(closure_capture_join_borrow_over_release_9370,
           if_merge_whose_arm_owns_a_closure) {
    expectClean(runAotChecked(kIfArmIsOwnedLocal), 0, "21600\n");
}
