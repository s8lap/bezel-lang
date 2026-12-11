// Sema — #10511 / §22.6 stage 3, §5.1 (v0.361).
//
// THE DEFECT. §22.6 (v0.361), *Implicit conversions and tie-breaking*,
// stage 3: "Applicability over the (substituted) signatures" — a candidate
// is applicable iff EVERY argument is implicitly convertible to its
// (substituted) parameter — and stage 3: "when none of the candidates
// applies, the call is an error".
//
// An overload call whose FIRST argument makes the applicability grid
// UNDECIDABLE (the argument's own type is a generic instantiation, which the
// grid's `judgeable` predicate does not admit) silently ACCEPTED a later
// argument that no candidate's signature can reach:
//
//     public static method F(xs: Array<string>, p: int): int
//     public static method F<T>(xs: Array<T>, p: int): int
//     ...
//     var xs: Array<Animal> := [new Animal("a")];
//     var v: string := "s";
//     Console.WriteLine(Q.F(xs, v));      // <-- a `string` at an `int` parameter
//
// The generic candidate's substituted signature is `(Array<Animal>, int)`, and
// §5.1 admits no conversion from a `string` to an `int`, so that candidate
// does not apply either; the non-generic one is inapplicable too (§12.9
// makes `Array` invariant in its element, so `Array<Animal>` does not convert
// to `Array<string>`). NO candidate applies, so §22.6 stage 3 makes the call
// an ERROR.
//
// MEASURED on the base this lane started from (`r30-c1`): the call COMPILED
// and the program printed `2` — the generic candidate, whose substituted
// signature the `string` does not reach. The applicability grid judged
// NOTHING (the `Array<Animal>` argument made it undecidable), so no
// candidate was checked against the `string`, and the §5.1 argument check
// never ran for the candidate the resolver picked.
//
// THE FIX is in `resolveMethodOverload` (src/sema/ExprTypecheck_Calls.cpp):
// on the UNDECIDABLE path every argument is checked against the candidate's
// SUBSTITUTED parameter type, and a candidate one of them CERTAINLY does not
// reach is INAPPLICABLE and drops out. When no candidate survives, the call
// is the §22.6 stage-3 error.
//
// ORACLE. `runAot`. Each row asserts that the program is REJECTED at compile
// time, with the §5.1 diagnostic on the argument the call cannot reach, at a
// real source location — and that no sanitizer report can name the program,
// which never ran.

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

