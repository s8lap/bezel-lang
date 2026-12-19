// Sema — #10799 / §5.1 "Reference conversions", §22.6, §14.2 (v0.363).
//
// THE DEFECT. §22.6 (v0.363), *Resolution pipeline* stage 3: "Applicability
// over the (substituted) signatures: parameter types under the implicit
// conversions (§5.1)" — a candidate is applicable iff EVERY argument is
// implicitly convertible to its (substituted) parameter — and §22.6: "If no
// candidate is applicable at all — no candidate is reachable: a conversion
// §5.1 does not admit as implicit, … — the call is a compile error with no
// candidates cited".
//
// stdlib §9.6 declares the `string` keyword's class as
//
//     public class String: IEnumerable<char>, IComparable<string>,
//     IEquatable<string>
//
// so §5.1's *Reference conversions* row — "a type to an interface it
// implements or conforms to" — admits a `string` at an `IEnumerable<char>`
// parameter, and §12.9's variance is for reference-typed arguments only, so
// `IEnumerable<char>` is not `IEnumerable<int>`.
//
// The APPLICABILITY GRID decided the pair by its DECLARATIONS alone, so a
// DECIDABLE grid (every argument's own type one the grid's `judgeable`
// predicate admits) REFUSED the conversion the single-candidate path and the
// undecidable-grid path both admit. The issue's repro:
//
//     public static method F(xs: Animal, p: IEnumerable<char>): int   // 1
//     public static method F<T>(xs: T, p: IEnumerable<char>): int       // 2
//     ...
//     var xs: Animal := new Animal("a");     // a RESOLVED non-generic
//     var v: string := "s";                  // named type ⇒ the grid is
//     Console.WriteLine(Q.F(xs, v));         // DECIDABLE, and it refused
//
// MEASURED on the base (the branch's base, r30-c1 @ f3f7e1802, with this
// fix reverted): the call was REFUSED with
//
//     no overload of `F` is applicable to these arguments; every candidate
//     would require a conversion that §5.1 does not admit as implicit (§22.6)
//
// while the SINGLE-CANDIDATE path (`G(p: IEnumerable<char>)` — one candidate)
// and the UNDECIDABLE-GRID path (the same `F` pair with an `Array<Animal>`
// first argument, which the grid's `judgeable` predicate does not admit)
// admitted and RAN the very same conversion.
//
// THE ROOT CAUSE is a DISAGREEMENT between two readers of the same §5.1
// conversion table. The ASSIGNMENT path — and with it the single-candidate
// argument check — asks `ExprTC::builtinGenericTargetUnreachable`
// (src/sema/ExprTypecheck.cpp), the §5.1 CONVERSION TABLE's own model of a
// built-in generic target, whose `string` branch reads: "`string` →
// `IEnumerable<char>` is its declared conformance; any other head, or an
// element type that is concretely not `char`, is not." The OVERLOAD path
// could not ask that model — it asks `ExprTC::implicitlyConvertible`, which
// decided a Named pair by its DECLARATION alone and modelled neither
// `IEnumerable<char>` nor `string`'s conformance to it.
//
// THE FIX. `ExprTC::builtinSourceConformsToGenericTarget` — the POSITIVE
// form of that same model — is asked from `implicitlyConvertible`, so the
// assignment path and the overload grid read ONE model and cannot drift.
// The model's own refusal verdict is unchanged.
//
// THE ANSWER IS `1`. §22.6's last tie-break: "When a non-generic candidate
// and a generic candidate are both applicable, and neither the ranking … nor
// the defaulted-arity tie-break separates them, the non-generic candidate is
// selected" — both candidates' grids are `[Exact, Convert]`, so the
// non-generic `F(xs: Animal, p: IEnumerable<char>)` wins.
//
// ORACLE. `runAot` / `runAotChecked`. Each row asserts that the program
// COMPILES, RUNS, prints the right overload's answer and exits 0; the second
// row loops 200 times inside the program under the sanitizer, so a leak
// cannot hide under the noise.
//
// The base-green MUST-STILL-REFUSE twin (`string` at an `IEnumerable<int>`
// parameter in the same decidable grid) is in the lane's
// `corpus-candidates/` directory, because a program that is green on both
// arms is not a gtest row (lane contract §7).

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::checkedToolchainSkipped;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// The issue's repro, with the SECOND parameter's type and the second
// argument's type spelled by the caller.
//
// The FIRST argument is `Animal` — a RESOLVED non-generic named type, which
// the applicability grid's `judgeable` predicate ADMITS — so the grid judges
// every cell and the call is DECIDABLE (the issue's distinguishing feature;
// the undecidable-grid twin has an `Array<Animal>` first argument).
std::string decidableGridProgram(const char* paramType,
                                 const char* secondArgDecl,
                                 const char* secondArg) {
    return "module M10799; "
           "public class Animal "
           "  public Name: string; "
           "  public constructor(n: string) Name := n; end constructor; "
           "end Animal; "
           "public static class Q "
           "  public static method F(xs: Animal, p: " +
           std::string(paramType) + "): int "
           "    return 1; "
           "  end F; "
           "  public static method F<T>(xs: T, p: " +
           std::string(paramType) + "): int "
           "    return 2; "
           "  end F; "
           "end Q; "
           "public class Program "
           "  public static method Main() "
           "    var xs: Animal := new Animal(\"a\"); " +
           std::string(secondArgDecl) +
           "    Console.WriteLine(Q.F(xs, " + std::string(secondArg) + ")); "
           "  end Main; "
           "end Program; ";
}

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

