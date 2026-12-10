// fix #10140 (spec §14.2 *Interface conformance* rules 1-7, v0.361): a
// FUNCTION TYPE or an INLINE ARRAY as the type argument for a BUILT-IN /
// STDLIB interface bound (`where T: IComparable<int>`, `where T:
// IEnumerable<int>`, `where T: Exception`) satisfied a bound that neither of
// them conforms to.
//
// SPEC BASIS (QUOTED, v0.361 — spec §14.2 *Interface conformance*).
//   "For an interface I and a candidate type T, T **conforms to** I exactly
//    when one of the following holds:
//    1. **T is a class** that lists I (or any interface extending I) in its
//        inheritance clause ...
//    2. **T is a record** that lists I (or any interface extending I) in its
//        inheritance clause ...
//    3. **T is an interface** that has I in its extension chain ...
//    4. **T is an enum** that lists I (or any interface extending I) in its
//        inheritance clause ...
//    5. **T is a primitive.** A primitive conforms to the interfaces its
//        standard-library declaration lists ...
//    6. **T is a type parameter** whose constraints guarantee conformance to I ...
//    7. **T is a choice** ([§35](#sec-choices)) that lists I (or any interface
//        extending I) in its inheritance clause ..."
//   and "where T: IFoo admits exactly the substitutions for which T conforms to
//   IFoo per the rule above."
//
// THE DEFECT. #10104 refused a FUNCTION TYPE and an INLINE ARRAY as the type
// argument for a USER type bound, but the arm KEPT the built-in-BOUND
// deferral ("the compiler's own conformance tables decide that question",
// #10069's deliberate deferral). That deferral is right for a BUILT-IN
// ARGUMENT (`Array<int>` conforms to `IEnumerable<int>` by its stdlib
// declaration) and for a PRIMITIVE argument (the §11.8 static-abstraction
// table decides it), but a function type and an inline array are in NO table:
// §14.2's rules 1-7 read the CANDIDATE's own declaration, and a function type
// and an inline array have none — the compiler knows their shapes
// intrinsically (§27.1, §15.1) — so they list no interface in any inheritance
// clause, extend none, are not primitives and are not type parameters. They
// conform to no interface at all, built-in or user.
//
// ROWS (each RED on the base: the base ADMITS the program; ONE diagnostic,
// naming the naming site):
//   Row 1 — the issue's own repro, a FUNCTION TYPE at `where T:
//            IComparable<int>`.
//   Row 2 — the issue's other shape, an INLINE ARRAY at the same bound.
//   Row 3 — a FUNCTION TYPE at `where T: IEnumerable<int>`.
//   Row 4 — an INLINE ARRAY at the same bound.
//   Row 5 — a FUNCTION TYPE at the STDLIB CLASS bound `where T: Exception`.
//   Row 6 — an INLINE ARRAY at the same bound.
// The admitting twins (a built-in generic at a built-in bound, a function type
// at a `class` bound, an inline array at a `value` bound) are green on the
// base and live in the conformance corpus (lane scratch:
// /var/tmp/bezel-scratch/r44-m94-10139/probes/corpus-candidates/).
//
// ORACLE NOTE. These rows are REJECTION-only: the program is refused at
// compile time, so it never runs — there is no stdout, no exit code and no
// allocation to leak (the neighbouring §14.2 rejection rows, #10069's, #10104's
// and #10139's, assert the same way). What each row pins is the ONE
// diagnostic, its line:column and its text, and that the program did NOT run:
// a green row here is a row whose program was REJECTED.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAot;

namespace {

// The issue's literal repro, verbatim: the generic `Repo<T>` bounded by the
// BUILT-IN interface `IComparable<int>`, and the naming `Repo<(int) -> int>`
// and `Repo<[2]int>` — the function type and the inline array, neither of
// which conforms to any interface.
const std::string kComparablePrelude =
    "module M;\n"
    "public class Repo<T> where T: IComparable<int>\n"
    "end Repo;\n";

// The BUILT-IN iteration interface bound: `IEnumerable<int>` carries no
// synthesized declaration, so the arm's built-in-BOUND deferral applied
// before the argument was read at all.
const std::string kEnumerablePrelude =
    "module M;\n"
    "public class Repo<T> where T: IEnumerable<int>\n"
    "end Repo;\n";

// The STDLIB CLASS bound: `where T: Exception` admits the exception hierarchy
// and nothing else — a function type is not a class.
const std::string kExceptionPrelude =
    "module M;\n"
    "public class Repo<T> where T: Exception\n"
    "end Repo;\n";

const std::string kMain =
    "public class Program\n"
    "  public static method Main()\n"
    "    Console.WriteLine(\"ok\");\n"
    "  end Main;\n"
    "end Program;\n";

}  // namespace

