// fix #10549 (spec §14.2, stdlib §2.8 / §2.9, v0.361): a type-parameter bound
// whose SUBSTITUTION is a comparison interface at a NAMED argument
// (`where T: U`, `U := IComparable<TimeSpan>`) ADMITTED a primitive that does
// not conform to it.
//
// The rule is §14.2's *Type-parameter bounds* paragraph: "A substitution S ...
// satisfies `where T: U` exactly when S is non-nullable and is a subtype of
// the substitution for U, or ... a type conforming to an interface
// substitution".
//
// WHAT THE DOCUMENTS REQUIRE.
//
//   * stdlib §2.8 (v0.361, line 556): "The stdlib's primitives and `string`
//     conform to `IComparable<T>`/`IEquatable<T>` at their own type only
//     (`Int32: IComparable<int>`, ...); both interfaces are invariant".
//     §2.9 (line 567) says the same of the equality pair. So `int` does NOT
//     satisfy `IComparable<TimeSpan>` — the interfaces are invariant, and no
//     primitive's stdlib declaration (§9) lists another type's instantiation.
//   * spec §14.2 (v0.361) *Type-parameter bounds*: "A substitution S ...
//     satisfies `where T: U` exactly when S is non-nullable and is a subtype
//     of the substitution for U, or ... a type conforming to an interface
//     substitution". So the question is CONFORMANCE, and `int` has none at
//     `IComparable<TimeSpan>`.
//
// THE DEFECT (issue #10549, MEASURED on r30-c1 = b6b8bb5fb).
//
// `primitiveRejectedByBuiltinInterfaceSubstitution`
// (src/sema/ExprTypecheck_Calls.cpp) — the §14.2 `where T: U` reader's
// primitive arm — read #1867's historical table
// (`TypeRef::primitiveConformsToBuiltinInstanceIface`), which answers the
// PRIMITIVE-argument case outright and DEFERS whenever the bound's generic
// argument is not ITSELF a primitive. A NAMED argument
// (`IComparable<TimeSpan>`) therefore left the question undecided, the
// primitive was ADMITTED, and the program COMPILED — printing "1" and
// exiting 0.
//
// The CONTROL in the issue's own text is the SAME program with
// `U := IComparable<long>`: there the compiler DOES refuse it ("type argument
// `int` does not satisfy the constraint `where T: IComparable` (§14.2)"),
// because `int` does not conform to `IComparable<long>` either. So the pair
// (control rejected, sibling admitted) was the defect.
//
// THE FIX. #10486 (already on the base) introduced the SHARED three-valued
// predicate `primitiveConformsToComparisonIface`
// (src/sema/TypeBoundConformance.hpp, defined in
// src/sema/TypeResolution_Checks.cpp) and pointed the §14.2 type-NAMING site
// and the §14.2 type-argument CALL site at it; the §26.5.1 extension
// applicability filter was fixed to read the same predicate by the sibling
// fix #10502. This fix points the §14.2 `where T: U` reader at it too, so
// the four sites cannot drift apart: a Named spelling of a PRIMITIVE (§3.4's
// PascalCase alias — `Int32` for `int`) is decided as that primitive, an OPEN
// type-parameter marker DEFERS (the stdlib §2.8 own-type rule read at the
// SUBSTITUTION, not at the argument: the standard library's own §5.1 LINQ
// operator spells its bound `where T: IComparable<T>`), and any other
// CONCRETE named type REJECTS.
//
// ORACLE NOTE. Rows 1-3 are REJECTION-only: the program is refused at
// compile time, so it never runs — there is no stdout, no exit code and no
// allocation to leak (the neighbouring §14.2 rejection rows, #10486's and
// #8755's, assert the same way). What each row pins is the ONE diagnostic,
// its line:column and its text, and that the program did NOT run: a green row
// here is a row whose program was REJECTED.
//
// Rows 4 and 5 are the named BOUNDARY CONTROL — the admitting twin of row 1
// (the bound at the instantiation the primitive DOES satisfy,
// `IComparable<int>`), over 200 iterations, so a per-call leak cannot hide
// under the sanitizer's noise. They are green on the BASE and on this tip: a
// spec sentence decides their verdict (stdlib §2.8's own-type rule), and the
// check they express — `assertNoLeak` over a loop and the ASan leg — is one a
// corpus case cannot. They are red under the plausible wrong fix this commit
// body names: a reader that refused EVERY builtin-interface substitution
// against a primitive argument, without asking which instantiation the bound
// names.
//
// Spec revision v0.361.

#include <initializer_list>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// The issue's repro, VERBATIM: a `where T: U` bound whose `U` is substituted
// by a comparison interface at a NAMED argument. `int` conforms to
// `IComparable<int>` only (stdlib §2.8: the primitives conform at their own
// type only), so it does NOT satisfy `IComparable<TimeSpan>` and the call
// must be refused.
//
// The diagnostic lands at the call (line 9, column 23).
constexpr const char* kIssueRepro = R"(module M;
public static class H
  public static method F<T, U>(a: T): int where T: U
    return 1;
  end F;
end H;
public class Program
  public static method Main()
    Console.WriteLine(H.F<int, IComparable<TimeSpan>>(default(int)));
  end Main;
end Program;
)";

// The equality pair (stdlib §2.9, line 567): the primitives and `string`
// conform to `IEquatable<T>` at their OWN type only, and the interface is
// invariant — so `int` does not satisfy `IEquatable<DateTime>` either. The
// SAME question the other interface asks, and the SAME reader answers it.
//
// The diagnostic lands at the call (line 9, column 23).
constexpr const char* kEquatableRepro = R"(module M;
public static class H
  public static method F<T, U>(a: T): int where T: U
    return 1;
  end F;