// The program compiled, the sanitizer leg really ran (a toolchain SKIP fails
// the row instead of passing it silently), it exited normally with the
// program's own exit code and the exact expected output, and neither
// AddressSanitizer nor the runtime's §28.9 over-release check fired.
void ranWithAnswer(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    const unsigned long long leakedAllocations = sawSummary ? leakedAllocs : 0ull;
    const unsigned long long leakedByteCount = sawSummary ? leakedBytes : 0ull;
    BEZEL_EXPECT_EQ(leakedAllocations, 0ull);
    BEZEL_EXPECT_EQ(leakedByteCount, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

}  // namespace

// ===========================================================================
// THE REGRESSION ROW — the issue's own repro.
// ===========================================================================

// §5.1 "Reference conversions" (v0.363) — "a type to an interface it
// implements or conforms to" — with stdlib §9.6's own declaration
// (`public class String: IEnumerable<char>, …`): a `string` at an
// `IEnumerable<char>` parameter is a §5.1 conversion, so the DECIDABLE
// applicability grid admits the candidate and the call resolves.
//
// The answer is `1`: §22.6's non-generic tie-break selects
// `F(xs: Animal, p: IEnumerable<char>)` over `F<T>(xs: T, p: IEnumerable<char>)`
// (both grids are `[Exact, Convert]`).
//
// RED on the base (the branch's base, r30-c1 @ f3f7e1802, with this fix
// reverted): the call was REFUSED with §22.6's "no overload of `F` is
// applicable to these arguments; every candidate would require a conversion
// that §5.1 does not admit as implicit (§22.6)" and the program never ran.
BEZEL_TEST(overload_decidable_builtin_iface_conformance_10799,
           string_at_ienumerable_char_param_runs_spec_5_1) {
    JitResult r = runAot(decidableGridProgram(
        "IEnumerable<char>", "    var v: string := \"s\"; ", "v"));
    ranWithAnswer(r, "1\n");
}

// ===========================================================================
// THE ASAN / LEAK BOUNDARY CONTROL — the same shape, 200 times.
// ===========================================================================

// The newly ADMITTED call, run 200 times inside the program under
// `runAotChecked` (AddressSanitizer over the GENERATED module, LeakSanitizer
// at exit), so a per-call leak cannot hide under the sanitizer's noise.
//
// A gtest boundary control: a corpus case cannot express `assertNoLeak` over
// 200 iterations. It is RED under a plausible WRONG fix — one that
// materializes the `IEnumerable<char>` view at the call site without
// discharging it (§28.9: a runtime-managed value is released exactly once) —
// and it is RED on the base for the same reason the row above is: the call
// was refused and the program never ran.
BEZEL_TEST(overload_decidable_builtin_iface_conformance_10799,
           string_at_ienumerable_char_param_no_leak_spec_28_9) {
    const std::string source =
        "module M10799; "
        "public class Animal "
        "  public Name: string; "
        "  public constructor(n: string) Name := n; end constructor; "
        "end Animal; "
        "public static class Q "
        "  public static method F(xs: Animal, p: IEnumerable<char>): int "
        "    return 1; "
        "  end F; "
        "  public static method F<T>(xs: T, p: IEnumerable<char>): int "
        "    return 2; "
        "  end F; "
        "end Q; "
        "public class Program "
        "  public static method Main() "
        "    var xs: Animal := new Animal(\"a\"); "
        "    var total: int := 0; "
        "    for var i in 0..<200 do "
        "      var v: string := \"s\"; "
        "      total := total + Q.F(xs, v); "
        "    end for; "
        "    Console.WriteLine(total); "
        "  end Main; "
        "end Program; ";
    JitResult r = runAotChecked(source);
    ranWithAnswer(r, "200\n");
    assertNoLeak(r);
}
