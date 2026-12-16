// Codegen / §27.5, §28.9 — issue #8780: a RECORD-constructor parameter that a
// lambda captures (alongside a string local) must read its OWN value, both
// when the record is constructed in a LOOP inside a TRY, and when the closure
// is KEPT and invoked after the construction.
//
// THE SPEC.
//
//   * §27.5 "Closures" (v0.361): "A lambda may reference variables from its
//     enclosing scope. Captured variables are heap-allocated in a closure
//     object, a `ref` or `out` parameter excepted (below). Modifications to a
//     captured variable inside the lambda are visible outside, and vice versa."
//     The closure reads the captured VARIABLE, so a constructor parameter the
//     closure captured reads the value THAT CONSTRUCTION wrote into it — not
//     another construction's, and not a default.
//   * §28.9 "Runtime-managed types" (v0.361): "the type's lifetime is managed
//     by the runtime without user involvement" — so the capture cell the
//     closure heap-allocated for the parameter is reclaimed exactly once, by
//     the scope that owns it, and a closure that OUTLIVES the construction
//     still reads a live cell.
//
// THE DEFECT AS REPORTED (#8780, measured by review lane r42-rev-s39 on base
// b279e8daf).
//
//   * Repro 1 (the row below, verbatim): a record constructor whose body
//     captures the parameter `x` beside a string local `s`; the record is
//     constructed inside a `try` in a loop. Expected
//     `[0]T,[1]3,[2]4,[3]T,`; actual `[0]T,[0]T,[0]T,[0]T,` — `x` read 0 for
//     every construction.
//   * Repro 2: the same constructor, but the closure is STORED in a record
//     property and invoked after the construction. Expected 20590 over
//     `i in 0..199`; actual 690 (the string lengths only) — `x` read 0 there
//     too.
//
// THE FIXING FAMILY (all ancestors of r30-c1): `a3bab4d22` (#8765 — scope the
// inlined-ctor parameter depth to the body it was set for), `6e64f0daa` (#9659
// — an inlined constructor's parameter written in a loop and captured there
// shares ONE cell per construction) and `6f28a51df` (#9702 — the accessor's
// twin). The behaviour was ALREADY FIXED on r30-c1 when this lane ran
// (review lane rev-m09 measured Repro 1 printing `[0]T,[1]3,[2]4,[3]T,`);
// what was missing was a row pinned to the issue NUMBER, so a regression of
// this behaviour would have been caught only by the #8765/#9702 rows.
//
// THE BASE ARM MEASURED FOR THE FAIL-WITHOUT LEG, AND HOW IT WAS BUILT.
//
//   The base is the fix's PARENT: `a3bab4d22~1` = `b2f69eacb` (Nov 19). That
//   tree does NOT compile on this box (Fedora 45's LLVM 23), because the repo
//   migrated to LLVM 23 LATER, in `ecbdabbb3` (Nov 25). The base arm is
//   therefore `b2f69eacb` PLUS the two upstream BUILD-ONLY commits that came
//   after it:
//     * `ecbdabbb3` ("build: compile against LLVM 23 (Fedora 45)") — applied
//       as-is; it renames three removed LLVM APIs and says "No behaviour change
//       is intended".
//     * `e40d2bc46` ("build: read an open block's terminator as null on LLVM
//       23") — LLVM 23's `getTerminator()` returns the last instruction of an
//       UNTERMINATED block instead of null, so codegen's "is this block
//       terminated yet?" checks skipped work and the compiler emitted IR that
//       LLVM 23's verifier rejects ("does not have terminator!"). Its
//       cherry-pick conflicts with the base tree, so the change was applied
//       mechanically (`getTerminator()` → `getTerminatorOrNull()` at the same
//       sites). It is upstream's own change and the TIP contains it.
//   On that base arm the three rows print exactly what the issue reports:
//   row 1 `[0]T,[0]T,[0]T,[0]T,`, row 2 `690`, and row 3's 200-iteration
//   program both prints the wrong pattern AND leaks (LeakSanitizer: "Direct
//   leak of 4 byte(s) in 1 object(s)").
//
// THE ORACLE. `runAot` (the AOT path: fork-isolated `Driver::compileFile` +
// clang link + native exec). The in-process JIT harness is deprecated. The
// leak row arms LeakSanitizer by CONSTRUCTION, through the
// `BEZEL_AOT_DETECT_LEAKS` knob that `runAot` reads (issue #4638) and that
// this file sets around the row itself — not through the environment the
// suite happens to run in.
//
// ROW 2's DEVIATIONS FROM THE ISSUE'S LITERAL REPRO 2, AND WHY (both
// MEASURED, not assumed).
//
//   1. THE HOLDER: the issue's Repro 2 stores the closure in a RECORD
//      property. That shape SEGFAULTS on r30-c1 — MEASURED: exit status 139,
//      and under ASan "heap-use-after-free ... READ of size 8 ... freed by
//      thread T0 here: ... in bz_closure_release
//      src/runtime/bezel_runtime_refcounting.cpp" — which is the separately
//      filed, still OPEN #10565 ("a RECORD's lambda-valued field initializer
//      frees the closure the field still names"), NOT this issue. The
//      record's function-typed component does not retain the closure cell, so
//      the call through the field reads freed memory. A row asserting the
//      spec-correct value on that program would be RED for a defect another
//      issue owns, so it is not a row here. Row 2 keeps the same SUBJECT — a
//      KEPT closure reading the captured parameter's own value — on the CLASS
//      path, which #10565 measures as clean.
//   2. THE CLASS IS GENERIC (`P<T>`): the captured-parameter semantics under
//      test are the same, but on the BASE the non-generic class twin already
//      prints the spec-correct 20590, so it would pin NOTHING (a row that is
//      green before the fix pins no behaviour). The generic twin prints 690 on
//      the base — the same wrong value the issue's literal Repro 2 prints —
//      and 20590 on the tip. (The discriminator is the string local `s`
//      captured BESIDE the parameter: without it, both the generic and the
//      non-generic class are already correct on the base.)