end H;
public class Program
  public static method Main()
    Console.WriteLine(H.F<int, IEquatable<DateTime>>(default(int)));
  end Main;
end Program;
)";

// `string` is a PRIMITIVE too (stdlib §9.6 declares it in record syntax:
// `String: IComparable<string>, IEquatable<string>`), so stdlib §2.8's
// own-type rule binds it exactly as it binds the numeric tower: `string`
// conforms at `IComparable<string>` alone.
//
// The diagnostic lands at the call (line 9, column 23).
constexpr const char* kStringRepro = R"(module M;
public static class H
  public static method F<T, U>(a: T): int where T: U
    return 1;
  end F;
end H;
public class Program
  public static method Main()
    Console.WriteLine(H.F<string, IComparable<TimeSpan>>("abc"));
  end Main;
end Program;
)";

// The ADMITTING TWIN of row 1: the same bound, the same call — `U`
// substituted by the instantiation the primitive DOES satisfy.
// stdlib §2.8 / §9: `Int32: IComparable<int>`, so `int` satisfies
// `IComparable<int>` and the call is admitted.
//
// 200 iterations, so a per-call leak cannot hide under the sanitizer's noise;
// the stdout and the exit code are asserted (the control's whole point: the
// fix narrows the §14.2 reader, it does not stop a satisfied bound from
// admitting its argument).
constexpr const char* kAdmittingTwin = R"(module M;
public static class H
  public static method F<T, U>(a: T): int where T: U
    return 1;
  end F;
end H;
public class Program
  public static method Main(): int
    var total := 0;
    var i := 0;
    while i < 200 do
      total := total + H.F<int, IComparable<int>>(default(int));
      i := i + 1;
    end;
    Console.WriteLine(total);
    return 0;
  end Main;
end Program;
)";

// The §14.2 *Type-parameter bounds* diagnostic — the type argument does not
// satisfy the constraint the bound's substitution names.
constexpr const char* kConstraint = "does not satisfy the constraint";

constexpr const char* kComparableViolation =
    "type argument `int` does not satisfy the constraint `where T: "
    "IComparable<TimeSpan>` (§14.2)";

constexpr const char* kEquatableViolation =
    "type argument `int` does not satisfy the constraint `where T: "
    "IEquatable<DateTime>` (§14.2)";

constexpr const char* kStringViolation =
    "type argument `string` does not satisfy the constraint "
    "`where T: IComparable<TimeSpan>` (§14.2)";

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

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes.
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
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

}  // namespace

// ---------------------------------------------------------------------------
// Row 1 — the issue's repro: a primitive against a comparison interface at a
// NAMED argument does not satisfy the bound.
//
// Before the fix: the program COMPILED (the §14.2 reader deferred the named
// argument), printed "1" and exited 0.
//
// The diagnostic lands at the call (line 9, column 23).
// ---------------------------------------------------------------------------
BEZEL_TEST(type_param_bound_named_comparison_10549,
           issue_repro_refuses_a_primitive_at_a_named_comparison_argument) {
    const JitResult r = runAot(kIssueRepro);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, kConstraint));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, kComparableViolation));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":9:23: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(r, kConstraint), 1);
}

// ---------------------------------------------------------------------------
// Row 2 — the equality pair (stdlib §2.9): the SAME question the other
// comparison interface asks, and the SAME reader answers it.
//
// Before the fix: the program COMPILED.
//
// The diagnostic lands at the call (line 9, column 23).
// ---------------------------------------------------------------------------
BEZEL_TEST(type_param_bound_named_comparison_10549,
           the_equality_pair_is_refused_the_same_way) {
    const JitResult r = runAot(kEquatableRepro);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, kConstraint));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, kEquatableViolation));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":9:23: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(r, kConstraint), 1);
}

// ---------------------------------------------------------------------------
// Row 3 — `string` is a primitive too (stdlib §9.6 declares it in record
// syntax), so stdlib §2.8's own-type rule binds it exactly as it binds the
// numeric tower.
//
// Before the fix: the program COMPILED.
//
// The diagnostic lands at the call (line 9, column 23).
// ---------------------------------------------------------------------------
BEZEL_TEST(type_param_bound_named_comparison_10549,
           a_string_is_refused_at_a_named_comparison_argument_too) {
    const JitResult r = runAot(kStringRepro);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, kConstraint));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, kStringViolation));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":9:23: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(r, kConstraint), 1);
}

// ---------------------------------------------------------------------------
// Row 4 — the named BOUNDARY CONTROL (the admitting twin of row 1): a
// primitive against the comparison instantiation it DOES satisfy is still
// admitted, over 200 iterations.
//
// Green on the BASE and on this tip: stdlib §2.8 / §9 decide its verdict
// ("`Int32: IComparable<int>`"), and the leak check it expresses is one a
// corpus case cannot.
// ---------------------------------------------------------------------------
BEZEL_TEST(type_param_bound_named_comparison_10549,
           a_primitive_at_its_own_comparison_instantiation_is_admitted) {
    const JitResult r = runAot(kAdmittingTwin);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "200\n");
}

// ---------------------------------------------------------------------------
// Row 5 — the same control under the ASan leg: the generated code is
// instrumented and run under AddressSanitizer / LeakSanitizer.
// ---------------------------------------------------------------------------
BEZEL_TEST(type_param_bound_named_comparison_10549,
           the_admitting_twin_leaks_nothing_under_asan) {
    const JitResult r = runAotChecked(kAdmittingTwin);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "200\n");
    assertNoLeak(r);
}
