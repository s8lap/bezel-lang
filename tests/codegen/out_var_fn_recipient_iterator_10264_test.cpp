// fix #10264 (§22.4 / §29.3 / §28.9, v0.361): in an ITERATOR body, an inline
// `out var` recipient of a FUNCTION type that no lambda captures is not carried
// across a `yield`: a read of it after the first `yield return` finds null and
// `MoveNext` crashes (SIGSEGV, a read of address 8).
//
// THE RULES.
//   §22.4 (v0.361), *`out var` declarations*: "`out var name` declares a new
//     variable inline" — an ordinary local of the enclosing block, whose scope
//     is "the enclosing block, from the call onward".
//   §29.3 (v0.361), *Iterator methods*: "The compiler translates the body into
//     the equivalent state-machine implementation of `IEnumerator<T>`" — a
//     local of the body lives across a `yield return`, so the activation that
//     resumes past the `yield` sees it.
//   §28.9 (v0.361), *Runtime-managed types*: every reference to a function
//     value is given back exactly once.
//
// THE DEFECT. The frame field for an inline `out var` recipient is RESERVED
// (collectOutVarSuspendLocals pushes a pointer-wide field for every inline
// `out var` / `out using var` recipient, fix #3981) but it was WIRED only for
// a `string`-typed recipient (registerOutVarStringRelease, fix #3981), an
// `out using var` recipient (ensureOutVarSlots, fix #3981) and a CAPTURED
// recipient (mapCapturedOutVarSuspendLocal, fix #9742). An UNCAPTURED
// function-typed recipient's field stayed unwired, so the recipient's alloca
// was local to ONE MoveNext activation: the next activation read a fresh
// (null) slot and the function value the callee had stored was gone — the
// issue's SEGV, a read of address 8 in `bz$iter$M.Program$Gen$MoveNext`.
// The `string` twin (`FreshS(out var h, n)`) and the declared-local twin
// (`var h: () -> int := …; FreshN(out h, n)`) were clean, because their
// storage IS frame-backed.
//
// The second half is the SAME root cause seen from §28.9: no scope of the
// state-machine body gave the reference back, so the closure leaked once per
// enumeration — 15200 bytes in 600 allocations over 200 enumerations (the
// closure env, the closure itself and its capture cell; the env's destructor
// is the only thing that frees the cell).
//
// MEASURED on the base (r30-c1 @ b5d1be024), row 1: "AddressSanitizer: SEGV
// on unknown address 0x000000000008 … in bz$iter$M.Program$Gen$MoveNext".
// MEASURED on the base, row 2: "SUMMARY: AddressSanitizer: 15200 byte(s)
// leaked in 600 allocation(s)" (the issue's own leak twin).
//
// THE FIX. The recipient is hoisted into the iterator frame like any other
// local of the body that lives across a yield (mapSuspendLocalSlot wires the
// reserved field into the per-suspend spill/restore), and the reference the
// callee's store adopted is given back at the recipient's scope end (§28.9).
//
// ORACLE. `runAotChecked` — the checked AOT path with the AddressSanitizer pass
// over the GENERATED module and LeakSanitizer at exit. Each row asserts the
// program's own stdout and exit code as well as the leak count, so a silent
// zero-fill cannot pass, and each program LOOPS (200 enumerations inside the
// program — the issue's own repro), so a per-enumeration leak cannot hide
// under the sanitizer's noise.
//
// FAIL-WITHOUT / PASS-WITH. Row 1 is RED on the base (the SEGV) and row 2 is
// RED on the base (the leak count); both are GREEN with the fix.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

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

// The program ran to completion: it compiled, the sanitizer leg really ran
// (a toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the exact expected output,
// and neither AddressSanitizer nor the runtime's §28.9 over-release check
// fired. `runAotChecked` reports an abort and any sanitizer report as
// `ran == false`.
void didNotCrash(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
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

void expectClean(const JitResult& r, int exitCode, const std::string& out) {
    didNotCrash(r, exitCode, out);
    assertNoLeak(r);
}

// The issue's own program, verbatim: an inline `out var` recipient of a
// FUNCTION type, read AFTER the first `yield return`.
const char* kIssueRepro = R"BZL(
module M;
import System;
public class Program
  public static method FreshN(out x: () -> int, n: int) x := lambda() => n; end FreshN;
  public static method Gen(n: int): IEnumerable<int>
    FreshN(out var h, n);
    yield return h() + 1;
    yield return h();
  end Gen;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do for var v in Gen(i) do sum := sum + v; end for; end for;
    Console.WriteLine(sum); return 0;
  end Main;
end Program;
)BZL";

// The issue's own LEAK twin: the same recipient, read only BEFORE the first
// `yield` — so the program RUNS on the base, and the defect it shows is the
// reference that is never given back (§28.9).
const char* kLeakTwin = R"BZL(
module M;
import System;
public class Program
  public static method FreshN(out x: () -> int, n: int) x := lambda() => n; end FreshN;
  public static method Gen(n: int): IEnumerable<int>
    FreshN(out var h, n);
    var a := h() + 1;
    yield return a;
    yield return 7;
  end Gen;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do for var v in Gen(i) do sum := sum + v; end for; end for;
    Console.WriteLine(sum); return 0;
  end Main;
end Program;
)BZL";

}  // namespace

// Row 1: the issue's literal repro. Per enumeration: (n + 1) + n.
BEZEL_TEST(codegen_out_var_fn_recipient_iterator_10264,
           issue_repro_fn_recipient_read_after_yield_spec_22_4_29_3) {
    expectClean(runAotChecked(kIssueRepro), 0, "40000\n");
}

// Row 2: the issue's leak twin. Per enumeration: (n + 1) + 7.
BEZEL_TEST(codegen_out_var_fn_recipient_iterator_10264,
           fn_recipient_read_before_yield_releases_the_closure_spec_28_9) {
    expectClean(runAotChecked(kLeakTwin), 0, "21500\n");
}
