// Sema — #10520 / §22.6 stage 3, §5.1, §12.9 (v0.363).
//
// THE DEFECT. §22.6 (v0.363), *Resolution pipeline* stage 3: "Applicability
// over the (substituted) signatures: parameter types under the implicit
// conversions (§5.1) and the `ref`/`out` modifiers" — a candidate is
// applicable iff EVERY argument is implicitly convertible to its
// (substituted) parameter — and §22.6: "If no candidate is applicable at all
// — no candidate is reachable: a conversion §5.1 does not admit as implicit,
// ... — the call is a compile error with no candidates cited, because no
// overload was reachable."
//
// An overload call whose applicability grid is UNDECIDABLE (the FIRST
// argument's own type is a generic instantiation, which the grid's
// `judgeable` predicate does not admit) silently ACCEPTED an argument at a
// GENERIC-INSTANTIATION parameter — the issue's repro:
//
//     public static method F(xs: Array<string>, p: IEnumerable<int>): int
//     public static method F<T>(xs: Array<T>, p: IEnumerable<int>): int
//     ...
//     var xs: Array<Animal> := [new Animal("a")];
//     var v: string := "s";
//     Console.WriteLine(Q.F(xs, v));   // <-- a `string` at an `IEnumerable<int>`
//
// §5.1 admits NO conversion from a `string` to a sequence: `string` conforms
// to exactly `IEnumerable<char>` (spec §4.6; the `String` class's own
// declaration, stdlib §9.6) and §12.9's variance is
// for reference-typed arguments only, so `IEnumerable<char>` is not
// `IEnumerable<int>`. NO candidate applies, so §22.6 stage 3 makes the call
// an ERROR.
//
// MEASURED on the base this lane started from (`r30-c1` @ cc7c796af): the
// call COMPILED and the program printed `2` — the generic candidate, whose
// substituted signature the `string` does not reach.
//
// THE ROOT CAUSE is a DISAGREEMENT between two readers of the same §5.1
// conversion table. The ASSIGNMENT path refuses the pair —
// `var a: IEnumerable<int> := "s";` is refused with §5.1's own wording
// ("§5.1 has no implicit conversion from this source to the built-in generic
// type `IEnumerable<…>`"), MEASURED on the base — because `checkAssignable`
// carries the #6312 model (§5.1 "Reference conversions" / §12.9, v0.338).
// The OVERLOAD path could not ask that model: it lived INLINE in
// `checkAssignable` and reported a diagnostic, so the applicability ladder
// had no way to learn that the table refuses the pair. Every step of the
// ladder DECLINES it — `judgeableType(pt)` is false for a generic
// instantiation (the grid's own predicate admits a primitive, a unit and a
// resolved non-generic named type), so `classifyArg` is not asked;
// `differentInvariantInstantiations` needs both sides to be Named
// instantiations of ONE head; `genericHeadReach` needs the SOURCE to be
// Named, so a primitive source is `Unknown` — and a declining pair is never
// turned into a rejection.
//
// THE FIX extracts that model into the SHARED predicate
// `ExprTC::builtinGenericTargetUnreachable` (src/sema/ExprTypecheck.cpp) and
// asks it from the ladder (src/sema/ExprTypecheck_Calls.cpp): a pair the
// §5.1 table refuses is a candidate CERTAINLY inapplicable, and the call is
// §22.6 stage 3's error when no candidate survives. `checkAssignable` asks
// the same predicate, so the two paths cannot drift.
//
// ORACLE. `runAot`. Each row asserts that the program is REJECTED at compile
// time, with the house's own §22.6 and §5.1 diagnostics at a real source
// location — and that no sanitizer report can name the program, which never
// ran.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::checkedToolchainSkipped;
using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

