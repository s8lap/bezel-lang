// fix #10046 (spec §14.2 *A type parameter as the type argument* case 1 and
// *Interface conformance* rule 6, v0.361): a naming whose type argument is an
// OPEN type parameter, and whose bound is a PLAIN interface bound, was decided
// at the enclosing type's INSTANTIATION sites — so a naming that was never
// examined was ADMITTED, and a self bound over an unconstrained parameter was
// ADMITTED the same way.
//
// SPEC BASIS (QUOTED, v0.361 — spec §14.2, *A type parameter as the type
// argument*).
//   "Where a constraint's satisfaction turns on a type parameter in scope, it
//    is decided at the instantiation site (§14.1) that names the argument, by
//    the constraints of the parameters it turns on"
//   "The argument is a type parameter `P` ... the constraint is decided at
//    that site, by `P`'s own constraints. `P` satisfies the constraint
//    exactly when its constraints guarantee it at every substitution they
//    admit, as a matter of language rule — an ordinary interface's
//    conforming set is open, so an interface bound excludes only what a
//    language rule excludes."
//   case 1: "a field `C<W>` in `class Box<W>`" — "rejected in an unconstrained
//    `class Box<W>`"
// SPEC BASIS (QUOTED, v0.361 — spec §14.2, *Interface conformance* rule 6).
//   "T is a type parameter whose constraints guarantee conformance to I: a
//    type-bound constraint naming I or an interface extending I, or a class
//    bound naming a class that conforms to I under rule 1, directly or through
//    a `where T: U` chain."
//
// THE DEFECT. `Resolver::decideOpenParamTypeBound` decided a naming whose
// argument is an open type parameter AT THAT SITE — but only when the bound's
// own TEXT named a type parameter in scope (`where T: IEntity<K>`). A plain
// interface bound (`where T: IFoo`) and the SELF bound
// (`where T: IComparable<T>`) fell through to the DEFERRED path, which
// discharges the obligation against the enclosing type's instantiation sites.
// So `class Box<W> private _b: C<W>?;` over an unconstrained `W` was
// ADMITTED whenever `Box` was never instantiated — the obligation had nothing
// to discharge against, so the naming was never examined at all.
//
// THE FIX. §14.2's scope sentence is about the ARGUMENT, not about the bound's
// text: the argument here IS a type parameter in scope, so the constraint is
// decided at the naming, by that parameter's own declared constraints, whether
// or not the enclosing type is ever instantiated. The SELF bound substitutes
// the argument for the self reference (`Sorter<A>` under
// `where T: IComparable<T>` states `A: IComparable<A>`) and is decided the
// same way.
//
// ROWS.
//   Row 1 — the issue's literal repro, verbatim: the naming `C<W>` is REFUSED
//           at the naming site (line 7, column 33) with EXACTLY ONE §14.2
//           bound diagnostic. RED on the base — the base ADMITS the program,
//           so no diagnostic is emitted at all.
//   Row 2 — the SELF bound: `class Wrap<A> private _s: Sorter<A>?;` over an
//           UNCONSTRAINED `A` is REFUSED at the naming site (line 5, column
//           15) with EXACTLY ONE §14.2 bound diagnostic, naming the
//           substituted bound `IComparable<A>`. RED on the base — the base
//           ADMITS the program.
//
// NO LEAK LOOP. Both programs are REFUSED at compile time, so they never run
// and allocate nothing at runtime — the 200-iteration leak loop the
// neighbouring runtime rows use has nothing to observe here. The sibling
// #10081 row (a compile-time refusal of the same shape) is shaped the same
// way.
//
// The admitting twins (`class Box<W> where W: IFoo`, `class Wrap<A> where A:
// IComparable<A>`, and a concrete `C<Impl>`) are green on the base and live
// in the conformance corpus, not here.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAot;

namespace {

// The issue's literal repro (#10046), verbatim. The naming `C<W>` is on line
// 7, column 33 — the diagnostic must land there.
const std::string kIssueRepro =
    "module M;\n"
    "public interface IFoo\n"
    "  method F();\n"
    "end IFoo;\n"
    "public class C<T> where T: IFoo\n"
    "end C;\n"
    "public class Box<W> private _b: C<W>?;\n"
    "end Box;\n"
    "public class Program\n"
    "  public static method Main()\n"
    "    Console.WriteLine(\"ok\");\n"
    "  end Main;\n"
    "end Program;\n";

// The SELF bound: `Sorter<T> where T: IComparable<T>`, named `Sorter<A>`
// inside `class Wrap<A>` over an UNCONSTRAINED `A`. The naming is on line 5,
// column 15.
const std::string kSelfBoundRepro =
    "module M;\n"
    "public class Sorter<T> where T: IComparable<T>\n"
    "end Sorter;\n"
    "public class Wrap<A>\n"
    "  private _s: Sorter<A>?;\n"
    "end Wrap;\n"
    "public class Program\n"
    "  public static method Main()\n"
    "    Console.WriteLine(\"ok\");\n"
    "  end Main;\n"
    "end Program;\n";

}  // namespace

// ── Row 1 (the issue's own repro, verbatim): a PLAIN interface bound over an
// unconstrained parameter, in a naming whose enclosing type is NEVER
// instantiated. The constraint is not satisfied at the naming, so the naming
// is refused there (§14.2 case 1) — the enclosing type's instantiation sites
// are not where the question is asked.
//
// RED on the base — the base ADMITS the program (no diagnostic at all) —
// GREEN with the fix.
BEZEL_TEST(constraint_open_param_plain_bound_10046,
           plain_bound_over_unconstrained_param_is_refused_at_the_naming) {
    auto r = runAot(kIssueRepro);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    // The diagnostic names the ARGUMENT (`W`), the CONSTRAINT (`where T:
    // IFoo`) and the PARAMETER (`T`).
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "type argument `W` does not satisfy the constraint "
           "`where T: IFoo` (§14.2)"));
    // EXACTLY ONE diagnostic: the deferred path must not add a second one.
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(
                        r, "does not satisfy the constraint"),
                    1);
    // ... and it lands AT THE NAMING `C<W>` (line 7, column 33).
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":7:33: "));
    // The program never ran, so it produced no output.
    BEZEL_EXPECT_TRUE(r.stdoutText.empty());
}

// ── Row 2 (the SELF bound — `where T: IComparable<T>` — over an
// unconstrained parameter): the naming `Sorter<A>` states `A: IComparable<A>`
// (the argument substituted for the self reference), which an unconstrained
// `A` does not guarantee, so the naming is refused at the naming site.
//
// RED on the base — the base ADMITS the program (the self bound took the
// deferred path) — GREEN with the fix.
BEZEL_TEST(constraint_open_param_plain_bound_10046,
           self_bound_over_unconstrained_param_is_refused_at_the_naming) {
    auto r = runAot(kSelfBoundRepro);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    // The bound is spelled AS THIS NAMING STATES IT (§14.1): the argument `A`
    // substituted for the constraint's own parameter.
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "type argument `A` does not satisfy the constraint "
           "`where T: IComparable<A>` (§14.2)"));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(
                        r, "does not satisfy the constraint"),
                    1);
    // ... and it lands AT THE NAMING `Sorter<A>` (line 5, column 15).
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":5:15: "));
    BEZEL_EXPECT_TRUE(r.stdoutText.empty());
}
