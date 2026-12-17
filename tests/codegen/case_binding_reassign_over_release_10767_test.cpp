// fix #10767 (§19.3 / §28.9 / §29.7 / §30.1, v0.362): the STRING-typed and
// the DEFERRED-ACTIVATION twins of #10758 — a `case` binding whose arm let
// go of a reference it never owned, or did not keep the one it needed.
//
// THE RULE. §19.3 (*Pattern binding and ownership*, v0.362): a pattern binding
// "is non-destructive on the scrutinee: the scrutinee retains whatever
// ownership state it had, and the bound name is a borrow whose source is the
// scrutinee's source ... for runtime-managed scrutinees (string, function
// values), the binding is a shared reference." §28.9 (v0.362): both kinds are
// runtime-managed — "the type's lifetime is managed by the runtime without
// user involvement" — so a holder that owns a reference gives it back exactly
// once, and the runtime keeps the value alive while a holder still names it.
//
// THE DEFECTS, MEASURED on r30-c1 @ 9684a7004 (`--sanitize=address`, 200
// iterations):
//   * a reassigned STRING binding aborts with "bezel: fatal: refcount
//     over-release (string)" — the overwrite released the SCRUTINEE's
//     reference out of the binding's slot (lowerStringLocalReassign), and the
//     source's own release then found it spent;
//   * a string binding whose source lets the value go inside the arm
//     (`sa.Clear()`) reads freed bytes: the arm held no reference of its own;
//   * a FUNCTION-typed binding in an `async` or iterator body is the
//     #10758 over-release again: the arm's pin was not taken in a
//     state-machine body at all (the pin was a stack slot, and §30.1 says "a
//     frame outlives the synchronous call; stack slots cannot enter it").
//
// THE FIX. The arm takes a reference of its own for a `string` binding as for
// a function-typed one (Emitter::pinFnCaseArmBindings — the PIN), an overwrite
// moves the pin's reference to the new value and never touches the
// scrutinee's, and in a state-machine body the pin lives in the frame's heap
// spill area; an iterator abandoned while suspended in the arm gives the
// pin's reference back on its Dispose (§29.7: the state machine "Runs the
// pending cleanup actions active at the point of suspension").
//
// FAIL-WITHOUT / PASS-WITH. Every row is RED on the base (the §28.9
// over-release abort or an AddressSanitizer report; measured with the fix's
// source reverted, --no-results-cache: 0 passed, 6 failed) and GREEN with the
// fix.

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

// THE ISSUE'S OWN REPRO, verbatim (issue #10767's body, part 1): a `case`
// over an `Array<string>` element, the binding REASSIGNED to a fresh string
// inside the arm, the array cleared, and the binding read afterwards. The
// lengths of "x0".."x199" sum to 10*2 + 90*3 + 100*4 = 690.
//
// RED on the base: "bezel: fatal: refcount over-release (string)" (SIGABRT,
// exit 134, no output). GREEN with the fix: 690. Plain `runAot`: the
// program's unused helper methods and classes are the issue's, verbatim; the
// leak-free twin with the leak oracle armed is the next row.
BEZEL_TEST(case_binding_reassign_over_release_10767,
           string_case_binding_reassigned_issue_repro_spec_19_3) {
    const std::string source =
        "module M; "
        "import System; "
        "type Fn := () -> int; "
        "public record R(F: Fn); "
        "public class H "
        "  public cb: Fn; "
        "  public constructor(k: int) this.cb := lambda() => k; end constructor; "
        "end H; "
        "public class Box "
        "  public f: Fn; "
        "  public constructor() this.f := lambda() => 0; end constructor; "
        "end Box; "
        "public class Program "
        "  static method Fill(d: Array<Fn>, k: int) "
        "    var h := new H(k); "
        "    d.Add(h.cb); "
        "  end Fill; "
        "  static method Ret(a: Array<Fn>, i: int): Fn "
        "    case a[0] of var g => do g := lambda() => i + 1; a.Clear(); return g; end end case; "
        "    return lambda() => 0; "
        "  end Ret; "
        "  static method RetEarly(a: Array<Fn>, i: int): int "
        "    case a[0] of var g => do g := lambda() => i; a.Clear(); if i >= 0 then return g(); end if; end end case; "
        "    return 0; "
        "  end RetEarly; "
        "  static method Thrower(a: Array<Fn>, i: int): int "
        "    case a[0] of var g => do g := lambda() => i; a.Clear(); if (i / 2) * 2 = i then throw new Exception(\"x\"); end if; return g(); end end case; "
        "    return 0; "
        "  end Thrower; "
        " "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var i in 0 ..< 200 do "
        "      var a := new Array<Fn>(); Program.Fill(a, i); "
        "      var b := new Array<Fn>(); Program.Fill(b, i + 1000); "
        "      var sa := new Array<string>(); sa.Add(\"s\" + i.ToString()); case sa[0] of var s => do s := \"x\" + i.ToString(); sa.Clear(); t := t + s.Length; end end case; "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program; ";
    auto r = runAot(source);
    didNotCrash(r, 0, "690\n");
}

