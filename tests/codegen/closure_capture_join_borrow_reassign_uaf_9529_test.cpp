// Regression tests for issue #9529 — a function-typed local bound from a `??`
// JOIN OF BORROWED operands that is REASSIGNED afterwards frees the closure
// cell the JOIN's SOURCE still owns (heap-use-after-free in `main`).
//
// WHAT THE DOCUMENTS REQUIRE.
//
//   * §28.3.4 (v0.360) *Producers*, the `a ?? b` row: the `??` result is "the
//     MEET of the ownership states of `a` and `b`" — "borrowed ⊓ borrowed =
//     **borrowed** with the union of sources". The `??` operands are
//     BORROWING POSITIONS (§28.3.4's *Consuming positions for an owned-local
//     read*): "the join consumes neither binding". So a local bound from a
//     join of two borrows (two field reads) holds the SOURCE's reference and
//     takes NONE of its own.
//   * §28.9 (v0.360): a runtime-managed value's holder gives back exactly the
//     reference IT took ("released exactly once" is per REFERENCE, not per
//     slot). A REASSIGNMENT releases the value it displaces as the SLOT's own
//     reference — so a slot that owns no reference must not release one.
//   * §27.5 (v0.360): "Captured variables are heap-allocated in a closure
//     object" — the capture CELL owns one reference to the captured value and
//     its destructor gives it back.
//
// THE DEFECT.
//
//     var d := hn?.F ?? h.F;                   // a join of two borrows
//     var k := lambda(x: int): int => d(x);    // the capture
//     d := h.G;                                // the reassignment
//
// The join's bound local owns NO reference (the source's is the field's), but
// the reassignment's write path released the displaced value as the SLOT's
// own: it dropped the FIELD's reference to `h.F`, and the next read of `h.F`
// read the freed closure cell.
//
// MEASURED on the base (`r30-c1` @ 22033d2e3), the issue's own repro over 200
// iterations (`scripts/agent_check.sh --probe --asan`):
//
//     ==2074741==ERROR: AddressSanitizer: heap-use-after-free on address ...
//     READ of size 8 at 0x7c01133e0080 thread T0
//         #0 ... in main
//     freed by thread T0 here:
//         #1 ... in bz_closure_release .../bezel_runtime_refcounting.cpp:920:5
//     previously allocated by thread T0 here:
//         #1 ... in bz$M.Hx$ctor
//
// The emitted IR shows the write as `bz_closure_retain(new)` /
// `bz_closure_release(old)` — a release of a reference the slot never took.
//
// THE FIX — AT THE BIND (`collectClosureReleaseEligible`).
//
// A forwarded bind that the body REASSIGNS is an OWNED ALIAS, exactly as
// #8440 made an alias of another function value ("a closure local aliased
// from another function value owns its own reference once it is reassigned",
// §28.9, v0.357): the bind takes the local's OWN reference, and the write,
// the scope end and the capture cell's destructor each release their own
// reference and never the source's. A forwarded bind the body does NOT
// reassign keeps the forwarded-bind model unchanged (the #9370 rows: the
// capture of such a local takes a reference of its own).
//
// fix-forward #9529 (v0.360) — THE PROMOTION IS NARROWED TO AN ALL-BORROW
// JOIN. §28.3.4's `a ?? b` row licenses the BORROW only for the all-borrow
// meet ("borrowed ⊓ borrowed = **borrowed** with the union of sources"). A
// join whose operand is a +1 PRODUCER (a call that mints a fresh closure —
// `hn?.Maybe()`, `h.Make()`) yields the PRODUCER's own reference when that
// operand is the arm taken, so the slot ALREADY owns the value it displaces:
// promoting it to an owned alias mints a SECOND reference that nothing
// releases (MEASURED under the un-narrowed promotion of 793857804:
// "SUMMARY: AddressSanitizer: 14400 byte(s) leaked in 400 allocation(s)" over
// 200 iterations). The two producer-operand rows at the end of this file pin
// that leak; the producer-operand joins themselves are #9531's subject.
//
// WHY THE ORACLE IS `runAotChecked`. The subject is a USE-AFTER-FREE, and
// the checked AOT path runs the generated module under AddressSanitizer and
// LeakSanitizer and reports an abort as `ran == false`. The checked oracle
// also pins that the fix does not leak: the alias's own reference must have
// exactly one twin.
//
// WHY EVERY ROW LOOPS 200 TIMES. The issue's repro loops 200 times, so the
// row matches the issue's own measurement and so the fix is pinned over a
// long run (200 joins × 200 iterations of the surrounding scope).

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

