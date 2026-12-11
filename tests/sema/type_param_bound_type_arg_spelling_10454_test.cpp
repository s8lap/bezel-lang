// fix #10454 (spec §14.2 *Constraints*, §14.1 *Instantiation and its site*,
// v0.361): the §14.2 CALL-SITE constraint REJECTION names the bound with its
// TYPE ARGUMENT DROPPED — "where S: IBox" for a constraint the program
// declares as "where S: IBox<string>".
//
// WHAT THE DOCUMENTS REQUIRE.
//
//   * §14.2 *Constraints* (v0.361): the constraint is named in the
//     diagnostic, and §3.6 rule 4 (v0.361) requires a diagnostic to name
//     the offending type argument AND the structural reason. The bound's
//     type argument is part of what makes the constraint what it is:
//     `IBox` (the bare generic interface) admits a DIFFERENT set of
//     substitutions from `IBox<string>`, and the failing comparison was
//     against the latter.
//   * §14.1 *Instantiation and its site* (v0.361): "An instantiation of a
//     generic declaration is the constructed type or constructed member
//     obtained by substituting type arguments for its type parameters."
//     `IBox<string>` IS such an instantiation — the constraint as
//     declared, with its type argument already concrete. A diagnostic that
//     names the constraint must name it as the constraint stands.
//
// THE DEFECT (issue #10454, MEASURED on r30-c1 = 7818b116a).
//
// The call-site bound spelling was chosen by a `boundSubstituted` flag: the
// FULL spelling (head AND type arguments) was used only when the call's own
// type arguments CHANGED the bound (`substituted != bound`), and the HEAD
// NAME alone otherwise. A bound whose type argument is already CONCRETE —
// `IBox<string>` — is not changed by the substitution, so the flag stayed
// false and the diagnostic fell back to the head name:
//
//   type argument `Foo` does not satisfy the constraint `where S: IBox` (§14.2)
//
// The rule missed exactly the case the issue names: a bound that is ALREADY
// an instantiation. The same shape with a different bound argument
// (`where S: IBox<Num>`) printed the same dropped spelling, so the reader
// could not tell WHICH constraint was violated.
//
// The REJECTION itself is CORRECT in every case — only the spelling of the
// constraint was wrong. The fix spells the bound as it stands at the site,
// WITH its type arguments, in both cases.
//
// fix #10614 (v0.361) then fixed the OTHER half of the SAME line — the
// offending TYPE ARGUMENT's own spelling, which read the bare head `Foo` for
// the argument written `Foo<int>` — so the two needles below now name the
// argument whole too.
//
// ORACLE NOTE. Rows 1-2 are REJECTION-only: the program is refused at
// compile time, so it never runs — there is no stdout, no exit code and no
// allocation to leak (the neighbouring §14.2 rejection rows, #10549's and
// #8755's, assert the same way). What each row pins is the ONE diagnostic,
// its line:column and its text, and that the program did NOT run: a green
// row here is a row whose program was REJECTED.
//
// Rows 3-4 are the named BOUNDARY CONTROL — the admitting twin of row 1
// (the same bound, the argument the bound DOES admit), over 200 iterations,
// so a per-call leak cannot hide under the sanitizer's noise. They are green
// on the BASE and on this tip: a spec sentence decides their verdict
// (§14.2 rule 1 — the candidate's own declaration lists the interface in
// its inheritance clause), and the check they express — `assertNoLeak` over
// a loop and the ASan leg — is one a corpus case cannot. They are red under
// the plausible wrong fix this commit body names: a reader that refused
// EVERY argument against a bound whose type argument is concrete, or one
// that substituted the ARGUMENT's type arguments into the bound and so
// compared `Foo<int>` with `IBox<Foo<int>>`.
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

// The issue's repro, VERBATIM: a generic method's `where S: IBox<string>`
// bound, checked against `Foo<int>` at the call site. `Foo<int>` lists
// `IBox<int>` in its inheritance clause (§9.8), NOT `IBox<string>`, so the
// call must be refused (§14.2 rule 1).
//
// The diagnostic lands at the call (line 15, column 14).
constexpr const char* kIssueRepro = R"(module M;
public interface IBox<T>
  method Get(): T;
end IBox;
public class Foo<U>(u: U): IBox<U>
  public method Get(): U => u;
end Foo;
public class P
  public static method W<S>(a: S): int where S: IBox<string>
    return 0;
  end W;
end P;
public class Program
  public static method Main(): int
    var r := P.W<Foo<int>>(new Foo<int>(1));
    return 0;
  end Main;
end Program;
)";

// The SIBLING bound: the same shape with a DIFFERENT bound instantiation
// (`IBox<Num>`) and a different failing argument (`Foo<string>`). The
// diagnostic must name THIS constraint's own type argument, so a reader can
// tell which constraint was violated.
//
// The diagnostic lands at the call (line 15, column 14).
constexpr const char* kSiblingRepro = R"(module M;
public interface IBox<T>
  method Get(): T;
