// fix #10597 (§14.2 *Constraints* / §14.1 *Instantiation and its site*,
// v0.361): the §14.2 constraint REJECTION at a generic TYPE-ALIAS
// instantiation named the bound with its type argument DROPPED.
//
// The alias's own `where` clause is read at the instantiation (§27.8: "uses of
// the alias must satisfy it"), and the rejection diagnostic names the
// constraint (§14.2). The alias
//
//     type MyBox<T> := Array<T> where T: IBox<string>;
//
// declares the bound `IBox<string>` — an INSTANTIATION (§14.1: "An
// instantiation of a generic declaration is the constructed type or
// constructed member obtained by substituting type arguments for its type
// parameters") — but the diagnostic read
//
//     type argument `Foo` does not satisfy the constraint `where T: IBox` (§14.2)
//
// so the reader cannot tell WHICH constraint was violated: the bare generic
// interface `IBox` admits a DIFFERENT set of substitutions from `IBox<string>`.
//
// THE CAUSE (src/sema/TypeResolution_Names.cpp, the alias-constraint path):
// the bound's name was built BY HAND, and the two branches of that one
// spelling disagreed — the DECLARED branch spelled the HEAD only
// (`bound->declaration->name`) while the IMPORTED branch appended the type
// arguments. This path was a THIRD, independent copy of the defect #10454
// reports for the call site and the declaration site, so #10454's fix did not
// reach it.
//
// THE FIX: the declared branch now spells the bound with the tree's ONE
// speller (`spellTypeRefWithArgs`, src/sema/TypeSpelling.hpp) — the head AND
// its type arguments — so the same bound is spelled the same way everywhere.
//
// The scope is WIDER than the alias case alone: the same path produces the
// §14.2 diagnostic for a `where T: U` bound whose `U` is substituted by a
// NAMED INSTANTIATION (row 2), and that spelling dropped the substitution's
// own type argument too.
//
// ORACLE NOTE. Rows 1 and 2 are REJECTION-only: the program is refused at
// compile time, so it never runs — there is no stdout, no exit code and no
// allocation to leak (the neighbouring §14.2 rejection rows assert the same
// way). What each row pins is the ONE diagnostic, its line:column and its
// text, and that the program did NOT run: a green row here is a row whose
// program was REJECTED with the bound spelled WHOLE.
//
// Rows 3 and 4 are the named BOUNDARY CONTROL — the admitting twin of row 1
// (the bound at the instantiation the argument DOES satisfy, `IBox<int>`),
// over 200 iterations, so a per-iteration leak cannot hide under the
// sanitizer's noise. They are green on the BASE and on this tip: a spec
// sentence decides their verdict (§14.1's instantiation + §14.2's conformance
// rule 1), and the check they express — `assertNoLeak` over a loop and the
// ASan leg — is one a corpus case cannot. They are red under the plausible
// wrong fix this commit body names: a reader that compared the ARGUMENT
// against the SPELLED bound (a string) instead of the RESOLVED one, or one
// that appended the type arguments to a bound that carries none.
//
// The rows assert the bound's own spelling, not the whole line: the TYPE
// ARGUMENT's spelling at this site (`Foo` for `Foo<int>`) is a separate
// defect, filed separately, and pinning it here would make this row flip
// when that one is fixed.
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
// `Foo<int>` implements `IBox<int>`, NOT `IBox<string>` — the interfaces are
// invariant (§12.9) — so the instantiation must be refused, and the refusal
// must name the constraint as it stands: `where T: IBox<string>`.
//
// The diagnostic lands at the alias instantiation (line 11, column 18).
constexpr const char* kIssueRepro = R"(module M;
public interface IBox<T>
  method Get(): T;
end IBox;
public class Foo<U>(u: U): IBox<U>
  public method Get(): U => u;
end Foo;
type MyBox<T> := Array<T> where T: IBox<string>;
public class Program
  public static method Main(): int
    var a := new MyBox<Foo<int>>();
    return 0;
  end Main;
