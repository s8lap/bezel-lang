// Sema — §14.2 case 2 / §14.1 / §14.5 phase 1: a NULLABLE type argument at a
// DECLARATION-LESS BUILT-IN interface bound (`IDisposable`, `IList<int>`,
// `IEnumerable<int>`, …) is REFUSED, exactly as it is at a USER interface
// bound.
//
// THE RULE.
//
// §14.2 (v0.361), *Type bounds*: "A type-bound constraint — naming a class
// or interface — implies non-null T. A nullable type `MyClass?` or `IFoo?` is
// distinct from its non-nullable form (§7.1) and a `null` value satisfies no
// interface contract, so a class or interface bound admits only non-nullable
// substitutions, as `where T: class` does; inside the generic body, T is
// non-nullable and `T?` is its nullable companion."
//
// §14.2 (v0.361), case 2 (*A type parameter as the type argument*): "`C<W?>`
// fails `notnull`, `class`, `value` and EVERY TYPE BOUND" — so the rule
// reaches a BUILT-IN interface bound as well as a user one.
//
// §14.1 (v0.361), *Instantiation and its site*: "Wherever a rule of this
// specification fires at the instantiation site ... it fires at every such
// site" — and the type NAMING site (`Resolver::checkOneConstraint`, src/sema/
// TypeResolution_Checks.cpp) already refuses a nullable argument at ANY type
// bound, so the type-argument CALL site must refuse it too.
//
// THE DEFECT (fix #10500, MEASURED on the base `r30-c1` @ `0170a3717`).
// `ExprTC::checkGenericMethodConstraints` (src/sema/ExprTypecheck_Calls.cpp)
// has an arm for the §14.2 *type-parameter bound* (`where T: U` — the bound
// names ANOTHER type parameter), guarded by "the bound carries no declaration
// of its own". A DECLARATION-LESS BUILT-IN interface bound carries no
// declaration either, so that arm was entered for it — and the arm's own
// `continue` then SKIPPED the §14.2 case-2 nullable check that sits below it
// (the check that refuses a nullable argument at a USER interface bound).
//
// So the nullable argument was ADMITTED at every declaration-less built-in
// interface bound:
//
//   H.F<Res?>(r)          where T: IDisposable      COMPILED, printed 1, 0
//   H.F<Array<int>?>(a)   where T: IList<int>        COMPILED, printed 1, 0
//   H.F<Array<int>?>(a)   where T: IEnumerable<int>  COMPILED, printed 1, 0
//   H.F(r)  (r: Res?)     where T: IDisposable      COMPILED, printed 1, 0
//
// while the SAME argument at a USER interface bound was REFUSED, and the type
// NAMING site refused the same argument at the same bound. §14.1 requires the
// two sites to agree.
//
// THE FIX. The type-parameter-bound arm applies ONLY to a bound that names a
// type parameter, so a declaration-less built-in interface bound falls through
// to the SAME §14.2 case-2 check a user interface bound takes — the same
// predicate and the same diagnostic. The built-in interface family is named
// by the compiler's own table (`common::isBuiltinInterfaceHead`, the predicate
// behind the shared `candidateConformsToDeclLessBuiltinIface`), so the two
// sites cannot drift.
//
// ORACLE. These rows are REJECTION-only: the program is refused at compile
// time, so it never runs — there is no stdout, no exit code and no
// allocation to leak (the neighbouring §14.2 rejection rows, #10107's and
// #10449's, assert the same way). What each row pins is the ONE diagnostic,
// its line:column and its text, and that the program did NOT run.
//
// Cite: spec §14.2 case 2, §14.1, §14.5 phase 1, §7.1, v0.361.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAot;

namespace {

// The house §14.2 constraint diagnostic, spelled once.
constexpr const char* kConstraintViolation =
    "does not satisfy the constraint `where T: IDisposable` (\xC2\xA7" "14.2)";

}  // namespace

// ---------------------------------------------------------------------------
// Row 1 — THE ISSUE'S OWN REPRO, verbatim: a NULLABLE CLASS at the
// declaration-less built-in DISPOSAL bound `where T: IDisposable`.
//
// The diagnostic lands at the call (line 13, column 23).
//
// Before the fix the program COMPILED and printed `1`, `0` — the nullable
// argument was admitted, and the callee, specialised at the non-nullable
// `Res`, was handed the null.
// ---------------------------------------------------------------------------
BEZEL_TEST(constraint_decl_less_builtin_iface_nullable_arg_10500,
           the_issue_repro_is_refused_at_the_decl_less_disposal_bound) {
    auto r = runAot(R"(module M;
public class Res
  public constructor() end constructor;
end Res;
public class H
  public static method F<T>(x: T): int where T: IDisposable
    if x <> null then return 1; end if;
    return 0;
  end F;
end H;
public class Program
  public static method Run(r: Res?)
    Console.WriteLine(H.F<Res?>(r));
  end Run;
  public static method Main() Run(new Res()); Run(null); end Main;
end Program;
)");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "type argument `Res?` "));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, kConstraintViolation));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":13:23: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(
                        r, "does not satisfy the constraint"),
                    1);
}