// The string binding reassigned, on the CHECKED path (AddressSanitizer over
// the generated module, LeakSanitizer at exit), 200 iterations: the arm's
// reference — moved from the scrutinee's value to the fresh one — is given
// back exactly once.
//
// RED on the base (MEASURED: the run stops on an AddressSanitizer report — the
// overwrite released the array's element). GREEN with the fix.
// Also the boundary control for a plausible wrong fix that merely DROPS the
// release at the overwrite (the over-release goes away, and the row above is
// green): the fresh string's own reference would then never be given back,
// and LeakSanitizer reports it here.
BEZEL_TEST(case_binding_reassign_over_release_10767,
           string_case_binding_reassigned_leaks_nothing_spec_28_9) {
    const std::string source =
        "module M; "
        "import System; "
        "public class Program "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var i in 0 ..< 200 do "
        "      var sa := new Array<string>(); sa.Add(\"s\" + i.ToString()); "
        "      case sa[0] of var s => do s := \"x\" + i.ToString(); sa.Clear(); t := t + s.Length; end end case; "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAotChecked(source);
    expectClean(r, 0, "690\n");
}

// The string binding NOT reassigned, its source letting the value go inside
// the arm: the name must still read a live string (§28.9: the runtime keeps
// it alive while a holder names it — the arm's own reference).
//
// RED on the base (MEASURED on the checked path: "refcount over-release
// (string)" — the plain build reads the freed element, an AddressSanitizer
// heap-use-after-free). GREEN with the fix.
BEZEL_TEST(case_binding_reassign_over_release_10767,
           string_case_binding_source_released_in_arm_spec_19_3) {
    const std::string source =
        "module M; "
        "import System; "
        " "
        "public class Program "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var i in 0 ..< 200 do "
        "      var sa := new Array<string>(); "
        "      sa.Add(\"a\" + i.ToString()); "
        "      case sa[0] of var s => do sa.Clear(); t := t + s.Length; end end case; "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program; ";
    auto r = runAotChecked(source);
    expectClean(r, 0, "690\n");
}

