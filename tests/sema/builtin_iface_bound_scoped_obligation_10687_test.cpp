// Regression for #10687: the §14.2 rule 2 member check collected the members
// of EVERY built-in head the candidate lists, so a bound the candidate DOES
// satisfy was refused and the diagnostic named that bound
// (§14.2, stdlib §2.14 / §2.18 / §4.12, v0.361).
//
// THE RULE
// ========
// spec §14.2 (v0.361) *Interface conformance* (docs/Bezel_Language_Spec.md):
//
//   "2. **T is a record** that lists I (or any interface extending I) in its
//    inheritance clause and declares matching members"
//
// and *Type-parameter bounds*:
//
//   "`where T: IFoo` admits exactly the substitutions for which T conforms to
//    `IFoo` per the rule above."
//
// The conformance predicate is PER-I: the question asked at
// `where T: IEnumerable<char>` is "does R conform to `IEnumerable<char>`?",
// and the answer reads `IEnumerable<char>`'s member set — NOT
// `IFormattable`'s.
//
// THE DEFECT
// ==========
// `candidateDeclaresBuiltinIfaceMembers` (src/sema/TypeResolution_Checks.cpp)
// collected the required members from EVERY built-in base the candidate lists
// — `collectCandidateBuiltinBases` walks the whole user-base closure — and
// required ALL of them, whatever the bound being checked names.
//
// MEASURED on the tip (with #10533's picked fix `ac8c8faf85` present), with
// the issue's own programs:
//
//   `record R: IEnumerable<char>, IFormattable` declaring ONLY
//   `GetEnumerator`, at `where T: IEnumerable<char>`
//        REFUSED — "type argument `R` does not satisfy the constraint
//        `where T: IEnumerable<char>` (§14.2)"
//
// The record declares `IEnumerable<char>`'s ONLY member (`GetEnumerator`,
// stdlib §4.12) — it CONFORMS to the bound the diagnostic names. The member
// it is actually missing belongs to a DIFFERENT head (`IFormattable`'s
// `ToString(format: string): string`, stdlib §2.18), and that head's
// conformance is a DIFFERENT question, asked at its own bound.
//
// THE FIX
// =======
// The member obligation is SCOPED TO THE BOUND'S OWN HEAD: the bound's head,
// plus the heads that EXTEND it among those the candidate lists (a candidate
// that lists `IList<int>` conforms to `IEnumerable<int>` — stdlib §4.1 /
// §4.12 — and owes `IList<int>`'s own members for that conformance). A head
// that does not extend the bound's head contributes nothing.
//
// THE ROWS
// ========
// Two rows. Each was RED on the tip (the program is REFUSED there) and GREEN
// with #10687's fix (the program compiles clean and runs):
//
//   * the issue's own program — a record listing `IEnumerable<char>` AND
//     `IFormattable`, declaring only `GetEnumerator`, at
//     `where T: IEnumerable<char>`;
//   * the same shape with the other head in the bound's place — a record
//     listing `ISerializer` AND `IFormattable`, declaring only
//     `ToString(format: string): string`, at `where T: IFormattable`.
//
// THE FIRST ROW IS FLIPPED BY fix #10694 (§10.5 / §14.2 rules 1-2 and 4 / §11.2,
// v0.362) — and the flip is a CONQUENCE of that fix, not a weakening.
//
// The first row's program was ADMITTED AT ITS DECLARATION only because of the
// #10694 gap: the record lists `IFormattable` and declares NONE of its members
// (`ToString(format: string): string`, stdlib §2.18), and the declaration-site
// completeness check did not know `IFormattable` — the very gap #10694 closes.
// With the gap closed, the record's DECLARATION is refused ("concrete record
// `R` does not implement inherited abstract member `ToString` (§12.5)") — the
// same treatment a record listing a USER interface with no member already got,
// and the same treatment the record over `IEnumerable<char>` already got.
//
// The row's OWN subject — the BOUND's obligation is scoped to the bound's own
// head — is UNCHANGED and still pinned, now by the ABSENCE of the bound's
// diagnostic: the record declares `IEnumerable<char>`'s only member, so it
// satisfies `where T: IEnumerable<char>` and the bound draws NO constraint
// diagnostic. The row therefore asserts BOTH halves: the declaration IS
// refused (the new diagnostic), and the bound is NOT (no constraint
// diagnostic). A fix that scoped the bound to every head the candidate lists
// would draw the constraint diagnostic and fail the row.
//
// The second row is UNCHANGED: that record declares `IFormattable`'s member, so
// its declaration is legal, and the row still asserts that the program compiles
// clean and runs.
//
// The MIRRORS — the same record at the bound it does NOT satisfy (which must
// still be REFUSED, and must name THAT bound), and the record declaring
// BOTH members (admitted at either bound) — are GREEN on both arms, so they
// are NOT gtest rows (lane contract §7): they are harvested into the
// conformance corpus from this lane's probe directory
// (`corpus-candidates/`).
//
// Every row's program LOOPS 200 times and prints on each turn, so the "the
// program did not run" assertion is an observation and not a tautology: a
// wrongly-refused program would print nothing, and a wrongly-admitted one
// would print 200 lines.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// The program COMPILED CLEAN and RAN: no diagnostic at all, and the 200
// "ok" lines are on stdout.
//
// `runAot` fills `JitResult::diagnostics` only on a REJECT, so this is not a
// vacuous assertion: on the tip the program is REJECTED and the §14.2
// diagnostic is in `diagnostics` — the row is RED there.
void expectCompiledAndRan(const JitResult& r) {
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    std::string expected;
    for (int i = 0; i < 200; ++i) expected += "ok\n";
    BEZEL_EXPECT_EQ(r.stdoutText, expected);
}

