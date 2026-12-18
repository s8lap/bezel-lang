// Module — #10520 / §22.6 stage 3, §5.1, §12.9 (v0.363): an IMPORTED
// overload set whose applicability grid is UNDECIDABLE accepts an argument
// that reaches NO candidate's signature, across a module boundary exactly as
// in one module.
//
// THE RULE. §22.6 (v0.363), *Resolution pipeline* stage 3: "Applicability over
// the (substituted) signatures: parameter types under the implicit
// conversions (§5.1) and the `ref`/`out` modifiers". §22.6: "If no candidate
// is applicable at all — no candidate is reachable: a conversion §5.1 does
// not admit as implicit, ... — the call is a compile error with no candidates
// cited, because no overload was reachable." §5.1 (v0.363), *Reference
// conversions*: a `string` conforms to exactly `IEnumerable<char>` (spec
// §4.6; the `String` class's own declaration, stdlib §9.6),
// and §12.9's variance is for reference-typed arguments only —
// so §5.1 admits no conversion from a `string` to an `IEnumerable<int>`.
//
// THE SHAPE. The library declares two candidates
//
//     public static method F(xs: Array<string>, p: IEnumerable<int>): int
//     public static method F<T>(xs: Array<T>, p: IEnumerable<int>): int
//
// and the importer calls `Q.F(xs, v)` with `xs: Array<Animal>` (a generic
// instantiation, which the applicability grid's `judgeable` predicate does
// not admit, so the grid judges NOTHING) and `v: string`. Neither candidate
// applies — §12.9 makes `Array` invariant in its element, so the non-generic
// one does not apply either, and the `string` reaches no `IEnumerable<int>` —
// so the call is an ERROR.
//
// THE DEFECT (MEASURED on the base `r30-c1` @ cc7c796af): the call COMPILED
// and the program printed `2`. The ladder's steps all DECLINE the pair — the
// grid's own `judgeable` predicate admits no generic instantiation as a
// parameter type, and the variance walk needs a Named source — and a
// declining pair is never turned into a rejection.
//
// THE FIX. The §5.1 conversion table's own model of a built-in generic
// target (the #6312 block, `§5.1 "Reference conversions"` / `§12.9`,
// v0.338) is now the SHARED predicate
// `ExprTC::builtinGenericTargetUnreachable`, and the applicability ladder
// asks it (src/sema/ExprTypecheck_Calls.cpp). The ASSIGNMENT path asks the
// same predicate (src/sema/ExprTypecheck.cpp), so the two cannot drift.
//
// ORACLE. `runAotModules` — the multi-module AOT oracle. The row asserts
// that the program is REJECTED at compile time with the house's own §22.6
// and §5.1 diagnostics, at a real source location, and that no sanitizer
// report can name the program (which never ran).

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::checkedToolchainSkipped;
using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAotModules;

namespace {

// The library: the two candidates, the generic one declared SECOND (the
// issue's declaration order).
std::string libSource() {
    return "module L10520; "
           "public static class Q "
           "  public static method F(xs: Array<string>, p: IEnumerable<int>): int "
           "    return 1; "
           "  end F; "
           "  public static method F<T>(xs: Array<T>, p: IEnumerable<int>): int "
           "    return 2; "
           "  end F; "
           "end Q; ";
}

JitResult runMain(const std::string& mainBody) {
    const std::string mainSrc =
        "module M10520; "
        "import System; "
        "import L10520; "
        "public class Animal "
        "  public Name: string; "
        "  public constructor(n: string) Name := n; end constructor; "
        "end Animal; "
        "public class Program "
        "  public static method Main(): int "
        "    var xs: Array<Animal> := [new Animal(\"a\")]; " + mainBody +
        "    return 0; "
        "  end Main; "
        "end Program; ";
    return runAotModules({ModuleSource{"L10520", libSource()},
                          ModuleSource{"M10520", mainSrc}},
                         "M10520");
}

}  // namespace

// §22.6 stage 3 — across a module boundary, a `string` at an
// `IEnumerable<int>` parameter reaches no candidate's signature.
//
// MEASURED on the base this lane started from: the program COMPILED and
// printed `2`.
BEZEL_TEST(module_overload_undecidable_builtin_generic_param_10520,
           string_at_ienumerable_int_param_spec_22_6) {
    JitResult r = runMain(
        "    var v: string := \"s\"; "
        "    Console.WriteLine(Q.F(xs, v)); ");
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "no overload of `F` is applicable to these arguments; every "
           "candidate would require a conversion that §5.1 does not admit "
           "as implicit (§22.6)"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    // The program never ran, so no sanitizer report can name it.
    std::string all;
    for (const auto& d : r.diagnostics.diagnostics())
        all += d.message + "\n";
    BEZEL_EXPECT_TRUE(all.find("ERROR: AddressSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(all.find("ERROR: LeakSanitizer") == std::string::npos);
}