// Issue #10767 part 2: a FUNCTION-typed binding reassigned in an `async`
// body (probe `async.bzl` of the issue's review). The lambda captures the
// loop variable: 0 + 1 + ... + 199 = 19900.
//
// RED on the base: "refcount over-release (closure)". GREEN with the fix (the
// pin lives in the frame's spill area, §30.1).
BEZEL_TEST(case_binding_reassign_over_release_10767,
           fn_case_binding_reassigned_in_async_body_spec_30_1) {
    const std::string source =
        "module M; "
        "import System; "
        "type Fn := () -> int; "
        "public record R(F: Fn); "
        "public class H "
        "  public cb: Fn; "
        "  public constructor(k: int) this.cb := lambda() => k; end constructor; "
        "end H; "
        "public class Box "
        "  public f: Fn; "
        "  public constructor() this.f := lambda() => 0; end constructor; "
        "end Box; "
        "public class Program "
        "  static method Fill(d: Array<Fn>, k: int) "
        "    var h := new H(k); "
        "    d.Add(h.cb); "
        "  end Fill; "
        "  static method Ret(a: Array<Fn>, i: int): Fn "
        "    case a[0] of var g => do g := lambda() => i + 1; a.Clear(); return g; end end case; "
        "    return lambda() => 0; "
        "  end Ret; "
        "  static method RetEarly(a: Array<Fn>, i: int): int "
        "    case a[0] of var g => do g := lambda() => i; a.Clear(); if i >= 0 then return g(); end if; end end case; "
        "    return 0; "
        "  end RetEarly; "
        "  static method Thrower(a: Array<Fn>, i: int): int "
        "    case a[0] of var g => do g := lambda() => i; a.Clear(); if (i / 2) * 2 = i then throw new Exception(\"x\"); end if; return g(); end end case; "
        "    return 0; "
        "  end Thrower; "
        " "
        "  static async method Pick(a: Array<Fn>, i: int): Task<int> "
        "    case a[0] of var g => do g := lambda() => i; a.Clear(); return await Task.FromResult(g()); end end case; "
        "    return 0; "
        "  end Pick; "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var i in 0 ..< 200 do "
        "      var a := new Array<Fn>(); Program.Fill(a, i); "
        "      var b := new Array<Fn>(); Program.Fill(b, i + 1000); "
        "      using var k := Program.Pick(a, i); t := t + k.Result; "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program; ";
    auto r = runAotChecked(source);
    expectClean(r, 0, "19900\n");
}

// Issue #10767 part 2, the ITERATOR body: a function-typed binding reassigned
// in an arm that YIELDS, the enumeration abandoned (`break`) while the body
// is suspended inside the arm. The first value is i + 1: the sum is 20100.
//
// RED on the base: "refcount over-release (closure)". GREEN with the fix.
// Also the boundary control for a wrong fix that moves the pin into the frame
// but does not give it back on the iterator's Dispose (§29.7): MEASURED, the
// pin's reference then leaks once per abandoned enumeration, and
// LeakSanitizer reports it here.
BEZEL_TEST(case_binding_reassign_over_release_10767,
           fn_case_binding_iterator_abandoned_in_arm_spec_29_7) {
    const std::string source =
        "module M; "
        "import System; "
        "type Fn := () -> int; "
        "public class H "
        "  public cb: Fn; "
        "  public constructor(k: int) this.cb := lambda() => k; end constructor; "
        "end H; "
        "public class Program "
        "  static method Gen(a: Array<Fn>, i: int): IEnumerable<int> "
        "    case a[0] of var g => do g := lambda() => i + 1; a.Clear(); yield return g(); yield return g() + 1; end end case; "
        "  end Gen; "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var i in 0 ..< 200 do "
        "      var a := new Array<Fn>(); var h := new H(i); a.Add(h.cb); "
        "      for var x in Program.Gen(a, i) do t := t + x; break; end for; "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program; ";
    auto r = runAotChecked(source);
    expectClean(r, 0, "20100\n");
}

// The STRING binding in an iterator body: the source lets the value go, the
// arm yields the name's length, and the enumeration is abandoned while
// suspended in the arm.
//
// RED on the base: an AddressSanitizer report (the name read the freed
// element). GREEN with the fix.
BEZEL_TEST(case_binding_reassign_over_release_10767,
           string_case_binding_iterator_abandoned_in_arm_spec_29_7) {
    const std::string source =
        "module M; "
        "import System; "
        "type Fn := () -> int; "
        "public class Program "
        "  static method Gen(sa: Array<string>): IEnumerable<int> "
        "    case sa[0] of var s => do sa.Clear(); yield return s.Length; yield return s.Length + 1; end end case; "
        "  end Gen; "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var i in 0 ..< 200 do "
        "      var sa := new Array<string>(); sa.Add(\"a\" + i.ToString()); "
        "      for var x in Program.Gen(sa) do t := t + x; break; end for; "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program; ";
    auto r = runAotChecked(source);
    expectClean(r, 0, "690\n");
}

}  // namespace