// ---------------------------------------------------------------------------
// Row 2 — the ARRAY argument, at the two declaration-less built-in COLLECTION
// bounds: `where T: IList<int>` (stdlib §4.1) and `where T: IEnumerable<int>`
// (stdlib §4.1).
//
// The diagnostics land at the two calls (lines 14 and 15).
//
// Before the fix the program COMPILED and printed `1`, `0` at each call —
// and the reviewer's own measurement is sharper: `x[0]` on the null array
// ABORTS with IndexOutOfRangeException (rc 70).
// ---------------------------------------------------------------------------
BEZEL_TEST(constraint_decl_less_builtin_iface_nullable_arg_10500,
           a_nullable_array_is_refused_at_a_decl_less_collection_bound) {
    auto r = runAot(R"(module M;
public class H
  public static method F<T>(x: T): int where T: IList<int>
    if x <> null then return 1; end if;
    return 0;
  end F;
  public static method G<T>(x: T): int where T: IEnumerable<int>
    if x <> null then return 1; end if;
    return 0;
  end G;
end H;
public class Program
  public static method Run(a: Array<int>?)
    Console.WriteLine(H.F<Array<int>?>(a));
    Console.WriteLine(H.G<Array<int>?>(a));
  end Run;
  public static method Main() Run([1, 2, 3]); Run(null); end Main;
end Program;
)");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "type argument `Array<int>?` "));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "does not satisfy the constraint `where T: IList<int>` "
           "(\xC2\xA7" "14.2)"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "does not satisfy the constraint `where T: IEnumerable<int>` "
           "(\xC2\xA7" "14.2)"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":14:23: "));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":15:23: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(
                        r, "does not satisfy the constraint"),
                    2);
}

// ---------------------------------------------------------------------------
// Row 3 — the INFERRED spelling: §14.5 phase 1 binds a bare type parameter X
// to the ARGUMENT'S STATIC TYPE, and an inferred type argument is a type
// argument like any other, so §14.2's rule reaches it.
//
// The argument is a PARAMETER, so nothing narrows it: its static type is
// `Res?`, and the bound check runs on the inferred substitution — exactly as
// for a written type-argument list.
//
// The diagnostic lands at the call (line 13, column 23).
//
// Before the fix the program COMPILED and printed `1`, `0`.
// ---------------------------------------------------------------------------
BEZEL_TEST(constraint_decl_less_builtin_iface_nullable_arg_10500,
           an_inferred_nullable_argument_is_refused_at_a_builtin_bound) {
    auto r = runAot(R"(module M;
public class Res
  public constructor() end constructor;
end Res;
public class H
  public static method F<T>(x: T): int where T: IDisposable
    if x <> null then return 1; end if;
    return 0;
  end F;
end H;
public class Program
  public static method Run(r: Res?)
    Console.WriteLine(H.F(r));
  end Run;
  public static method Main() Run(new Res()); Run(null); end Main;
end Program;
)");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "type argument `Res?` "));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, kConstraintViolation));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":13:23: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(
                        r, "does not satisfy the constraint"),
                    1);
}

// ---------------------------------------------------------------------------
// Row 4 — the GENERIC CLASS shape: the bound is declared on the class's own
// type parameter, and the call is a static member of that generic class, so
// the call site reads the bound under the receiver's class instantiation
// (§14.1 *Instantiation and its site*).
//
// The diagnostic lands at the call (line 12, column 23).
//
// Before the fix the program COMPILED and printed `1`, `1`.
// ---------------------------------------------------------------------------
BEZEL_TEST(constraint_decl_less_builtin_iface_nullable_arg_10500,
           a_generic_class_member_call_refuses_the_nullable_argument) {
    auto r = runAot(R"(module M;
public class Res
  public constructor() end constructor;
end Res;
public class Box<K> where K: IDisposable
  public static method F<T>(x: T): int where T: IDisposable
    return 1;
  end F;
end Box;
public class Program
  public static method Run(r: Res?)
    Console.WriteLine(Box<Res>.F<Res?>(r));
  end Run;
  public static method Main() Run(new Res()); Run(null); end Main;
end Program;
)");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "type argument `Res?` "));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, kConstraintViolation));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":12:23: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(
                        r, "does not satisfy the constraint"),
                    1);
}
