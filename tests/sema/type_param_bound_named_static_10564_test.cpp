// fix #10564 (spec §14.2 *Type-parameter bounds* / *Interface conformance* rule 5,
// stdlib §2.19, v0.361): a type-parameter bound whose SUBSTITUTION is a STATIC
// ABSTRACTION at a NAMED argument (`where T: U`, `U := INumber<TimeSpan>`)
// ADMITTED a primitive that does not conform to it.
//
// The rule is §14.2's *Type-parameter bounds* paragraph: "A substitution S ...
// satisfies `where T: U` exactly when S is non-nullable and is a subtype of
// the substitution for U, or ... a type conforming to an interface
// substitution".
//
// WHAT THE DOCUMENTS REQUIRE.
//
//   * stdlib §2.19 (v0.361, line 1227) declares the three static abstractions
//     — `INumber<T>`, `ISteppable<T>`, `IParsable<T>` — and each of their own
//     declarations is SELF-REFERENTIAL:
//         public interface INumber<T> where T: INumber<T>
//         public interface ISteppable<T> where T: ISteppable<T>
//         public interface IParsable<T> where T: IParsable<T>
//     so a CONFORMER IS THE TYPE ARGUMENT ITSELF: `int` conforms to
//     `INumber<int>` and to no other instantiation.
//   * stdlib §2.19's conformance list (line 1254): "`byte`, `sbyte`, `short`,
//     `ushort`, `int`, `uint`, `long`, `ulong`, `float`, `double`, `decimal`
//     conform to all three; `char` to `ISteppable<char>` and `IParsable<char>`"
//     — and `string` and `bool` conform to none.
//   * spec §14.2 (v0.361) *Type-parameter bounds*: the question is
//     CONFORMANCE, and `int` has none at `INumber<TimeSpan>`.
//
// THE DEFECT (issue #10564, MEASURED on r30-c1 = 05f5c3dc8).
//
// `primitiveRejectedByBuiltinInterfaceSubstitution`
// (src/sema/ExprTypecheck_Calls.cpp) — the §14.2 `where T: U` reader's
// primitive arm — read the STATIC-ABSTRACTION arm's own two-valued table
// (`TypeRef::primitiveConformsToStaticIface`), which answers only "does this
// primitive conform to this static abstraction AT ALL", and compared the
// bound's generic argument with the primitive ONLY when that argument was
// ITSELF a primitive. A NAMED argument (`TimeSpan`) therefore left the
// question undecided, the primitive was ADMITTED, and the program COMPILED —
// printing "1" and exiting 0.
//
// The CONTROL in the issue's own text is the SAME program with
// `U := INumber<long>`: there the compiler DOES refuse it ("type argument
// `int` does not satisfy the constraint `where T: INumber` (§14.2)"), because
// `int` does not conform to `INumber<long>` either. So the pair (control
// rejected, sibling admitted) was the defect.
//
// THE FIX. #10486 (already on the base) introduced the SHARED three-valued
// predicate for the COMPARISON family (`primitiveConformsToComparisonIface`,
// src/sema/TypeBoundConformance.hpp), and #10549 pointed the §14.2
// `where T: U` reader at it. This fix widens that ONE predicate to the
// STATIC ABSTRACTIONS (it is now `primitiveConformsToStdlibIface`, since it
// answers for the stdlib's whole set of compiler-provided primitive
// conformances — §2.8 / §2.9 and §2.19), so the four §14.2 / §26.5.1 sites
// read ONE answer for BOTH families: a Named spelling of a PRIMITIVE (§3.4's
// PascalCase alias — `Int32` for `int`) is decided as that primitive, an OPEN
// type-parameter marker DEFERS (the LINQ shape, stdlib §5.1), and any other
// CONCRETE named type REJECTS.
//
// ORACLE NOTE. Rows 1-3 are REJECTION-only: the program is refused at compile
// time, so it never runs — there is no stdout, no exit code and no allocation
// to leak (the neighbouring §14.2 rejection rows, #10486's and #8755's, assert
// the same way). What each row pins is the ONE diagnostic, its line:column and
// its text, and that the program did NOT run: a green row here is a row whose
// program was REJECTED.
//
// Rows 4 and 5 are the named BOUNDARY CONTROL — the admitting twin of row 1
// (the bound at the instantiation the primitive DOES satisfy, `INumber<int>`),
// over 200 iterations, so a per-call leak cannot hide under the sanitizer's
// noise. They are green on the BASE and on this tip: a spec sentence decides
// their verdict (stdlib §2.19's own-type rule), and the check they express —
// `assertNoLeak` over a loop and the ASan leg — is one a corpus case cannot.
// They are red under the plausible wrong fix this commit body names: a reader
// that refused EVERY builtin-interface substitution against a primitive
// argument, without asking which instantiation the bound names.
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
// by a static abstraction at a NAMED argument. `int` conforms to `INumber<int>`
// only (stdlib §2.19: each static abstraction's own declaration is
// self-referential, so a conformer IS the type argument), so it does NOT
// satisfy `INumber<TimeSpan>` and the call must be refused.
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
    Console.WriteLine(H.F<int, INumber<TimeSpan>>(default(int)));
  end Main;
