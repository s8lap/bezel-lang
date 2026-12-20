// fix-forward of #10438 (spec §8.1 / §8.3 / §8.6 / §9.6 / §22.5, v0.363):
// the TWO-argument `Equals(other, ignoreCase)` of a `string` receiver
// evaluated the `ignoreCase` flag on the UNIVERSAL face and then DISCARDED
// it, so a reference-typed argument that holds a string at run time was
// compared CASE-SENSITIVELY and answered `false` where stdlib §9.6 answers
// `true`.
//
// THE DEFECT (issue #10438's fix, non-author review's FINDING 1). §9.6
// declares `public pure method Equals(other: string?, ignoreCase: bool):
// bool;` and says of §9.6's comparison group: "All comparison and equality
// methods in this version are ordinal (code-point-based), INCLUDING THE
// `ignoreCase` OVERLOADS — case-insensitive comparison compares each code
// point's simple Unicode case-folded form". The #10438 fix routed a
// non-`string` argument to §8.1's universal face — `Object.Equals(Object?)` —
// whose comparison (`lowerObjectEquals`) is the CASE-SENSITIVE content
// compare (`emitStringEq`). In the TWO-argument form that arm lowered the
// `ignoreCase` argument and threw the flag away:
//
//     if (!otherIsString) {
//         other = universalFace();      // the case-SENSITIVE comparison
//         if (!other) return nullptr;
//         if (!call.args[icSrc].value) return nullptr;
//         ignoreCase = lowerArg(icSrc); // evaluated …
//         return other;                 // … and DISCARDED
//     }
//
// MEASURED (base `fa676a92` vs the #10438 tip `5c8bbaf2e`, the same program):
//
//     var s: string := "abc";  var os: Object? := "ABC";
//     s.Equals(os, true)   BASE: True    TIP: False   ← the flip
//     s.Equals(o,  true)   BASE: True    TIP: False   ← the flip (a
//                             non-nullable `Object` argument, the same shape)
//
// The BASE's answer is the conforming one, and the tip's is a silent wrong
// answer (no diagnostic, no crash). The commit body of the #10438 fix said
// "BEHAVIOUR FLIPS: none", so the flip was UNNAMED — and nothing in the suite
// pinned it: every `ignoreCase` row (the `string`/`string?` argument rows) is
// on the OWN-TYPED path, which is unaffected.
//
// THE RULE. The flag belongs to the COMPARISON, not to the spelling of the
// argument: an `Object?` argument reaches §9.6's member through the slot and
// is compared BY CONTENT (§9.6: "a `string?` or `Object?` argument reaches it
// through the slot, null and non-strings unequal"), so when it holds a string
// at run time the content comparison is the CASE-FOLDED one when the flag is
// true — `"abc"` equals `"ABC"`. The fix-forward therefore carries the flag
// into the universal face: `lowerObjectEquals` takes the flag and its
// string/string arm selects the case-folded compare (`bz_str_equals_ignorecase`,
// the helper §9.6's own-typed two-argument arm already uses) when the flag is
// true.
//
// THE ROW. One row, nine answers, over ONE program:
//   1. `dot=`      — the ONE-argument form over the same argument: the
//                    case-SENSITIVE content compare, `False` (unchanged by
//                    this fix; the flag does not exist on that form);
//   2. `ic=`       — the TWO-argument form, `ignoreCase = true`: the
//                    case-folded compare, `True` (THE FLIP);
//   3. `ic_cs=`    — the same call with `ignoreCase = false`: the plain
//                    compare, `False` (unchanged);
//   4. `ic_nonnull=`— the same call with a NON-NULLABLE `Object` argument
//                    holding the same string: `True` (the second flipped
//                    shape);
//   5. `ic_class=` — an `Object?` argument holding a CLASS INSTANCE: `False`
//                    (a class instance is never a string — §4.6 — so there
//                    is no content to fold);
//   6. `ic_class_cs=` — the same call with `ignoreCase = false`: `False`;
//   7. `ic_owntyped=` — a `string?` argument (the OWN-TYPED path, which the
//                    #10438 fix did not touch): `True`;
//   8. `ic_nc=`    — the `?.` SPELLING of the same call (§7.5: "`x?.M`
//                    resolves `M` as `x.M` does"), `True`;
//   9. `ic_nc_cs=` — the `?.` spelling with `ignoreCase = false`: `False`.
//
// ORACLE. `runAotChecked` — the checked AOT path with the AddressSanitizer
// pass over the GENERATED module and LeakSanitizer at exit. The row asserts
// the program's own stdout and its exit code, so a silent wrong answer
// cannot pass, and the class instance is released by its local (a boxed
// VALUE handed to `string.Equals` is never released — a PRE-EXISTING
// ownership defect, measured on the base, reported separately and
// deliberately not pinned here).
//
// FAIL-WITHOUT / PASS-WITH. The row is RED on the #10438 tip (`5c8bbaf2e`,
// and on this branch's `6ae8b73d9`): the compiler runs the program, and the
// `ic=` and `ic_nonnull=` lines print `False` where §9.6 answers `True`. It
// is GREEN with this fix-forward. (The row is GREEN on the BASE arm too —
// the base answered the case-folded comparison correctly; the base's
// DEFECT was elsewhere, and this row does not pin it.)

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::checkedToolchainSkipped;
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

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocs
                  << " allocation(s) / " << leakedBytes
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_TRUE(sawSummary == false);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