// The program is REJECTED at compile time — it never runs — with the §5.1
// diagnostic on the argument that reaches no candidate's parameter, at a real
// location.
void rejectedWithConvertibilityError(const JitResult& r) {
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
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

// The program COMPILED, RAN and printed `2` — the generic candidate.
void ranWith(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    // The sanitizer leg's own verdict: the AOT harness embeds an ASan / LSan
    // report in the diagnostic text when one fires, so a program that ran
    // clean has neither.
    std::string all;
    for (const auto& d : r.diagnostics.diagnostics())
        all += d.message + "\n";
    BEZEL_EXPECT_TRUE(all.find("ERROR: AddressSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(all.find("ERROR: LeakSanitizer") == std::string::npos);
}

// The two candidates, in the order the issue declares them: the non-generic
// one first, the generic one second.
std::string programWithGenericDeclaredSecond() {
    return "module M10511; " + std::string(kClasses) +
           "public static class Q "
           "  public static method F(xs: Array<string>, p: int): int "
           "    return 1; "
           "  end F; "
           "  public static method F<T>(xs: Array<T>, p: int): int "
           "    return 2; "
           "  end F; "
           "end Q; "
           "public class Program "
           "  public static method Main() "
           "    var xs: Array<Animal> := [new Animal(\"a\")]; "
           "    var v: string := \"s\"; "
           "    Console.WriteLine(Q.F(xs, v)); "
           "  end Main; "
           "end Program; ";
}

// The same two candidates with the DECLARATION ORDER REVERSED: the issue
// reports that both orders reproduce the defect.
std::string programWithGenericDeclaredFirst() {
    return "module M10511; " + std::string(kClasses) +
           "public static class Q "
           "  public static method F<T>(xs: Array<T>, p: int): int "
           "    return 2; "
           "  end F; "
           "  public static method F(xs: Array<string>, p: int): int "
           "    return 1; "
           "  end F; "
           "end Q; "
           "public class Program "
           "  public static method Main() "
           "    var xs: Array<Animal> := [new Animal(\"a\")]; "
           "    var v: string := \"s\"; "
           "    Console.WriteLine(Q.F(xs, v)); "
           "  end Main; "
           "end Program; ";
}

}  // namespace

// §22.6 stage 3 — a judgeable later argument that reaches NO candidate's
// signature is an error, not a silent pick of the generic candidate.
//
// MEASURED on the base this lane started from: the program COMPILED and
// printed `2`.
BEZEL_TEST(overload_undecidable_later_argument_10511,
           later_argument_reaches_no_candidate_spec_22_6) {
    JitResult r = runAot(programWithGenericDeclaredSecond());
    rejectedWithConvertibilityError(r);
}

// The same call with the two declarations in the other order: the verdict
// must not depend on the declaration order.
//
// MEASURED on the base this lane started from: the program COMPILED and
// printed `2`.
BEZEL_TEST(overload_undecidable_later_argument_10511,
           later_argument_reaches_no_candidate_generic_declared_first_spec_22_6) {
    JitResult r = runAot(programWithGenericDeclaredFirst());
    rejectedWithConvertibilityError(r);
}

// ── §5.1 "Reference conversions" — "any type to `Object`" ────────────────────
//
// The counter-shape the fix-forward #10511 repairs. The two rows below are
// LEGAL programs the review rev-m55 named: the same two candidates, the
// same `Array<Animal>` argument (which leaves the applicability grid
// UNDECIDABLE), and a LATER argument that §5.1's reference conversions
// admit at the second parameter:
//
//   "any type to `Object`: reference types (classes including the heap
//    arrays, interfaces, `string`, function types) directly; value types
//    (primitives, records, enums, choices, non-owning inline arrays, the
//    unit type) by boxing" — and "A nullable `T?` is none of these kinds:
//    by the lifting rule above it converts at most to `Object?`, never to
//    `Object`" (§5.1, v0.361).
//
// `Object` is a `Primitive` TypeRef, so every one of these pairs reaches the
// Primitive x Primitive arm of the applicability ladder — an arm that
// answers from §5.1's NUMERIC widening table alone, and therefore REJECTED
// them. They are RED on the rejected commit 54809803d ("no overload of
// `F` is applicable to these arguments") and GREEN here.
//
// BOUNDARY CONTROLS (lane contract §7). These rows are GREEN on the base
// `r30-c1`, which never judged the later argument at all. They are kept as
// the suite's two controls because each is RED under the plausible wrong fix
// 54809803d — the ladder's Primitive x Primitive arm answering from §5.1's
// numeric widening table alone, which rejects a reference conversion to
// `Object` (row 3) and a boxing conversion (row 4) — and that is the arm the
// §5.1-reach judgement of this fix lives in. The third such program, a
// `string?` local at an `Object?` parameter (§5.1 nullable lifting), travels
// as the corpus candidate
// `s22_6_10511_nullable_string_local_at_nullable_object_param_ADMIT.bzl`.
//
// The 200x loop exercises the argument conversion (the boxing of the `int`,
// the reference conversion of the `string`) hundreds of times, so a leak of
// the converted value shows under the sanitizer leg.
namespace {

// The two candidates with the second parameter typed `paramType`, the
// argument read from `argLine`, and `locals` declared before the loop.
std::string objectParamProgram(const char* paramType, const char* locals,
                                const char* argLine) {
    return "module M10511; " + std::string(kClasses) +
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
           "  public static method Main(): int "
           "    var xs: Array<Animal> := [new Animal(\"a\")]; " +
           std::string(locals) +
           "    var last: int := 0; "
           "    for var i in 0..<200 do "
           "      last := Q.F(xs, " + std::string(argLine) + "); "
           "    end for; "
           "    Console.WriteLine(last); "
           "    return 0; "
           "  end Main; "
           "end Program; ";
}

}  // namespace

// A `string` at an `Object` parameter: §5.1's reference conversion admits a
// reference type at `Object` DIRECTLY.
//
// MEASURED on the rejected commit 54809803d: REJECTED ("no overload of `F`
// is applicable to these arguments").
BEZEL_TEST(overload_undecidable_later_argument_10511,
           string_reaches_object_param_spec_5_1) {
    JitResult r = runAot(objectParamProgram("Object", "", "\"s\""));
    ranWith(r, 0, std::string("2\n"));
}

// An `int` at an `Object?` parameter: §5.1's reference conversion admits a
// VALUE type at `Object` by BOXING, and the nullable view (`T` -> `T?`)
// carries it to `Object?`.
//
// MEASURED on the rejected commit 54809803d: REJECTED ("no overload of `F`
// is applicable to these arguments").
BEZEL_TEST(overload_undecidable_later_argument_10511,
           int_boxes_into_object_param_spec_5_1) {
    JitResult r = runAot(objectParamProgram("Object?", "", "3"));
    ranWith(r, 0, std::string("2\n"));
}