end Program;
)";

// The WIDER scope of the same path: a `where T: U` bound whose `U` is
// substituted by a NAMED INSTANTIATION. `IComparable<long>` is an
// instantiation (§14.1), and the alias's constraint, read at the
// instantiation, NAMES it whole.
//
// The diagnostic lands at the alias instantiation (line 12, column 20).
constexpr const char* kSubstitutedRepro = R"(module M;
public class Box<T>
  public Value: T;
  public constructor(v: T) Value := v; end constructor;
end Box;
public class Plain
  public x: int;
end Plain;
type Pair<T, U> := Box<T> where T : U;
public class Program
  public static method Main(): int
    var bad := new Pair<Plain, IComparable<long>>(new Plain());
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
// point: the fix changes how the bound is SPELLED, it does not stop a
// satisfied bound from admitting its argument).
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

// The §14.2 *Constraints* diagnostic — the type argument does not satisfy the
// constraint the bound names. The bound is spelled WHOLE: the head AND the
// type argument the constraint declares.
constexpr const char* kConstraint = "does not satisfy the constraint";

constexpr const char* kIssueViolation =
    "does not satisfy the constraint `where T: IBox<string>` (§14.2)";

constexpr const char* kSubstitutedViolation =
    "does not satisfy the constraint `where T: IComparable<long>` (§14.2)";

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
// Row 1 — the issue's repro: a type alias whose `where` clause names the
// generic interface bound `IBox<string>`, instantiated with an argument that
// does not satisfy it.
//
// Before the fix: the bound was spelled `where T: IBox` — the type argument
// DROPPED, so the reader could not tell WHICH constraint was violated.
//
// The diagnostic lands at the alias instantiation (line 11, column 18).
// ---------------------------------------------------------------------------
BEZEL_TEST(type_alias_where_bound_spelling_10597,
           issue_repro_names_the_alias_bound_with_its_type_argument) {
    const JitResult r = runAot(kIssueRepro);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, kConstraint));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, kIssueViolation));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":11:18: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(r, kConstraint), 1);
}

// ---------------------------------------------------------------------------
// Row 2 — the same path, the WIDER scope: a `where T: U` bound whose `U` is
// substituted by a NAMED INSTANTIATION. The substitution names a whole
// instantiation, so the constraint names it whole too.
//
// Before the fix: the bound was spelled `where T: IComparable` — the
// substitution's own type argument DROPPED.
//
// The diagnostic lands at the alias instantiation (line 12, column 20).
// ---------------------------------------------------------------------------
BEZEL_TEST(type_alias_where_bound_spelling_10597,
           a_substituted_named_instantiation_is_named_whole) {
    const JitResult r = runAot(kSubstitutedRepro);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, kConstraint));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, kSubstitutedViolation));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":12:20: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(r, kConstraint), 1);
}

// ---------------------------------------------------------------------------
// Row 3 — the named BOUNDARY CONTROL (the admitting twin of row 1): the
// bound at the instantiation the argument DOES satisfy is still admitted,
// over 200 iterations.
//
// Green on the BASE and on this tip: §14.1's instantiation + §14.2's
// conformance rule 1 decide its verdict, and the leak check it expresses is
// one a corpus case cannot.
// ---------------------------------------------------------------------------
BEZEL_TEST(type_alias_where_bound_spelling_10597,
           a_satisfied_alias_bound_is_admitted) {
    const JitResult r = runAot(kAdmittingTwin);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "19900\n");
}

// ---------------------------------------------------------------------------
// Row 4 — the same control under the ASan leg: the generated code is
// instrumented and run under AddressSanitizer / LeakSanitizer.
// ---------------------------------------------------------------------------
BEZEL_TEST(type_alias_where_bound_spelling_10597,
           the_admitting_twin_leaks_nothing_under_asan) {
    const JitResult r = runAotChecked(kAdmittingTwin);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "19900\n");
    assertNoLeak(r);
}