end IBox;
public class Foo<U>(u: U): IBox<U>
  public method Get(): U => u;
end Foo;
public class P
  public static method W<S>(a: S): int where S: IBox<int>
    return 0;
  end W;
end P;
public class Program
  public static method Main(): int
    var r := P.W<Foo<string>>(new Foo<string>("x"));
    return 0;
  end Main;
end Program;
)";

// The ADMITTING TWIN of row 1: the same bound, the argument the bound DOES
// admit — `Foo<string>` lists `IBox<string>` in its inheritance clause
// (§9.8), so it satisfies `where S: IBox<string>` (§14.2 rule 1) and the
// call is admitted.
//
// 200 iterations, so a per-call leak cannot hide under the sanitizer's noise;
// the stdout and the exit code are asserted (the control's whole point: the
// fix changes the SPELLING of the constraint, it does not stop a satisfied
// bound from admitting its argument).
constexpr const char* kAdmittingTwin = R"(module M;
public interface IBox<T>
  method Get(): T;
end IBox;
public class Foo<U>(u: U): IBox<U>
  public method Get(): U => u;
end Foo;
public class P
  public static method W<S>(a: S): int where S: IBox<string>
    return 1;
  end W;
end P;
public class Program
  public static method Main(): int
    var total := 0;
    var i := 0;
    while i < 200 do
      total := total + P.W<Foo<string>>(new Foo<string>("x"));
      i := i + 1;
    end;
    Console.WriteLine(total);
    return 0;
  end Main;
end Program;
)";

// The §14.2 *Constraints* diagnostic — the type argument does not satisfy
// the constraint the bound states.
constexpr const char* kConstraint = "does not satisfy the constraint";

// The bound as it stands at the call site: the constraint's own type
// argument is part of it (§14.1 *Instantiation and its site*, §14.2).
//
// fix #10614 (v0.361): the offending TYPE ARGUMENT is named with its own
// type arguments too — the argument written `Foo<int>` reads as `Foo<int>`,
// not as the bare head `Foo` (two arguments that differ only in their type
// arguments are two DIFFERENT types, §14.1).
constexpr const char* kStringBoundViolation =
    "type argument `Foo<int>` does not satisfy the constraint "
    "`where S: IBox<string>` (§14.2)";

constexpr const char* kNumBoundViolation =
    "type argument `Foo<string>` does not satisfy the constraint "
    "`where S: IBox<int>` (§14.2)";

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
// Row 1 — the issue's repro: the rejection names the bound WITH its type
// argument, and the offending TYPE ARGUMENT with its own type arguments.
//
// Before the fix: "type argument `Foo` does not satisfy the constraint
// `where S: IBox` (§14.2)" — the bound's `<string>` and the argument's
// `<int>` both dropped.
//
// The diagnostic lands at the call (line 15, column 14).
// ---------------------------------------------------------------------------
BEZEL_TEST(type_param_bound_type_arg_spelling_10454,
           issue_repro_names_the_bound_with_its_type_argument) {
    const JitResult r = runAot(kIssueRepro);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, kConstraint));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, kStringBoundViolation));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":15:14: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(r, kConstraint), 1);
}

// ---------------------------------------------------------------------------
// Row 2 — the SIBLING bound: the diagnostic names THIS constraint's own type
// argument, so the reader can tell which constraint was violated.
//
// Before the fix: "`where S: IBox`" — the `<Num>` dropped.
//
// The diagnostic lands at the call (line 15, column 14).
// ---------------------------------------------------------------------------
BEZEL_TEST(type_param_bound_type_arg_spelling_10454,
           a_sibling_bound_names_its_own_type_argument) {
    const JitResult r = runAot(kSiblingRepro);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, kConstraint));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, kNumBoundViolation));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":15:14: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(r, kConstraint), 1);
}

// ---------------------------------------------------------------------------
// Row 3 — the named BOUNDARY CONTROL (the admitting twin of row 1): the
// argument the bound DOES admit is still admitted, over 200 iterations.
//
// Green on the BASE and on this tip: §14.2 rule 1 decides its verdict (the
// candidate's own declaration lists the interface in its inheritance clause),
// and the leak check it expresses is one a corpus case cannot.
// ---------------------------------------------------------------------------
BEZEL_TEST(type_param_bound_type_arg_spelling_10454,
           the_admitting_twin_is_admitted_over_200_iterations) {
    const JitResult r = runAot(kAdmittingTwin);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "200\n");
}

// ---------------------------------------------------------------------------
// Row 4 — the same control under the ASan leg: the generated code is
// instrumented and run under AddressSanitizer / LeakSanitizer.
// ---------------------------------------------------------------------------
BEZEL_TEST(type_param_bound_type_arg_spelling_10454,
           the_admitting_twin_leaks_nothing_under_asan) {
    const JitResult r = runAotChecked(kAdmittingTwin);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "200\n");
    assertNoLeak(r);
}