namespace {

// The program is REJECTED at compile time — it never runs — with the house's
// own no-applicable-overload diagnostic (§22.6) and the per-argument §5.1
// diagnostic that names the argument the call cannot reach.
void rejectedWithNoApplicableOverload(const JitResult& r) {
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "no overload of `F` is applicable to these arguments; every "
           "candidate would require a conversion that §5.1 does not admit "
           "as implicit (§22.6)"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "the argument `p` to call to `F` has a type that is not "
           "implicitly convertible to the target type (§5.1)"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    // The program never ran, so no sanitizer report can name it.
    std::string all;
    for (const auto& d : r.diagnostics.diagnostics())
        all += d.message + "\n";
    BEZEL_EXPECT_TRUE(all.find("ERROR: AddressSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(all.find("ERROR: LeakSanitizer") == std::string::npos);
}

// The element type the argument carries. §12.9 makes `Array` invariant in
// its element, so `Array<Animal>` reaches no `Array<string>`.
const char* kClasses =
    "public class Animal "
    "  public Name: string; "
    "  public constructor(n: string) Name := n; end constructor; "
    "end Animal; ";

// The issue's repro, with the SECOND parameter's type spelled by the caller
// and the second argument's type spelled by the caller. The FIRST argument is
// the undecidable one: `Array<Animal>` is a generic instantiation, which the
// applicability grid's `judgeable` predicate does not admit, so the grid
// judges NOTHING and the ladder is what decides.
std::string programWithSecondParam(const char* paramType,
                                   const char* secondArgDecl,
                                   const char* secondArg) {
    return "module M10520; " + std::string(kClasses) +
           "public static class Q "
           "  public static method F(xs: Array<string>, p: " +
           std::string(paramType) + "): int "
           "    return 1; "
           "  end F; "
           "  public static method F<T>(xs: Array<T>, p: " +
           std::string(paramType) + "): int "
           "    return 2; "
           "  end F; "
           "end Q; "
           "public class Program "
           "  public static method Main() "
           "    var xs: Array<Animal> := [new Animal(\"a\")]; " +
           std::string(secondArgDecl) +
           "    Console.WriteLine(Q.F(xs, " + std::string(secondArg) + ")); "
           "  end Main; "
           "end Program; ";
}

}  // namespace

// §22.6 stage 3 — a `string` at an `IEnumerable<int>` parameter reaches no
// candidate's signature, so the call is an ERROR.
//
// MEASURED on the base this lane started from: the program COMPILED and
// printed `2`.
BEZEL_TEST(overload_undecidable_builtin_generic_param_10520,
           string_at_ienumerable_int_param_spec_22_6) {
    JitResult r = runAot(programWithSecondParam(
        "IEnumerable<int>", "    var v: string := \"s\"; ", "\"v\""));
    rejectedWithNoApplicableOverload(r);
}

// §22.6 stage 3 — the same shape with the parameter a built-in generic CLASS
// (`Array<string>`): §5.1 lists no conversion from a `string` to a heap
// array, so the pair is refused by the same §5.1 model.
//
// MEASURED on the base this lane started from: the program COMPILED and
// printed `2`.
BEZEL_TEST(overload_undecidable_builtin_generic_param_10520,
           string_at_array_string_param_spec_22_6) {
    JitResult r = runAot(programWithSecondParam(
        "Array<string>", "    var v: string := \"s\"; ", "\"v\""));
    rejectedWithNoApplicableOverload(r);
}

// §22.6 stage 3 — the same shape with a NON-STRING primitive: `int` conforms
// to no built-in collection or iterable interface (§5.1's reference
// conversions reach a primitive's own compiler-provided interfaces only,
// §11.8), so `int` at an `IEnumerable<int>` parameter reaches no candidate's
// signature either.
//
// MEASURED on the base this lane started from: the program COMPILED and
// printed `2`.
BEZEL_TEST(overload_undecidable_builtin_generic_param_10520,
           int_at_ienumerable_int_param_spec_22_6) {
    JitResult r = runAot(programWithSecondParam(
        "IEnumerable<int>", "    var v: int := 3; ", "v"));
    rejectedWithNoApplicableOverload(r);
}