// Row 1 — the issue's repro verbatim: a FUNCTION TYPE at the BUILT-IN
// interface bound `where T: IComparable<int>`. The diagnostic lands at the
// naming (line 5, column 15).
BEZEL_TEST(constraint_builtin_bound_function_type_inline_array_10140,
           function_type_argument_refused_at_builtin_interface_bound) {
    auto r = runAot(kComparablePrelude +
        "public class Use\n"
        "  private _r: Repo<(int) -> int>?;\n"
        "end Use;\n" + kMain);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "type argument `(int) -> int` does not satisfy the constraint "
           "`where T: IComparable<int>` (\xC2\xA7" "14.2)"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":5:15: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(
                        r, "does not satisfy the constraint"),
                    1);
}

// Row 2 — the issue's other shape: an INLINE ARRAY at the same bound (line 5,
// column 15).
BEZEL_TEST(constraint_builtin_bound_function_type_inline_array_10140,
           inline_array_argument_refused_at_builtin_interface_bound) {
    auto r = runAot(kComparablePrelude +
        "public class Use\n"
        "  private _s: Repo<[2]int>?;\n"
        "end Use;\n" + kMain);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "type argument `[2]int` does not satisfy the constraint "
           "`where T: IComparable<int>` (\xC2\xA7" "14.2)"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":5:15: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(
                        r, "does not satisfy the constraint"),
                    1);
}

// Row 3 — a FUNCTION TYPE at the BUILT-IN iteration bound `where T:
// IEnumerable<int>` (line 5, column 15): a function type is not enumerable.
BEZEL_TEST(constraint_builtin_bound_function_type_inline_array_10140,
           function_type_argument_refused_at_builtin_iteration_bound) {
    auto r = runAot(kEnumerablePrelude +
        "public class Use\n"
        "  private _r: Repo<(int) -> int>?;\n"
        "end Use;\n" + kMain);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "type argument `(int) -> int` does not satisfy the constraint "
           "`where T: IEnumerable<int>` (\xC2\xA7" "14.2)"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":5:15: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(
                        r, "does not satisfy the constraint"),
                    1);
}

// Row 4 — an INLINE ARRAY at the same bound (line 5, column 15): an inline
// array is not a sequence either.
BEZEL_TEST(constraint_builtin_bound_function_type_inline_array_10140,
           inline_array_argument_refused_at_builtin_iteration_bound) {
    auto r = runAot(kEnumerablePrelude +
        "public class Use\n"
        "  private _s: Repo<[2]int>?;\n"
        "end Use;\n" + kMain);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "type argument `[2]int` does not satisfy the constraint "
           "`where T: IEnumerable<int>` (\xC2\xA7" "14.2)"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":5:15: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(
                        r, "does not satisfy the constraint"),
                    1);
}

// Row 5 — a FUNCTION TYPE at the STDLIB CLASS bound `where T: Exception`
// (line 5, column 15): a function type is not an exception, and not a class
// at all (§8.1).
BEZEL_TEST(constraint_builtin_bound_function_type_inline_array_10140,
           function_type_argument_refused_at_stdlib_class_bound) {
    auto r = runAot(kExceptionPrelude +
        "public class Use\n"
        "  private _r: Repo<(int) -> int>?;\n"
        "end Use;\n" + kMain);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "type argument `(int) -> int` does not satisfy the constraint "
           "`where T: Exception` (\xC2\xA7" "14.2)"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":5:15: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(
                        r, "does not satisfy the constraint"),
                    1);
}

// Row 6 — an INLINE ARRAY at the same bound (line 5, column 15).
BEZEL_TEST(constraint_builtin_bound_function_type_inline_array_10140,
           inline_array_argument_refused_at_stdlib_class_bound) {
    auto r = runAot(kExceptionPrelude +
        "public class Use\n"
        "  private _s: Repo<[2]int>?;\n"
        "end Use;\n" + kMain);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "type argument `[2]int` does not satisfy the constraint "
           "`where T: Exception` (\xC2\xA7" "14.2)"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":5:15: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(
                        r, "does not satisfy the constraint"),
                    1);
}
