// fix #10614 (spec §14.2 *Constraints*, §14.1 *Instantiation and its site*,
// v0.361): the §14.2 constraint REJECTION names the offending TYPE ARGUMENT
// with its OWN type arguments DROPPED — "type argument `Foo`" for an argument
// written "Foo<string>".
//
// WHAT THE DOCUMENTS REQUIRE.
//
//   * §14.2 *Constraints* (v0.361): the constraint is named in the
//     diagnostic, and §3.6 rule 4 (v0.361) requires a diagnostic to name the
//     offending type argument AND the structural reason.
//   * §14.1 *Instantiation and its site* (v0.361): "An instantiation of a
//     generic declaration is the constructed type or constructed member
//     obtained by substituting type arguments for its type parameters."
//     `Foo<string>` IS such an instantiation — a CONSTRUCTED type — and the
//     type arguments are part of what makes it THAT type: `Foo<string>` and
//     `Foo<bool>` are two DIFFERENT types, so a diagnostic that names only
//     the head (`Foo`) names neither of them, and the reader cannot tell
//     WHICH argument failed.
//
// THE DEFECT (issue #10614, MEASURED on r30-c1 @ 9bf8f120a).
//
// Three sites spelled the offending argument by its HEAD alone:
//
//   * the type-alias path — src/sema/TypeResolution_Names.cpp: the argument
//     was spelled by the file-local `typeRefSpelling` lambda, which answers
//     `declaration->name` (the head) for a Named reference;
//   * the call-site path — src/sema/ExprTypecheck_Calls.cpp: the
//     `genericConstraintArgName` spelling, head only, while the SIBLING arm
//     of the SAME diagnostic already used `spellTypeRefWithArgs` — so the two
//     arms of ONE diagnostic already disagreed;
//   * the declaration site — src/sema/TypeResolution_Checks.cpp: the
//     `typeNodeSpelling` Named arm printed `t->name->parts` and dropped the
//     node's own `genericArgs`.
//
// So two DIFFERENT arguments produced the IDENTICAL diagnostic line:
//
//   type argument `Foo` does not satisfy the constraint `where T: IBox<int>` (§14.2)
//
// The REJECTION itself is CORRECT in every case — only the spelling of the
// offending argument was wrong. The fix spells the argument as it stands at
// the site, WITH its type arguments.
//
// ORACLE NOTE. Rows 1-4 are REJECTION-only: the program is refused at
// compile time, so it never runs — there is no stdout, no exit code and no
// allocation to leak (the neighbouring §14.2 rejection rows, #10454's and
// #10597's, assert the same way). What each row pins is the ONE diagnostic,
// its line:column and its text, and that the program did NOT run: a green row
// here is a row whose program was REJECTED.
//
// Rows 5-6 are the named BOUNDARY CONTROL — the admitting twin of row 1 (the
// same alias, the type argument the constraint DOES admit), over 200
// iterations, so a per-iteration leak cannot hide under the sanitizer's
// noise. They are green on the BASE and on this tip: a spec sentence decides
// their verdict (§12.9's invariance and §14.2 rule 1 — the candidate's own
// declaration lists the interface in its inheritance clause), and the check
// they express — `assertNoLeak` over a loop and the ASan leg — is one a
// corpus case cannot.
//
// The rows assert the ARGUMENT's spelling only (the "does not satisfy the
// constraint" tail is where the BOUND is spelled, and the bound's own
// spelling is the subject of #10454 and #10597), so this file does not pin
// the bound half.
//
// Spec revision v0.361.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// The issue's repro, VERBATIM: a generic type alias whose `where` clause
// names a generic interface bound, instantiated with a type argument that
// does not satisfy it.
//
// `Foo<string>` implements `IBox<string>`, NOT `IBox<int>` — the interfaces
// are invariant (§12.9) — so the instantiation must be refused, and the
// refusal must name the offending argument as it was WRITTEN.
//
// The diagnostic lands at the alias instantiation (line 15, column 18).
constexpr const char* kIssueRepro = R"(module M;
public interface IBox<T>
  method Get(): T;