// The program ran to completion: it compiled, the sanitizer leg really ran (a
// toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the exact expected output,
// and neither AddressSanitizer nor LeakSanitizer fired.
void expectClean(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    assertNoLeak(r);
}

}  // namespace

// ===========================================================================
// THE `ignoreCase` FLAG OVER A REFERENCE-TYPED ARGUMENT. stdlib §9.6: "All
// comparison and equality methods in this version are ordinal
// (code-point-based), including the `ignoreCase` overloads — case-insensitive
// comparison compares each code point's simple Unicode case-folded form". An
// `Object?` argument reaches the member through the slot and is compared BY
// CONTENT, so with the flag set it is the case-folded content compare that
// answers — `"abc"` equals `"ABC"`.
//
// FAILS-WITHOUT: the flag is discarded by the universal face, so `ic=`,
// `ic_nonnull=` and `ic_nc=` print "False" where §9.6 answers "True" (a
// silent wrong answer — the program compiles, runs and exits 0).
// PASSES-WITH: the nine lines below, exit 0, no leak.
// ===========================================================================
BEZEL_TEST(codegen_string_equals_ignorecase_arg_10438,
           ignorecase_flag_is_honoured_over_a_reference_argument_holding_a_string) {
    const std::string source =
        "module M;\n"
        "import System;\n"
        "public class K\n"
        "  public X: int;\n"
        "  public constructor(x: int) this.X := x; end constructor;\n"
        "end K;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var s: string := \"abc\";\n"
        "    var sn: string? := \"abc\";\n"
        "    var os: Object? := \"ABC\";\n"
        "    var on: Object := \"ABC\";\n"
        "    var ok: Object? := new K(1);\n"
        "    var ts: string? := \"ABC\";\n"
        "    Console.WriteLine(\"dot=\" + s.Equals(os).ToString());\n"
        "    Console.WriteLine(\"ic=\" + s.Equals(os, true).ToString());\n"
        "    Console.WriteLine(\"ic_cs=\" + s.Equals(os, false).ToString());\n"
        "    Console.WriteLine(\"ic_nonnull=\" + s.Equals(on, true).ToString());\n"
        "    Console.WriteLine(\"ic_class=\" + s.Equals(ok, true).ToString());\n"
        "    Console.WriteLine(\"ic_class_cs=\" + s.Equals(ok, false).ToString());\n"
        "    Console.WriteLine(\"ic_owntyped=\" + s.Equals(ts, true).ToString());\n"
        "    Console.WriteLine(\"ic_nc=\" + (sn?.Equals(os, true) ?? false).ToString());\n"
        "    Console.WriteLine(\"ic_nc_cs=\" + (sn?.Equals(os, false) ?? false).ToString());\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
    auto r = runAotChecked(source);
    expectClean(r, 0,
                "dot=False\n"
                "ic=True\n"
                "ic_cs=False\n"
                "ic_nonnull=True\n"
                "ic_class=False\n"
                "ic_class_cs=False\n"
                "ic_owntyped=True\n"
                "ic_nc=True\n"
                "ic_nc_cs=False\n");
}