#include <cstdlib>
#include <string>

#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// Every diagnostic the harness produced, concatenated — the sanitizer report
// the AOT harness embeds in the diagnostic message when ASan / LSan fires.
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// Save/restore `BEZEL_AOT_DETECT_LEAKS` around a row.
//
// This knob is what arms LeakSanitizer for a `runAot` program (issue #4638):
// `runAot` reads it, and a non-Off mode implies the ASan link (LeakSanitizer
// here is the ASan runtime's exit-time check). Setting it HERE — around the
// row — is what makes the leak assertion load-bearing rather than vacuous:
// with the knob unset the row would run a program with no LSan at all and
// would report "no leak" for a program that leaks.
//
// The scope also keeps the knob from leaking INTO other rows of the same
// process: the gate may run a whole shard with it set.
class LeakEnv {
public:
    explicit LeakEnv(const char* value) {
        const char* prev = std::getenv("BEZEL_AOT_DETECT_LEAKS");
        had_ = prev != nullptr;
        if (had_) prev_ = prev;
        if (value) ::setenv("BEZEL_AOT_DETECT_LEAKS", value, /*overwrite=*/1);
        else       ::unsetenv("BEZEL_AOT_DETECT_LEAKS");
    }
    ~LeakEnv() {
        if (had_) ::setenv("BEZEL_AOT_DETECT_LEAKS", prev_.c_str(), 1);
        else      ::unsetenv("BEZEL_AOT_DETECT_LEAKS");
    }
    LeakEnv(const LeakEnv&) = delete;
    LeakEnv& operator=(const LeakEnv&) = delete;
private:
    bool had_ = false;
    std::string prev_;
};

// The program ran to completion: it compiled, it ran, it exited with the
// program's own status, it printed exactly the expected output, and neither
// AddressSanitizer nor the runtime's §28.9 over-release check fired.
//
// The sanitizer check is on the DIAGNOSTIC text, not on the exit status: the
// harness reports a sanitizer failure as `exitCode == -1` plus a diagnostic
// carrying the report, and a program that leaks under LSan keeps its own exit
// status (`exitcode=0` is pinned by the harness).
void expectRan(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    const unsigned long long leakedAllocations = sawSummary ? leakedAllocs : 0ull;
    const unsigned long long leakedByteCount = sawSummary ? leakedBytes : 0ull;
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocations
                  << " allocation(s) / " << leakedByteCount
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(leakedAllocations, 0ull);
    BEZEL_EXPECT_EQ(leakedByteCount, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

// Repro 1's output over `n` constructions.
//
// Each construction prints "[" + x + "]" from the constructor body, and then
// EITHER the caught "T," (x mod 3 = 0 — the constructor throws) OR the value
// the closure read: `s.Length + x` where `s` is "q" + x.ToString(), so
// 1 + len(str(x)) + x.
std::string repro1Output(int n) {
    std::string out;
    for (int i = 0; i < n; ++i) {
        const std::string x = std::to_string(i);
        out += "[" + x + "]";
        if (i % 3 == 0) {
            out += "T,";
        } else {
            out += std::to_string(1 + static_cast<int>(x.size()) + i) + ",";
        }
    }
    return out;
}

}  // namespace

// ROW 1 — the issue's Repro 1, VERBATIM.
//
// A record constructor whose body forms a lambda local capturing the
// constructor's parameter `x` beside a string local `s`; the record is
// constructed inside a `try` in a loop, and the constructor throws for
// x mod 3 = 0.
//
// §27.5 (v0.361): the closure reads the captured variable, so each
// construction reads ITS OWN `x`: 3 for x = 1, 4 for x = 2.
//
// RED on the base (a3bab4d22~1 = b2f69eacb): the captured parameter reads 0
// for every construction, so the output is `[0]T,[0]T,[0]T,[0]T,`.
BEZEL_TEST(codegen_record_ctor_captured_param_loop_8780,
           record_ctor_param_captured_in_loop_reads_its_own_value_spec_28_9) {
    const std::string source = R"BZL(
module T;
public record P
  public readonly property Y: int;
  public constructor(x: int)
    var s := "q" + x.ToString();
    var f := lambda(): int => s.Length + x;
    Y := f();
    Console.Write("[" + x.ToString() + "]");
    if x mod 3 = 0 then
      throw new InvalidOperationException("boom");
    end if;
  end constructor;
end P;
public static class Program
  public static method Main(): int
    var i := 0;
    while i < 4 do
      try
        Console.Write(new P(i).Y.ToString() + ",");
      catch e: InvalidOperationException =>
        Console.Write("T,");
      end;
      i := i + 1;
    end;
    return 0;
  end;
end;
)BZL";
    expectRan(runAot(source), 0, "[0]T,[1]3,[2]4,[3]T,");
}

