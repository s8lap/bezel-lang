// fix #10758 (§19.3 / §28.9, v0.361): reassigning a function-typed `case`
// BINDING released a reference the binding never owned.
//
// THE RULE. §19.3 (*Pattern binding and ownership*, v0.361): a pattern binding
// "is non-destructive on the scrutinee: the scrutinee retains whatever
// ownership state it had, and the bound name is a borrow whose source is the
// scrutinee's source ... for runtime-managed scrutinees (string, function
// values), the binding is a shared reference." §28.9 (v0.361): a function-typed
// value is runtime-managed — "the type's lifetime is managed by the runtime
// without user involvement" — so the runtime keeps the closure alive while a
// holder still names it, and a holder that owns a reference gives it back
// exactly once.
//
// THE DEFECT. MEASURED on r30-c1 @ 6eb9781cc, `--sanitize=address`, 200
// iterations: `case a[0] of var g => do g := lambda() => i; a.Clear();
// t := t + g(); end end case;` aborts with "bezel: fatal: refcount
// over-release (closure) — two releases for one reference; terminating per
// §28.9" (the runtime's own §28.9 guard, exit 134).
//
// WHICH REFERENCE. The binding's slot holds a BORROW (§19.3) — it names the
// SCRUTINEE's value (the array's element), whose reference the SOURCE owns.
// The reference the arm took for the binding lives in the arm's PIN slot
// (narrow #10028, `Emitter::pinFnCaseArmBindings`). The reassignment released
// the DISPLACED value out of the binding's slot — and since the slot held the
// scrutinee's value, that release spent the SCRUTINEE'S reference (the
// array's element's), which the binding never owned. The arm's own pin release
// then drove the count below the reference the source still held.
//
// THE FIX. The pin IS the binding slot's reference. An overwrite of such a
// binding moves that reference from the displaced value to the new one (a +1
// producer transfers its reference into the pin, a borrow is retained for it)
// and releases nothing else: the scrutinee's reference is the source's and is
// never touched. The slot therefore holds exactly ONE reference, as the
// +1-slot rule requires.
//
// ORACLE. Row 1 is the issue's own repro, VERBATIM, on the plain `runAot`
// path: it asserts the program RAN, exited 0 and printed exactly what it
// prints — so the base's §28.9 over-release abort (a SIGABRT, so the program
// does not run) fails the row. Row 2 is the same program with the leak
// oracle armed (`runAotChecked`: AddressSanitizer over the GENERATED module
// and LeakSanitizer at exit) and with the one unused class instance of the
// issue's program removed — a class local is disposed at its scope end only
// under the `using var` ceremony (§28.3's discharge requirement), so the
// issue's program leaks that one instance BY ITSELF (64 bytes, once), and a
// leak oracle cannot judge a program that leaks. Row 2 therefore asserts the
// stdout, the exit code, that neither AddressSanitizer nor the runtime's
// §28.9 over-release check fired, and — over 200 iterations — that
// LeakSanitizer counted nothing.
//
// FAIL-WITHOUT / PASS-WITH. Both rows are RED on the base (the §28.9
// over-release abort) and GREEN with the fix.
//
// NOT IN SCOPE (measured, reported in the handback): a TYPED binding
// (`var g: F`), which is not pinned at all (narrow #10028's own "not
// changed" list), and a binding in an `async` / iterator body.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// Every diagnostic the harness produced, concatenated: the sanitizer report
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
// with the program's own exit code and the exact expected output, and
// neither AddressSanitizer nor the runtime's §28.9 over-release check fired.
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

