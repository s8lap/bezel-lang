// fix #11429 (§14.2 / §17.11 / §9.9, v0.377): a NULLABLE record was
// refused at a `where T: new()` type argument with the NON-NULLABLE form's
// ground — "a constructor-only record … which has no well-defined default
// value" — though §17.11 makes every `T?` defaultable.
//
// THE RULE.
//
// §17.11 (v0.377), QUOTED: "The types for which `default(T)` is defined are
// exactly the defaultable types — a derived type property (§3.6): every
// nullable type `T?`, and every non-nullable value type whose components are
// recursively defaultable." So the NULLABLE form of a record is defaultable
// whatever the record's own fields are, and whatever §9.9 says of the
// record.
//
// §14.2 (v0.377), the value arm of the `new()` row, QUOTED: "A nullable
// value type (`int?`, `Priority?`, the nullable form of any record, enum or
// choice) is such a substitution and is always defaultable, so it satisfies
// the constraint, and `new T()` there is `null`."
//
// §9.9's constructor-only rule is about the RECORD: "a constructor-only
// record … is not defaultable" — it is on §17.11's "Not defaultable" list
// as the NON-NULLABLE record's own property. The nullable form `CO?` is a
// nullable VALUE type, and §17.11's first clause covers it.
//
// THE DEFECT (measured on the base, issue #11429). The METHOD-CALL site
// (`ExprTC::checkGenericMethodConstraints`) carried a pre-check of its own —
// the §9.9 constructor-only reason — which read the type argument's
// DECLARATION (which carries the constructor-only property) WITHOUT reading
// the argument's NULLABILITY. So `Program.Mk<CO?>()` was REFUSED:
//
//   type argument `CO?` does not satisfy the constraint `where T: new()`
//   (§14.2) — `CO?` is a constructor-only record (§9.9), which has no
//   well-defined default value
//
// while the shared authority (`sema::typeSatisfiesNewConstraint`, which the
// TYPE-NAMING site and the TYPE-ALIAS site read) ADMITS the very same
// substitution — the two sites disagreed, and the diagnostic named the
// nullable form while grounding the refusal in the non-nullable form's
// property.
//
// THE FIX. The pre-check applies to the NON-NULLABLE form only
// (src/sema/ExprTypecheck_Calls.cpp): the shared authority then decides the
// nullable form, and it admits it — §14.2: "it is always defaultable, so it
// satisfies the constraint, and `new T()` there is `null`".
//
// This row is the ISSUE's own repro, verbatim. It is RED on the base (the
// base refuses the type argument) and GREEN with the fix.
//
// THE ADMITTING TWINS ARE NOT gtest ROWS: the NON-NULLABLE `Program.Mk<CO>()`
// (which stays refused, on §9.9's ground), `Program.Mk<int?>()`,
// `Program.Mk<R>()` over a defaultable record, the TYPE-NAMING site
// `Holder<CO?>`, and the IMPORTED-module form are green on the base, so they
// pin nothing. They are filed as corpus candidates with their spec sentences
// under the lane's probe directory (`corpus-candidates/`, lane contract §7).
//
// The imported-module form is worth naming here: it is green on the base for
// a REASON THAT IS NOT THIS FIX's — `sema::recordIsConstructorOnly` reads the
// record's own AST, and an IMPORTED record has none, so the §9.9 property is
// not visible across the module boundary and the pre-check cannot fire (the
// seam debt #3301 tracks: "the §2.8.2 wire channel that would carry the
// property is unbuilt"). It is a corpus candidate for that reason too.

#include <string>

#include "support/aot_support.hpp"  // runAot
#include "test_harness.hpp"

using bezel::test::runAot;

namespace {

// The issue's own record: a constructor-only one (§9.9 — its constructor
// carries a contract clause), so the record itself is NOT defaultable.
const char* kCO =
    "public record CO "
    "  public X: int; "
    "  public constructor(x: int) "
    "    requires(x > 0) "
    "    X := x; "
    "  end constructor; "
    "end CO; ";

// The issue's own generic factory: the body CONSTRUCTS its type parameter,
// so `new T()` at `T = CO?` is `null` (§14.2).
const char* kMk =
    "  static method Mk<T>(): string where T: new() "
    "    var v: T := new T(); "
    "    if v = null then return \"null\"; end; "
    "    return \"value\"; "
    "  end Mk; ";

}  // namespace

// =====================================================================
// fix #11429 / §14.2 / §17.11 / §9.9 — the NULLABLE form of a
// constructor-only record satisfies the constraint, and `new T()` there is
// `null`
// =====================================================================

// The issue's own repro, verbatim: `Program.Mk<CO?>()`.
//
// RED without the fix: the base REFUSED the type argument with the §9.9
// reason, naming the nullable form `CO?`.
BEZEL_TEST(where_new_constraint_nullable_constructor_only_11429,
           where_new_admits_nullable_constructor_only_record_spec_14_2_17_11) {
    auto r = runAot(
        std::string("module Main; ") + kCO +
        "public class Program " + kMk +
        "  public static method Main() "
        "    Console.WriteLine(Program.Mk<CO?>()); "
        "  end Main; "
        "end Program; ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, "null\n");
}
