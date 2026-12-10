// fix #10107 (spec §14.2 *Constraints* — the bounds table's "Non-nullable
// types conforming to `IFoo`" row and the "implies non-null T" rule, v0.361):
// a CONCRETE NULLABLE type argument (`C<int?>`, `C<string?>`) is ADMITTED at
// a stdlib `where T: IComparable<T>` bound, while the OPEN spelling `C<B?>`
// is refused.
//
// SPEC BASIS (QUOTED, v0.361 — spec §14.2, the "Type-parameter bounds" table):
//   "where T: IFoo" | "Non-nullable types conforming to `IFoo`: classes
//    implementing it, records and enums implementing it, interfaces extending
//    it, and primitives conforming through their standard-library
//    declarations or the compiler-provided conformances of §11.8 (clause 5
//    below). See "Interface conformance" below."
//   "where T: notnull" | "Non-nullable types only (value or reference). A
//    nullable type, value or reference, is excluded."
// and §7.1 (v0.361): "a nullable type is a distinct type from its
// non-nullable form" — so `int?` is not `int`, and conforms to nothing `int`
// conforms to.
// and §14.2 *A type parameter as the type argument* case 2 (v0.361): "`C<W?>`
// fails `notnull`, `class`, `value` and EVERY TYPE BOUND".
//
// THE DEFECT. `Resolver::checkOneConstraint`'s type-bound arm states the
// rule in its own header comment — "§14.2: a type-bound (class or
// interface). Implies non-null T — a nullable argument never satisfies it" —
// but the CHECK sat at the BOTTOM of the arm, in the named-argument leg
// only, after every leg that RETURNS EARLIER. The PRIMITIVE leg (the stdlib
// `IComparable<T>` / `IEquatable<T>` family, §14.2 rule 5) returns before
// it, so `int?` / `string?` were admitted.
//
// MEASURED on the base (r30-c1, 10c393227): `C<Plain>` was refused and
// `C<int?>` / `C<string?>` were ADMITTED (one diagnostic, at `Plain`). The
// generic METHOD call site had the same gap (`Helpers.Cmp<int?>()` at a
// stdlib `where T: IComparable<T>` bound was ADMITTED), so both sites are
// pinned here.
//
// ROWS (each RED on the base: the base ADMITS the program):
//   Row 1 — the issue's repro, at the TYPE-NAMING site.
//   Row 2 — the CALL site, the same bound read through a generic method.
//   Row 3 — the sibling stdlib bound `where T: IEquatable<T>`.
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
    "does not satisfy the constraint `where T: IComparable<T>` (\xC2\xA7" "14.2)";

}  // namespace

// ---------------------------------------------------------------------------
// Row 1 — the issue's repro at the TYPE-NAMING site: `C<int?>` and
// `C<string?>` at a stdlib `where T: IComparable<T>` bound. Before the fix:
// the program COMPILED (the `Plain` naming alone was diagnosed).
//
// The diagnostic lands at the naming (lines 9 and 10, column 12).
// ---------------------------------------------------------------------------
BEZEL_TEST(constraint_type_bound_nullable_arg_10107,
           type_naming_site_refuses_a_nullable_concrete_argument) {
    auto r = runAot(R"(module M;
public class C<T> where T: IComparable<T>
end C;
public class Plain()
end Plain;
public class Program
  public static method Main()
    var a: C<Plain>? := null;
    var b: C<int?>? := null;
    var c: C<string?>? := null;
    Console.WriteLine("ok");
  end Main;
end Program;
)");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "type argument `int?` "));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "type argument `string?` "));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, kConstraintViolation));
    // The nullable argument is named at its own naming site.
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":9:12: "));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":10:12: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(
                        r, "does not satisfy the constraint"),
                    3);
}

// ---------------------------------------------------------------------------
// Row 2 — the CALL site: the same bound read through a generic method's own
// `where` clause (§14.5 *Constraints* reads a generic method's `where` clause
// after substitution). Before the fix: the program COMPILED.
//
// The diagnostic lands at the call (lines 9 and 10, column 14).
// ---------------------------------------------------------------------------
BEZEL_TEST(constraint_type_bound_nullable_arg_10107,
           call_site_refuses_a_nullable_concrete_argument) {
    auto r = runAot(R"(module M;
public class Helpers
  public static method Cmp<T>(): int where T: IComparable<T>
    return 1;
  end Cmp;
end Helpers;
public class Program
  public static method Main()
    var a := Helpers.Cmp<int?>();
    var b := Helpers.Cmp<string?>();
    Console.WriteLine("ok");
  end Main;
end Program;
)");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "type argument `int?` "));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "type argument `string?` "));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, kConstraintViolation));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":9:14: "));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":10:14: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(
                        r, "does not satisfy the constraint"),
                    2);
}

// ---------------------------------------------------------------------------
// Row 3 — the SIBLING stdlib bound `where T: IEquatable<T>` (stdlib §2.9),
// the other half of the comparable family. Before the fix: the program
// COMPILED.
//
// The diagnostic lands at the call (line 9, column 14).
// ---------------------------------------------------------------------------
BEZEL_TEST(constraint_type_bound_nullable_arg_10107,
           call_site_refuses_a_nullable_argument_at_the_iequatable_bound) {
    auto r = runAot(R"(module M;
public class Helpers
  public static method Eq<T>(): int where T: IEquatable<T>
    return 1;
  end Eq;
end Helpers;
public class Program
  public static method Main()
    var a := Helpers.Eq<int?>();
    Console.WriteLine("ok");
  end Main;
end Program;
)");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "type argument `int?` does not satisfy the constraint `where T: "
           "IEquatable<T>` (\xC2\xA7" "14.2)"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":9:14: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(
                        r, "does not satisfy the constraint"),
                    1);
}