// The issue's LITERAL repro, VERBATIM from #9529's body: a function-typed
// local bound from a `??` JOIN OF TWO BORROWED FIELD READS, captured by a
// lambda, and REASSIGNED afterwards.
//
// `k(1) = 101`, `d(1) = 201` and `h.F(0) = 100`, so the program prints
// 200 x 402 = 80400.
//
// RED on the base: heap-use-after-free in `main`.
const char* kIssueRepro =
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
    "      var d := hn?.F ?? h.F; var k := lambda(x: int): int => d(x); t := t + k(1); d := h.G; t := t + d(1);\n"
    "      t := t + h.F(0);\n"
    "    end for;\n"
    "    Console.WriteLine(t);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The NON-CAPTURED twin of the issue's repro: the same join, the same
// reassignment, but no lambda captures the bound local. The write path's
// release is the SLOT's own reference here too — the slot owns none, so the
// release dropped the FIELD's reference.
//
// `d(1) = 201` and `h.F(0) = 100`, so the program prints 200 x 301 = 60200.
//
// RED on the base: heap-use-after-free in `main`.
const char* kNotCaptured =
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
    "      var d := hn?.F ?? h.F; d := h.G; t := t + d(1);\n"
    "      t := t + h.F(0);\n"
    "    end for;\n"
    "    Console.WriteLine(t);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The PRODUCER twin: the reassignment stores a +1 PRODUCER (a lambda
// literal) instead of a borrowed field read. The producer's single +1
// becomes the slot's, so the slot owns it from that write on and the scope
// end gives it back — the ownership pairs exactly once.
//
// `k(1) = 101`, `d(1) = 301` and `h.F(0) = 100`, so the program prints
// 200 x 502 = 100400.
//
// RED on the base: heap-use-after-free in `main` (the write released the
// field's reference).
const char* kProducerReassign =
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
    "      var d := hn?.F ?? h.F; var k := lambda(x: int): int => d(x); t := t + k(1); d := lambda(x: int): int => x + 300; t := t + d(1);\n"
    "      t := t + h.F(0);\n"
    "    end for;\n"
    "    Console.WriteLine(t);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The PRODUCER-OPERAND twins (fix-forward #9529, v0.360). A `??` join whose
// operand is a +1 PRODUCER (a call that mints a fresh closure) is NOT the
// all-borrow meet §28.3.4's `a ?? b` row describes: when the producer is the
// arm taken, the join yields the PRODUCER's own reference, so the slot
// already owns the value it displaces and the write's release discharges that
// +1 exactly once.
//
// These two programs are the boundary controls of the fix-forward: they are
// CLEAN on the base (the base's forwarded-bind model releases the producer's
// +1 once — the write's release) and they LEAK under the UN-narrowed
// promotion of 793857804 (the alias arm's bind-time retain mints a SECOND
// reference that nothing releases): "SUMMARY: AddressSanitizer: 14400 byte(s)
// leaked in 400 allocation(s)" over 200 iterations.
//
// A corpus case cannot express this — it needs `assertNoLeak` over the loop
// and the ASan leg — so these are the suite's TWO gtest boundary controls
// (lane contract §7), each RED under the wrong fix the commit body names.
//
// `k(1) = 10` (the `Maybe` closure), `d(1) = 201` (`h.G`) and `h.F(0) = 100`,
// so the program prints 200 x 311 = 62200.
const char* kProducerOperandLeft =
    "module M;\n"
    "public class Hx\n"
    "  public F: (int) -> int;\n"
    "  public G: (int) -> int;\n"
    "  public constructor() F := lambda(x: int): int => x + 100; G := lambda(x: int): int => x + 200; end constructor;\n"
    "  public method Maybe(): ((int) -> int)?\n"
    "    return lambda(x: int): int => x + 9;\n"
    "  end Maybe;\n"
    "end Hx;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var t := 0;\n"
    "    for var i in 0 ..< 200 do\n"
    "      using var h := new Hx();\n"
    "      var hn: Hx? := h;\n"
    "      var d := hn?.Maybe() ?? h.F; var k := lambda(x: int): int => d(x); t := t + k(1); d := h.G; t := t + d(1) + h.F(0);\n"
    "    end for;\n"
    "    Console.WriteLine(t);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The producer operand on the RIGHT and taken (`hm` is null, so the join