end Program;
)";

// The STEPPABLE pair (stdlib §2.19): `char` conforms to `ISteppable<char>`
// and `IParsable<char>` only, and the interface's own declaration is
// self-referential, so a primitive conforms to `ISteppable<T>` AT ITS OWN TYPE
// alone — `int` does not satisfy `ISteppable<DateTime>` either. The SAME
// question the other static abstraction asks, and the SAME reader answers it.
//
// The diagnostic lands at the call (line 9, column 23).
constexpr const char* kSteppableRepro = R"(module M;
public static class H
  public static method F<T, U>(a: T): int where T: U
    return 1;
  end F;
end H;
public class Program
  public static method Main()
    Console.WriteLine(H.F<int, ISteppable<DateTime>>(default(int)));
  end Main;
end Program;
)";

// The PARSABLE pair (stdlib §2.19): the third static abstraction, and the
// third stdlib value builtin to name.
//
// The diagnostic lands at the call (line 9, column 23).
constexpr const char* kParsableRepro = R"(module M;
public static class H
  public static method F<T, U>(a: T): int where T: U
    return 1;
  end F;
end H;
public class Program
  public static method Main()
    Console.WriteLine(H.F<int, IParsable<Guid>>(default(int)));
  end Main;
end Program;
)";

// The ADMITTING TWIN of row 1: the same bound, the same call — `U`
// substituted by the instantiation the primitive DOES satisfy.
// stdlib §2.19: `int` is an `INumber<int>` conformer, so the call is admitted.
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
      total := total + H.F<int, INumber<int>>(default(int));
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

constexpr const char* kNumberViolation =
    "type argument `int` does not satisfy the constraint `where T: "
    "INumber<TimeSpan>` (§14.2)";

constexpr const char* kSteppableViolation =
    "type argument `int` does not satisfy the constraint `where T: "
    "ISteppable<DateTime>` (§14.2)";

constexpr const char* kParsableViolation =
    "type argument `int` does not satisfy the constraint `where T: "
    "IParsable<Guid>` (§14.2)";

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
// Row 1 — the issue's repro: a primitive against a static abstraction at a
// NAMED argument does not satisfy the bound.
//
// Before the fix: the program COMPILED (the §14.2 reader deferred the named
// argument), printed "1" and exited 0.
//
// The diagnostic lands at the call (line 9, column 23).
// ---------------------------------------------------------------------------
BEZEL_TEST(type_param_bound_named_static_10564,
           issue_repro_refuses_a_primitive_at_a_named_static_argument) {
    const JitResult r = runAot(kIssueRepro);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, kConstraint));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, kNumberViolation));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":9:23: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(r, kConstraint), 1);
}

// ---------------------------------------------------------------------------
// Row 2 — the STEPPABLE pair (stdlib §2.19): the SAME question the other
// static abstraction asks, and the SAME reader answers it.
//
// Before the fix: the program COMPILED.
//
// The diagnostic lands at the call (line 9, column 23).
// ---------------------------------------------------------------------------
BEZEL_TEST(type_param_bound_named_static_10564,
           the_steppable_pair_is_refused_the_same_way) {
    const JitResult r = runAot(kSteppableRepro);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, kConstraint));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, kSteppableViolation));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":9:23: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(r, kConstraint), 1);
}

// ---------------------------------------------------------------------------
// Row 3 — the PARSABLE pair (stdlib §2.19): the third static abstraction.
//
// Before the fix: the program COMPILED.
//
// The diagnostic lands at the call (line 9, column 23).
// ---------------------------------------------------------------------------
BEZEL_TEST(type_param_bound_named_static_10564,
           the_parsable_pair_is_refused_the_same_way) {
    const JitResult r = runAot(kParsableRepro);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, kConstraint));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, kParsableViolation));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":9:23: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(r, kConstraint), 1);
}

// ---------------------------------------------------------------------------
// Row 4 — the named BOUNDARY CONTROL (the admitting twin of row 1): a
// primitive against the static instantiation it DOES satisfy is still
// admitted, over 200 iterations.
//
// Green on the BASE and on this tip: stdlib §2.19 decides its verdict ("`int`
// conform to all three" at its own type), and the leak check it expresses is
// one a corpus case cannot.
// ---------------------------------------------------------------------------
BEZEL_TEST(type_param_bound_named_static_10564,
           a_primitive_at_its_own_static_instantiation_is_admitted) {
    const JitResult r = runAot(kAdmittingTwin);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "200\n");
}

// ---------------------------------------------------------------------------
// Row 5 — the same control under the ASan leg: the generated code is
// instrumented and run under AddressSanitizer / LeakSanitizer.
// ---------------------------------------------------------------------------
BEZEL_TEST(type_param_bound_named_static_10564,
           the_admitting_twin_leaks_nothing_under_asan) {
    const JitResult r = runAotChecked(kAdmittingTwin);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "200\n");
    assertNoLeak(r);
}