// The FIRST row's program, after fix #10694: REFUSED AT THE RECORD'S
// DECLARATION (it lists `IFormattable` and declares none of its members), and
// NOT at the bound (it declares `IEnumerable<char>`'s only member, so it
// satisfies `where T: IEnumerable<char>` — the scoping #10687 fixed).
//
// The two halves are separate assertions, and each one discriminates:
//   * the declaration's diagnostic — a fix that did not close the #10694 gap
//     leaves the program ADMITTED, and the row fails;
//   * the ABSENCE of the bound's diagnostic — a fix that scoped the bound to
//     every head the candidate lists draws it, and the row fails.
//
// `runAot` fills `JitResult::diagnostics` only on a REJECT, so the "no
// constraint diagnostic" assertion is not vacuous: the program IS rejected
// (at the declaration), and the diagnostics carry that one refusal.
void expectRefusedAtTheDeclarationOnly(const JitResult& r) {
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r,
        "concrete record `R` does not implement inherited abstract member "
        "`ToString` (§12.5)"));
    BEZEL_EXPECT_FALSE(bezel::test::diagnosticMessageContains(
        r, "does not satisfy the constraint"));
}

}  // namespace

// ============================================================================
// The issue's own program: a record that lists `IEnumerable<char>` AND
// `IFormattable` and declares ONLY `GetEnumerator` — `IEnumerable<char>`'s
// only member (stdlib §4.12) — at `where T: IEnumerable<char>`.
//
// The record CONFORMS to `IEnumerable<char>`: it lists it and it declares the
// matching member, so the BOUND is satisfied — the scoping #10687 fixed, and
// the row still pins it (no constraint diagnostic).
//
// The record does NOT conform to `IFormattable` — it declares none of that
// head's members (`ToString(format: string): string`, stdlib §2.18) — so its
// DECLARATION is refused (fix #10694: §14.2 rule 2, §11.2, and the §12.5
// completeness check; the same treatment a record over a USER interface gets).
//
// RED on the tip (the program is REFUSED there) and GREEN with the fix — with
// the flip fix #10694 forced: the program's ADMISSION at its declaration was
// the #10694 gap itself, so the row now pins the refusal.
// ============================================================================

// per §14.2 rule 2 and *Type-parameter bounds*, stdlib §4.12 (`IEnumerable`,
// `GetEnumerator`; v0.361), fix #10687; the DECLARATION's refusal per
// fix #10694 (§10.5 / §14.2 rules 1-2 and 4 / §11.2, stdlib §2.18, v0.362)
BEZEL_TEST(builtin_iface_bound_scoped_obligation_10687,
           record_listing_two_heads_is_refused_at_its_declaration_and_conforms_at_the_bound_14_2) {
    auto r = runAot(R"(
module M;
public class E: IEnumerator<char>
  public method MoveNext(): bool => false;
  public property Current: char => 'a';
end E;
public record R: IEnumerable<char>, IFormattable
  public method GetEnumerator(): owned IEnumerator<char>
    return new E();
  end GetEnumerator;
end R;
public class Repo<T> where T: IEnumerable<char>
end Repo;
public class Use
  private _r: Repo<R>?;
end Use;
public class Program
  public static method Main()
    var i: int := 0;
    while i < 200 do
      Console.WriteLine("ok");
      i := i + 1;
    end while;
  end Main;
end Program;
)");
    expectRefusedAtTheDeclarationOnly(r);
}

// ============================================================================
// The same shape with the other head in the bound's place: a record that lists
// `ISerializer` AND `IFormattable` and declares ONLY
// `ToString(format: string): string` — `IFormattable`'s member (stdlib
// §2.18) — at `where T: IFormattable`.
//
// The record CONFORMS to `IFormattable`: it lists it and it declares the
// matching member. The thirteen members it lacks belong to `ISerializer`
// (stdlib §2.14), whose conformance is asked at its own bound.
//
// RED on the tip (the program is REFUSED there) and GREEN with the fix.
// ============================================================================

// per §14.2 rule 2 and *Type-parameter bounds*, stdlib §2.18 (`IFormattable`,
// `ToString`; v0.361), fix #10687
BEZEL_TEST(builtin_iface_bound_scoped_obligation_10687,
           record_listing_two_heads_conforms_at_the_second_head_14_2) {
    auto r = runAot(R"(
module M;
public record W: ISerializer, IFormattable
  public method ToString(format: string): string => "x";
end W;
public class Repo<T> where T: IFormattable
end Repo;
public class Use
  private _w: Repo<W>?;
end Use;
public class Program
  public static method Main()
    var i: int := 0;
    while i < 200 do
      Console.WriteLine("ok");
      i := i + 1;
    end while;
  end Main;
end Program;
)");
    expectCompiledAndRan(r);
}