// ROW 2 — the issue's Repro 2's SUBJECT: the closure is KEPT past the
// construction and invoked afterwards, and it still reads the captured
// parameter's own value.
//
// TWO deviations from the issue's literal Repro 2, both MEASURED:
//
//   1. The holder is a CLASS field, not the record property the issue's
//      literal repro uses: on r30-c1 that record-property shape SEGFAULTS
//      (MEASURED: exit status 139, and under ASan a heap-use-after-free freed
//      by `bz_closure_release`) — that is the separately filed, still OPEN
//      #10565 ("a RECORD's lambda-valued field frees the closure the field
//      still names"), NOT this issue. A row asserting the spec-correct value
//      on that program would be red for a defect another issue owns, so it
//      cannot be a row here.
//   2. The class is GENERIC (`P<T>`). The captured-parameter semantics under
//      test are the same, but the defect is only OBSERVABLE on this path: on
//      the base, the non-generic class twin of this row already prints the
//      spec-correct 20590, so it would pin nothing (a row that is green
//      before the fix pins no behaviour). The generic twin prints 690 on the
//      base — the same wrong value the issue's literal Repro 2 prints — and
//      20590 on the tip.
//
// §27.5 (v0.361): the closure reads the captured variable, so the kept
// closure reads the `x` its own construction captured.
//
// The expected value is the sum over i in 0..199 of (1 + len(str(i)) + i):
// 19900 (the i) + 200 (the "q") + 490 (the digits) = 20590.
//
// RED on the base (a3bab4d22~1 = b2f69eacb): the captured parameter reads 0
// for every construction, so the sum is the string lengths only, 690.
BEZEL_TEST(codegen_record_ctor_captured_param_loop_8780,
           kept_closure_reads_the_captured_param_value_spec_28_9) {
    const std::string source = R"BZL(
module T;
public class P<T>
  public F: () -> int;
  public constructor(n: int)
    var s := "q" + n.ToString();
    var f := lambda(): int => s.Length + n;
    F := f;
  end constructor;
end P;
public static class Program
  public static method Main(): int
    var i := 0;
    var tot := 0;
    while i < 200 do
      var p := new P<string>(i);
      tot := tot + p.F();
      i := i + 1;
    end;
    Console.Write(tot);
    return 0;
  end;
end;
)BZL";
    expectRan(runAot(source), 0, "20590");
}

// ROW 3 — the issue's Repro 1 amplified to 200 constructions, with the
// LEAK oracle armed.
//
// §28.9 (v0.361): the capture cell the closure heap-allocated for the
// constructor's parameter is runtime-managed, so each of the 200
// constructions owes exactly one reclamation and none of them may leak.
//
// One construction per iteration is not a leak oracle (the leak hides in the
// sanitizer's noise), so the loop runs 200 times.
//
// RED on the base (a3bab4d22~1 = b2f69eacb): the captured parameter reads 0
// for every construction.
BEZEL_TEST(codegen_record_ctor_captured_param_loop_8780,
           record_ctor_param_capture_leaks_nothing_200x_spec_28_9) {
    const std::string source = R"BZL(
module T;
public record P
  public readonly property Y: int;
  public constructor(x: int)
    var s := "q" + x.ToString();
    var f := lambda(): int => s.Length + x;
    Y := f();
    Console.Write("[" + x.ToString() + "]");
    if x mod 3 = 0 then
      throw new InvalidOperationException("boom");
    end if;
  end constructor;
end P;
public static class Program
  public static method Main(): int
    var i := 0;
    while i < 200 do
      try
        Console.Write(new P(i).Y.ToString() + ",");
      catch e: InvalidOperationException =>
        Console.Write("T,");
      end;
      i := i + 1;
    end;
    return 0;
  end;
end;
)BZL";
    LeakEnv scope("strict");
    const JitResult r = runAot(source);
    expectRan(r, 0, repro1Output(200));
    assertNoLeak(r);
}