// THE ISSUE'S OWN REPRO, verbatim (issue #10758's body): a `case` over an
// `Array<Fn>` element, the function-typed binding REASSIGNED inside the arm,
// the array's element reference given back inside the arm, and the binding
// called afterwards. The lambda captures the loop variable, so the sum is
// 0 + 1 + ... + 199 = 19900.
//
// RED on the base: "bezel: fatal: refcount over-release (closure) — two
// releases for one reference; terminating per §28.9" (SIGABRT, exit 134, no
// output). GREEN with the fix: 19900.
//
// The program's own `var hold := new Hold();` is an UNDISPOSED class local
// (§28.3's discharge requirement: a class local is disposed at its scope end
// only under the `using var` ceremony), so the program leaks that one
// instance BY ITSELF — 64 bytes, once, not per iteration. This row is
// therefore on the plain `runAot` path: the leak oracle's own "report" mode
// NOTES a leak instead of failing a row, and the row's subject (no abort,
// exact stdout) is what it judges. The SECOND row below is the leak-free
// program, on the checked path with the leak oracle armed.
BEZEL_TEST(fn_case_binding_reassign_over_release_10758,
           case_binding_reassigned_takes_its_own_reference_spec_19_3) {
    const std::string source =
        "module M; "
        "import System; "
        "type Fn := () -> int; "
        "public record R(F: Fn); "
        "public record R2(F: Fn, G: Fn); "
        "public record RS(S: string, F: Fn); "
        "public record Outer(Inner: R, G: Fn); "
        "public class H "
        "  public cb: Fn; "
        "  public constructor(k: int) this.cb := lambda() => k; end constructor; "
        "end H; "
        "public class Hold "
        "  public f: Fn; "
        "  public g: Fn?; "
        "  public r: R; "
        "  public constructor() this.f := lambda() => 0; this.g := null; this.r := new R(lambda() => 0); end constructor; "
        "  public method UseThis(i: int): int "
        "    var r := new R(this.f); "
        "    this.f := lambda() => 0 - 7; "
        "    return r.F(); "
        "  end UseThis; "
        "end Hold; "
        "public class Program "
        "  static method Fill(d: Array<Fn>, k: int) "
        "    var h := new H(k); "
        "    d.Add(h.cb); "
        "  end Fill; "
        "  static method FillD(d: Dictionary<int, Fn>, k: int) "
        "    var h := new H(k); "
        "    d.Add(0, h.cb); "
        "  end FillD; "
        "  static method CC(a: Array<Fn>, g: Fn): int "
        "    a.Clear(); "
        "    return g(); "
        "  end CC; "
        "  static method Mk(k: int): Fn return lambda() => k; end Mk; "
        "  static method RetIdx(a: Array<Fn>): Fn return a[0]; end RetIdx; "
        "  public static method Main(): int "
        "    var t := 0; "
        "    var hold := new Hold(); "
        "    for var i in 0 ..< 200 do "
        "      var a := new Array<Fn>(); Program.Fill(a, i); "
        "      var b := new Array<Fn>(); Program.Fill(b, i); "
        "      var d := new Dictionary<int, Fn>(); Program.FillD(d, i); "
        "      case a[0] of var g => do g := lambda() => i; a.Clear(); t := t + g(); end end case; "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAot(source);
    didNotCrash(r, 0, "19900\n");
}

// The SAME program with the ONE unused class instance of the issue's program
// removed (`var hold := new Hold();` — the `Hold` class and its `UseThis`
// method stay, so the program's shape is unchanged): the program is then
// leak-free, and this row pins on the CHECKED path (AddressSanitizer over
// the GENERATED module, LeakSanitizer at exit) that the arm's own reference
// is given back exactly once over 200 iterations.
//
// RED on the base: the same §28.9 over-release abort (the program aborts
// before it can leak, so the row fails on the abort, not on the leak).
// GREEN with the fix.
//
// This row is also the BOUNDARY CONTROL for a plausible wrong fix that
// suppresses the reassignment's release but keeps the pin's: the pin's
// reference would then never be given back and LeakSanitizer would report
// the arm's reference (40 bytes per iteration) — this row is red under that
// wrong fix, and green on the base and on the tip.
BEZEL_TEST(fn_case_binding_reassign_over_release_10758,
           case_binding_reassigned_leaks_nothing_spec_28_9) {
    const std::string source =
        "module M; "
        "import System; "
        "type Fn := () -> int; "
        "public record R(F: Fn); "
        "public class H "
        "  public cb: Fn; "
        "  public constructor(k: int) this.cb := lambda() => k; end constructor; "
        "end H; "
        "public class Program "
        "  static method Fill(d: Array<Fn>, k: int) "
        "    var h := new H(k); "
        "    d.Add(h.cb); "
        "  end Fill; "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var i in 0 ..< 200 do "
        "      var a := new Array<Fn>(); Program.Fill(a, i); "
        "      case a[0] of var g => do g := lambda() => i; a.Clear(); t := t + g(); end end case; "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAotChecked(source);
    expectClean(r, 0, "19900\n");
}

}  // namespace
