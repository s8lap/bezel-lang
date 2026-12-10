// fix #10149 (spec §14.2 *Interface conformance*, v0.361): a generic METHOD
// call with an explicit FUNCTION TYPE or INLINE ARRAY type argument against
// a USER type bound was ADMITTED (silent acceptance).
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
// THE DEFECT. The NAMING site (`Resolver::checkOneConstraint`,
// src/sema/TypeResolution_Checks.cpp) refuses a FUNCTION TYPE and an INLINE
// ARRAY as the type argument of a TYPE bound — #10104 at a USER bound, #10140
// at a BUILT-IN / STDLIB bound, #10139 for the UNIT type — because §14.2's
// rules 1-7 all read the CANDIDATE's own declaration, and these three shapes
// have none: the compiler knows their shapes intrinsically (§27.1, §15.1,
// §4.7), so they list no interface in any inheritance clause and extend none,
// and none of them is a primitive (rule 5) nor a type parameter (rule 6).
//
// The CALL site — a generic method call with an EXPLICIT type argument — never
// asked. `ExprTC::typeCall`'s method-generic constraint check
// (src/sema/ExprTypecheck_Calls.cpp) refused a BUILT-IN GENERIC argument at a
// USER bound (#10125) and then DEFERRED every declaration-less argument, so
// `Util.Pick<(int) -> int>(1)` against `where T: IEntity` was ADMITTED
// silently: bezelc -c: rc=0, no diagnostic (MEASURED on r30-c1 @ 4e2ff9c5b).
//
// ROWS (each RED on the base: the base ADMITS the program; ONE diagnostic,
// naming the call site):
//   Row 1 — the issue's own repro, a FUNCTION TYPE at `where T: IEntity`.
//   Row 2 — the issue's other shape, an INLINE ARRAY at the same bound.
//   Row 3 — the UNIT type, the third shape of the same arm (#10139's).
//   Row 4 — a FUNCTION TYPE at the BUILT-IN bound `where T: IComparable<int>`.
//   Row 5 — an INLINE ARRAY at the declaration-less STDLIB interface bound
//            `where T: IEnumerable<int>`.
// The admitting twins (a built-in generic at a built-in bound, a primitive at a
// built-in bound, a function type at a `class` bound, an inline array at a
// `value` bound) are green on the base and live in the conformance corpus
// (lane scratch:
// /var/tmp/bezel-scratch/r44-m135-10140/probes/corpus-candidates/).
//
// ORACLE NOTE. These rows are REJECTION-only: the program is refused at
// compile time, so it never runs — there is no stdout, no exit code and no
// allocation to leak (the neighbouring §14.2 rejection rows, #10069's, #10104's,
// #10139's and #10140's, assert the same way). What each row pins is the ONE
// diagnostic, its line:column and its text, and that the program did NOT run:
// a green row here is a row whose program was REJECTED.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAot;

namespace {

// The issue's literal repro, verbatim: a generic method `Pick<T>` bounded by
// the USER interface `IEntity`, called with an EXPLICIT type argument. The
// call is on line 12, at column 23.
const std::string kPrelude =
    "module M;\n"
    "public interface IEntity\n"
    "  readonly property Id: int;\n"
    "end IEntity;\n"
    "public class Util\n"
    "  public static method Pick<T>(x: int): int where T: %s\n"
    "    return x;\n"
    "  end Pick;\n"
    "end Util;\n"
    "public class Program\n"
    "  public static method Main()\n"
    "    Console.WriteLine(Util.Pick<%s>(1));\n"
    "  end Main;\n"
    "end Program;\n";

// The call site, with the bound and the explicit type argument filled in.
std::string program(const char* bound, const char* typeArg) {
    std::string src = kPrelude;
    const std::string b = bound;
    const std::string a = typeArg;
    const std::size_t bpos = src.find("%s");
    src.replace(bpos, 2, b);
    const std::size_t apos = src.find("%s");
    src.replace(apos, 2, a);
    return src;
}

}  // namespace

// Row 1 — the issue's repro verbatim: a FUNCTION TYPE at the USER type bound
// `where T: IEntity`. The diagnostic lands at the call (line 12, column 23).
BEZEL_TEST(constraint_call_explicit_type_arg_shape_10149,
           function_type_argument_refused_at_user_type_bound) {
    auto r = runAot(program("IEntity", "(int) -> int"));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "type argument `(int) -> int` does not satisfy the constraint "
           "`where T: IEntity` (\xC2\xA7" "14.2)"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":12:23: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(
                        r, "does not satisfy the constraint"),
                    1);
}

// Row 2 — the issue's other shape: an INLINE ARRAY at the same bound (line 12,
// column 23).
BEZEL_TEST(constraint_call_explicit_type_arg_shape_10149,
           inline_array_argument_refused_at_user_type_bound) {
    auto r = runAot(program("IEntity", "[2]int"));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "type argument `[2]int` does not satisfy the constraint "
           "`where T: IEntity` (\xC2\xA7" "14.2)"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":12:23: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(
                        r, "does not satisfy the constraint"),
                    1);
}

// Row 3 — the UNIT type, the third shape of the same §14.2 sentence (#10139
// refused it at the NAMING site; the call site did not).
BEZEL_TEST(constraint_call_explicit_type_arg_shape_10149,
           unit_type_argument_refused_at_user_type_bound) {
    auto r = runAot(program("IEntity", "()"));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "type argument `unit` does not satisfy the constraint "
           "`where T: IEntity` (\xC2\xA7" "14.2)"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":12:23: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(
                        r, "does not satisfy the constraint"),
                    1);
}

// Row 4 — a FUNCTION TYPE at the BUILT-IN bound `where T: IComparable<int>`
// (line 12, column 23): a function type is not comparable. The naming site's
// twin of this shape is #10140's row 1.
BEZEL_TEST(constraint_call_explicit_type_arg_shape_10149,
           function_type_argument_refused_at_builtin_bound) {
    auto r = runAot(program("IComparable<int>", "(int) -> int"));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "type argument `(int) -> int` does not satisfy the constraint "
           "`where T: IComparable<int>` (\xC2\xA7" "14.2)"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":12:23: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(
                        r, "does not satisfy the constraint"),
                    1);
}

// Row 5 — an INLINE ARRAY at the declaration-less STDLIB interface bound
// `where T: IEnumerable<int>` (line 12, column 23): an inline array is not a
// sequence. The naming site's twin of this shape is #10140's row 4.
BEZEL_TEST(constraint_call_explicit_type_arg_shape_10149,
           inline_array_argument_refused_at_stdlib_interface_bound) {
    auto r = runAot(program("IEnumerable<int>", "[2]int"));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "type argument `[2]int` does not satisfy the constraint "
           "`where T: IEnumerable<int>` (\xC2\xA7" "14.2)"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":12:23: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(
                        r, "does not satisfy the constraint"),
                    1);
}