end IBox;
public class Foo<U>(u: U): IBox<U>
  public method Get(): U => u;
end Foo;
public class Box<T>
  public Value: T;
  public constructor(v: T) Value := v; end constructor;
end Box;
type MyBox<T> := Box<T> where T: IBox<int>;
public class Program
  public static method Main(): int
    var a := new MyBox<Foo<string>>(new Foo<string>("x"));
    return 0;
  end Main;
end Program;
)";

// The SIBLING argument of row 1: the SAME program with `Foo<bool>` — a
// DIFFERENT type argument, which the pre-fix diagnostic named IDENTICALLY
// ("type argument `Foo`"). The two lines must now differ, or the reader
// still cannot tell which argument failed.
//
// The diagnostic lands at the alias instantiation (line 15, column 18).
constexpr const char* kSiblingRepro = R"(module M;
public interface IBox<T>
  method Get(): T;
end IBox;
public class Foo<U>(u: U): IBox<U>
  public method Get(): U => u;
end Foo;
public class Box<T>
  public Value: T;
  public constructor(v: T) Value := v; end constructor;
end Box;
type MyBox<T> := Box<T> where T: IBox<int>;
public class Program
  public static method Main(): int
    var a := new MyBox<Foo<bool>>(new Foo<bool>(true));
    return 0;
  end Main;
end Program;
)";

// The CALL SITE: a generic method's `where S: IBox<string>` bound, checked
// against `Foo<int>` at the call. `Foo<int>` lists `IBox<int>` in its
// inheritance clause (§9.8), NOT `IBox<string>`, so the call must be
// refused (§14.2 rule 1), and the refusal must name the offending argument
// with its own type arguments.
//
// The diagnostic lands at the call (line 15, column 14).
constexpr const char* kCallSiteRepro = R"(module M;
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

// The DECLARATION SITE: a generic class's `where T: IBox<int>` bound,
// checked against `Foo<string>` at the instantiation.
//
// The diagnostic lands at the instantiation (line 14, column 18).
constexpr const char* kDeclarationSiteRepro = R"(module M;
public interface IBox<T>
  method Get(): T;
end IBox;
public class Foo<U>(u: U): IBox<U>
  public method Get(): U => u;
end Foo;
public class Repo<T> where T: IBox<int>
  public Value: T;
  public constructor(v: T) Value := v; end constructor;
end Repo;
public class Program
  public static method Main(): int
    var r := new Repo<Foo<string>>(new Foo<string>("x"));
    return 0;
  end Main;
end Program;
)";

// The ADMITTING TWIN of row 1: the SAME shape — a generic type alias whose
// `where` clause names a generic interface bound — at the instantiation the
// type argument DOES satisfy. `Foo<int>` implements `IBox<int>`, so the
// alias's constraint is satisfied and the instantiation is admitted.
//
// 200 iterations, so a per-iteration leak cannot hide under the sanitizer's
// noise; the stdout and the exit code are asserted (the control's whole
// point: the fix changes how the offending argument is SPELLED, it does not
// stop a satisfied constraint from admitting its argument).
constexpr const char* kAdmittingTwin = R"(module M;
public interface IBox<T>
  method Get(): T;
end IBox;
public class Foo<U>(u: U): IBox<U>
  public method Get(): U => u;
end Foo;
public class Box<T>
  public Value: T;
  public constructor(v: T) Value := v; end constructor;
end Box;
type MyBox<T> := Box<T> where T: IBox<int>;
public class Program
  public static method Main(): int
    var total := 0;
    var i := 0;
    while i < 200 do
      using var f := new Foo<int>(i);
      using var b := new MyBox<Foo<int>>(f);
      total := total + b.Value.Get();
      i := i + 1;
    end;
    Console.WriteLine(total);
    return 0;
  end Main;
end Program;
)";

// The §14.2 *Constraints* diagnostic — the type argument does not satisfy
// the constraint the bound names.
constexpr const char* kConstraint = "does not satisfy the constraint";