// yields the producer's value): `k(1) = 8` (the `Make` closure),
// `d(1) = 201` (`h.G`) and `h.F(0) = 100`, so the program prints
// 200 x 309 = 61800.
const char* kProducerOperandRight =
    "module M;\n"
    "public class Hx\n"
    "  public F: (int) -> int;\n"
    "  public G: (int) -> int;\n"
    "  public constructor() F := lambda(x: int): int => x + 100; G := lambda(x: int): int => x + 200; end constructor;\n"
    "  public method Make(): (int) -> int\n"
    "    return lambda(x: int): int => x + 7;\n"
    "  end Make;\n"
    "end Hx;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var t := 0;\n"
    "    for var i in 0 ..< 200 do\n"
    "      using var h := new Hx();\n"
    "      var hm: Hx? := null;\n"
    "      var d := hm?.F ?? h.Make(); var k := lambda(x: int): int => d(x); t := t + k(1); d := h.G; t := t + d(1) + h.F(0);\n"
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
// §28.3.4 + §28.9 + §27.5 (v0.360): a function-typed local bound from a `??`
// join of two BORROWED operands owns no reference; the reassignment releases
// the value it displaces as the SLOT's own, so the slot must own it.
//
// RED on the base: heap-use-after-free in `main` (the field's reference was
// dropped by the write). GREEN with the fix: the program prints 80400 and
// leaks nothing.
BEZEL_TEST(closure_capture_join_borrow_reassign_uaf_9529,
           issue_repro_join_of_borrows_captured_then_reassigned) {
    expectClean(runAotChecked(kIssueRepro), 0, "80400\n");
}

// The NON-CAPTURED twin: the same join and the same reassignment with no
// lambda capturing the local. The write's release is the slot's own
// reference either way.
//
// RED on the base: heap-use-after-free in `main`.
BEZEL_TEST(closure_capture_join_borrow_reassign_uaf_9529,
           join_of_borrows_reassigned_without_a_capture) {
    expectClean(runAotChecked(kNotCaptured), 0, "60200\n");
}

// The PRODUCER twin: the reassignment stores a +1 producer (a lambda
// literal). The producer's single +1 becomes the slot's and the scope end
// gives it back — the ownership pairs exactly once.
//
// RED on the base: heap-use-after-free in `main`.
BEZEL_TEST(closure_capture_join_borrow_reassign_uaf_9529,
           join_of_borrows_captured_then_reassigned_with_a_producer) {
    expectClean(runAotChecked(kProducerReassign), 0, "100400\n");
}

// ── THE FIX-FORWARD'S BOUNDARY CONTROLS (fix-forward #9529, v0.360) ───────────
// A `??` join whose operand is a +1 PRODUCER is not the all-borrow meet
// §28.3.4's `a ?? b` row describes: when the producer is the arm taken, the
// join yields the PRODUCER's reference and the slot already owns it, so the
// slot must NOT take a second reference of its own at the bind.
//
// These rows are GREEN on the base and RED under the un-narrowed promotion of
// 793857804 (which leaked 14400 B in 400 allocations over the 200 iterations)
// — they pin the narrowing.
BEZEL_TEST(closure_capture_join_borrow_reassign_uaf_9529,
           join_with_a_producer_operand_on_the_left_leaks_nothing) {
    expectClean(runAotChecked(kProducerOperandLeft), 0, "62200\n");
}

BEZEL_TEST(closure_capture_join_borrow_reassign_uaf_9529,
           join_with_a_producer_operand_on_the_right_leaks_nothing) {
    expectClean(runAotChecked(kProducerOperandRight), 0, "61800\n");
}
