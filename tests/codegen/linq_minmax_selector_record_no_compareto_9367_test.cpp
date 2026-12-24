// Regression test for issue #9367 — the SELECTOR `Min`/`Max` whose result type
// `U` is a USER RECORD that has NO `CompareTo`.
//
// This file pins the NAMED BEHAVIOUR FLIP that the #9367 fix introduces: a
// record `U` that does not implement `IComparable<U>` is now REFUSED with a
// diagnostic, where before the fix it was compiled and answered with the
// record's first field (read out of bounds).
//
// WHAT THE DOCUMENTS REQUIRE.
//
//   * stdlib §5 (v0.360) declares the selector form as
//         public method Min<U>(selector: (T) -> U): U where U: IComparable<U>;
//         public method Max<U>(selector: (T) -> U): U where U: IComparable<U>;
//     ⇒ the result type `U` must satisfy `U: IComparable<U>`. A record that
//     declares no `CompareTo` does NOT conform to `IComparable<U>` (stdlib
//     §2.8 declares the interface and its comparison contract), so the bound
//     of the selector overloads is NOT satisfied.
//   * spec §14.2 (v0.360) is the conformance rule: "`where T: IFoo` |
//     Non-nullable types conforming to `IFoo`: classes implementing it,
//     **records and enums implementing it**, interfaces extending it, and
//     primitives conforming through their standard-library declarations …" —
//     a RECORD is an admissible `U`, but only when it implements the
//     interface's members.
//
// THE BEHAVIOUR FLIP (MEASURED).
//
//   * On the base (r30-c1 @ bc729a887) this program COMPILED: the record
//     `U` reached the numeric arm of the SELECTOR `Min`/`Max` lowering, the
//     accumulator stayed the `int` default (a 4-byte word where the 8-byte
//     record is expected) and the ORDER was the record's first field — the
//     program printed `2` and then read out of bounds
//     ("AddressSanitizer: stack-buffer-overflow … READ of size 4").
//   * With the #9367 fix the arm FAILS CLOSED: the program is REFUSED with
//     the diagnostic this row pins, at the call's real line and column. The
//     refusal is a COMPILE-TIME rejection, so the program never runs — this
//     row is therefore about the DIAGNOSTIC, not about an exit code.
//
// ⇒ THIS ROW IS RED ON THE BASE (the program compiles and runs there, so the
// rejection never happens) and GREEN with the fix.
//
// The `runAot` oracle is the right one here: the row's subject is a
// compile-time REJECTION, and the AOT path captures a reject's stderr as a
// diagnostic. `failedAtCompileTimeWithRealLocation` is the STRONG form of the
// claim — it excludes a crash, a signal, a timeout and a sanitizer report, so
// the row cannot be satisfied by the compiler dying — and the needles pin the
// diagnostic's own words.

#include "support/aot_support.hpp"
#include "support/aot_result_asserts.hpp"  // failedAtCompileTimeWithRealLocation
#include "test_harness.hpp"

#include <string>

using bezel::test::runAot;

namespace {

// The REJECTED program: a two-field record with NO `CompareTo` (so it does
// not conform to `IComparable<Pt>`), selected onto itself by `Max`.
const char* kProgNoCompareTo = R"(module M;
public record Pt(X: int, Y: int);
public class Program
  public static method Main()
    var a := new Array<Pt>();
    a.Add(new Pt(1, 30)); a.Add(new Pt(2, 10));
    var hi := a.Max(lambda(p) => p);
    Console.WriteLine(hi.X);
  end Main;
end Program;
)";

}  // namespace

// The NAMED FLIP: a record `U` with no `CompareTo` is REFUSED, with a
// diagnostic that names the unsatisfied bound and the reason.
//
// MEASURED on the base: the program compiled, printed `2` and read out of
// bounds — the row failed because no rejection happened at all.
//
// BEHAVIOUR FLIP (fix #10936, stdlib §5 / spec §14.2, v0.376): the refusal
// MOVED from CODEGEN to SEMA. The bound `U: IComparable<U>` is a SEMANTIC
// rule, and the §5 selector gate now reads it in the same place as the §5
// ORDERING operators' `TKey: IComparable<TKey>` gate — one predicate
// (`ExprTC::typeSatisfiesSelfComparable`), so the two cannot disagree. The
// diagnostic is therefore now the SEMANTIC one ("`Pt` does not conform to
// `IComparable<Pt>` — the bound is the SELF-recurrence"), where it used to
// be CODEGEN's lowering detail ("its `CompareTo` could not be resolved for
// dispatch"). The refusal itself, its compile-time nature, its real source
// location, the bound it names and the offending type it names are all
// UNCHANGED — only the reason clause moved to the layer that owns the rule.
BEZEL_TEST(linq_minmax_selector_record_no_compareto_9367,
           a_record_u_without_a_compare_to_is_refused) {
    auto r = runAot(kProgNoCompareTo);

    // The program must be REJECTED by the compiler at a real source
    // location — not crash, not hang, not run.
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));

    // …and the diagnostic must name the unsatisfied bound: the selector's
    // result type does not satisfy `U: IComparable<U>` …
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r,
        "Max(selector) requires the selector's result type to "
        "satisfy `U: IComparable<U>`"));

    // … and the diagnostic must name the offending result type …
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "`Pt` does not"));

    // … because the type does not reach `IComparable` at its OWN type
    // arguments — the SELF-recurrence the bound asks for (§14.2).
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "the bound is the SELF-recurrence"));
}