// The offending type argument, spelled WHOLE: the head AND its own type
// arguments (§14.1 *Instantiation and its site*).
constexpr const char* kStringArgViolation =
    "type argument `Foo<string>` does not satisfy the constraint";

constexpr const char* kBoolArgViolation =
    "type argument `Foo<bool>` does not satisfy the constraint";

constexpr const char* kIntArgViolation =
    "type argument `Foo<int>` does not satisfy the constraint";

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
// Row 1 — the issue's repro: the rejection names the offending type argument
// WITH its own type arguments.
//
// Before the fix: "type argument `Foo` does not satisfy the constraint" — the
// `<string>` dropped.
//
// The diagnostic lands at the alias instantiation (line 15, column 18).
// ---------------------------------------------------------------------------
BEZEL_TEST(type_argument_type_args_spelling_10614,
           issue_repro_names_the_type_argument_with_its_type_arguments) {
    const JitResult r = runAot(kIssueRepro);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, kConstraint));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, kStringArgViolation));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":15:18: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(r, kStringArgViolation),
                    1);
}

// ---------------------------------------------------------------------------
// Row 2 — the SIBLING argument: two different arguments, two different lines.
//
// Before the fix: "type argument `Foo`" — the IDENTICAL line row 1 read, so
// the reader could not tell which argument failed.
//
// The diagnostic lands at the alias instantiation (line 15, column 18).
// ---------------------------------------------------------------------------
BEZEL_TEST(type_argument_type_args_spelling_10614,
           the_sibling_argument_is_named_distinctly) {
    const JitResult r = runAot(kSiblingRepro);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, kConstraint));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, kBoolArgViolation));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":15:18: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(r, kBoolArgViolation),
                    1);
}

// ---------------------------------------------------------------------------
// Row 3 — the CALL SITE: the rejection names the offending type argument
// with its own type arguments.
//
// Before the fix: "type argument `Foo`" — the `<int>` dropped.
//
// The diagnostic lands at the call (line 15, column 14).
// ---------------------------------------------------------------------------
BEZEL_TEST(type_argument_type_args_spelling_10614,
           the_call_site_names_the_type_argument_with_its_type_arguments) {
    const JitResult r = runAot(kCallSiteRepro);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, kConstraint));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, kIntArgViolation));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":15:14: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(r, kIntArgViolation),
                    1);
}

// ---------------------------------------------------------------------------
// Row 4 — the DECLARATION SITE: the rejection names the offending type
// argument with its own type arguments.
//
// Before the fix: "type argument `Foo`" — the `<string>` dropped.
//
// The diagnostic lands at the instantiation (line 14, column 18).
// ---------------------------------------------------------------------------
BEZEL_TEST(type_argument_type_args_spelling_10614,
           the_declaration_site_names_the_type_argument_with_its_type_arguments) {
    const JitResult r = runAot(kDeclarationSiteRepro);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, kConstraint));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, kStringArgViolation));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":14:18: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(r, kStringArgViolation),
                    1);
}

// ---------------------------------------------------------------------------
// Row 5 — the named BOUNDARY CONTROL (the admitting twin of row 1): the type
// argument the constraint DOES admit is still admitted, over 200 iterations.
//
// Green on the BASE and on this tip: §12.9's invariance and §14.2 rule 1
// decide its verdict (the candidate's own declaration lists the interface in
// its inheritance clause), and the leak check it expresses is one a corpus
// case cannot.
// ---------------------------------------------------------------------------
BEZEL_TEST(type_argument_type_args_spelling_10614,
           the_admitting_twin_is_admitted_over_200_iterations) {
    const JitResult r = runAot(kAdmittingTwin);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "19900\n");
}

// ---------------------------------------------------------------------------
// Row 6 — the same control under the ASan leg: the generated code is
// instrumented and run under AddressSanitizer / LeakSanitizer.
// ---------------------------------------------------------------------------
BEZEL_TEST(type_argument_type_args_spelling_10614,
           the_admitting_twin_leaks_nothing_under_asan) {
    const JitResult r = runAotChecked(kAdmittingTwin);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "19900\n");
    assertNoLeak(r);
}
