// fix #10156 (spec §14.2 *Interface conformance* rules 1-7, v0.361): a
// BUILT-IN GENERIC type argument (`Array<int>`) is ADMITTED at a BUILT-IN
// interface bound it does not satisfy — silently.
//
// SPEC BASIS (QUOTED, v0.361 — spec §14.2 *Interface conformance*):
//   "For an interface I and a candidate type T, T **conforms to** I exactly
//    when one of the following holds:
//    1. **T is a class** that lists I (or any interface extending I) in its
//        inheritance clause, that inherits from a class which conforms to I,
//        or that conforms **implicitly** — every class conforms to
//        `IDisposable` without listing it ...
//    5. **T is a primitive.** A primitive conforms to the interfaces its
//        standard-library declaration lists ..."
// and the stdlib's own declaration of the candidate (stdlib §4.4):
//   "public class Array<T>: IList<T>, ICollectionLiteralTarget<Array<T>, T>"
// — the interface list of a built-in generic holds the COLLECTION interfaces
// and nothing else. The comparison and equality pair is declared by the
// PRIMITIVES (stdlib §9) and by the stdlib VALUE BUILTINS (stdlib §2.5/§2.6),
// and an enum declares it when it lists it (spec §14.2 rule 4) — by no built-in
// generic.
//
// THE DEFECT. `Resolver::checkOneConstraint`'s type-bound arm keeps #10069's
// deliberate "BUILT-IN BOUND ⇒ defer" rule — "the compiler's own conformance
// tables decide that question" — so a CONCRETE BUILT-IN GENERIC argument
// (`Array<int>`, `Dictionary<int, int>`) was admitted at a SYNTHESIZED
// BUILT-IN interface bound without a question being asked. The generic body
// bounded `where T: IComparable<int>` could then call `T.CompareTo(…)` on an
// `Array<int>`, which has no such member.
//
// MEASURED on the base (r30-c1, 10c393227): `Repo<Array<int>>` at
// `where T: IComparable<int>` compiled with NO diagnostic, and so did the
// generic-method call site. Both sites are pinned here.
//
// ROWS (each RED on the base: the base ADMITS the program):
//   Row 1 — the issue's repro, at the TYPE-NAMING site.
//   Row 2 — the CALL site, the same bound read through a generic method.
//   Row 3 — the OTHER built-in generic, `Dictionary<int, int>`.
//
// ORACLE NOTE. These rows are REJECTION-only: the program is refused at
// compile time, so it never runs — there is no stdout, no exit code and no
// allocation to leak (the neighbouring §14.2 rejection rows, #10069's and
// #8591's, assert the same way). What each row pins is the ONE diagnostic,
// its line:column and its text, and that the program did NOT run: a green
// row here is a row whose program was REJECTED.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAot;

namespace {

// The house §14.2 constraint diagnostic, spelled once.
constexpr const char* kConstraintViolation =
    "does not satisfy the constraint `where T: IComparable<int>` (\xC2\xA7" "14.2)";

}  // namespace

// ---------------------------------------------------------------------------
// Row 1 — the issue's repro at the TYPE-NAMING site: `Repo<Array<int>>` at
// `where T: IComparable<int>`. Before the fix: the program COMPILED.
//
// The diagnostic lands at the naming (line 5, column 15).
// ---------------------------------------------------------------------------
BEZEL_TEST(constraint_builtin_generic_builtin_bound_10156,
           type_naming_site_refuses_a_builtin_generic_argument) {
    auto r = runAot(R"(module M;
public class Repo<T> where T: IComparable<int>
end Repo;
public class Use
  private _r: Repo<Array<int>>?;
end Use;
public class Program
  public static method Main()
    Console.WriteLine("ok");
  end Main;
end Program;
)");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "type argument `Array<int>` "));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, kConstraintViolation));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":5:15: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(
                        r, "does not satisfy the constraint"),
                    1);
}

// ---------------------------------------------------------------------------
// Row 2 — the CALL site: the same bound read through a generic method's own
// `where` clause (§14.5 *Constraints* reads a generic method's `where` clause
// after substitution). Before the fix: the program COMPILED.
//
// The diagnostic lands at the call (line 9, column 14).
// ---------------------------------------------------------------------------
BEZEL_TEST(constraint_builtin_generic_builtin_bound_10156,
           call_site_refuses_a_builtin_generic_argument) {
    auto r = runAot(R"(module M;
public class Helpers
  public static method Repo<T>(): int where T: IComparable<int>
    return 1;
  end Repo;
end Helpers;
public class Program
  public static method Main()
    var a := Helpers.Repo<Array<int>>();
    Console.WriteLine("ok");
  end Main;
end Program;
)");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "type argument `Array<int>` "));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, kConstraintViolation));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":9:14: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(
                        r, "does not satisfy the constraint"),
                    1);
}

// ---------------------------------------------------------------------------
// Row 3 — the OTHER built-in generic, `Dictionary<int, int>` (stdlib §4.8):
// the refusal names the built-in's instantiation whole, so it names
// `Dictionary<int, int>`. Before the
// fix: the program COMPILED.
//
// The diagnostic lands at the naming (line 5, column 15).
// ---------------------------------------------------------------------------
BEZEL_TEST(constraint_builtin_generic_builtin_bound_10156,
           type_naming_site_refuses_a_builtin_dictionary_argument) {
    auto r = runAot(R"(module M;
public class Repo<T> where T: IComparable<int>
end Repo;
public class Use
  private _r: Repo<Dictionary<int, int>>?;
end Use;
public class Program
  public static method Main()
    Console.WriteLine("ok");
  end Main;
end Program;
)");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "type argument `Dictionary<int, int>` "));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, kConstraintViolation));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":5:15: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(
                        r, "does not satisfy the constraint"),
                    1);
}
