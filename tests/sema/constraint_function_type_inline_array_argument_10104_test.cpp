// fix #10104 (spec §14.2 *Interface conformance* rules 1-7, v0.361): a type
// argument that is neither a Named type nor a user-declared one — a FUNCTION
// TYPE or an INLINE ARRAY — satisfied a USER type bound (`where T: IEntity<K>`)
// that neither of them implements.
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
// THE DEFECT. `Resolver::checkOneConstraint`'s type-bound arm refused a
// PRIMITIVE argument against a user bound (`string`, `int` — the issue's
// twins) and a BUILT-IN GENERIC argument (#10069), but DEFERRED every
// argument whose `TypeRef::kind` is not `Named`. A FUNCTION TYPE and an
// INLINE ARRAY are neither: they have no user declaration at all — the
// compiler knows their shapes intrinsically — so they list no user interface in
// any inheritance clause and extend none (rules 1-4, 7), are not primitives
// (rule 5) and are not type parameters (rule 6). The naming was ADMITTED
// silently.
//
// ROWS (each RED on the base: the base ADMITS the program; ONE diagnostic,
// naming the naming site):
//   Row 1 — the issue's own repro, a FUNCTION TYPE in a FIELD.
//   Row 2 — the issue's own repro, an INLINE ARRAY in a FIELD.
//   Row 3 — the function-type naming in a LOCAL.
//   Row 4 — the function-type naming in a PARAMETER.
//   Row 5 — the inline-array naming in a RETURN TYPE.
//   Row 6 — the function-type naming in a `new` EXPRESSION.
//   Row 7 — the function-type naming with a `ref` PARAMETER MODIFIER, pinning
//           the diagnostic's spelling of a function type (§27.1).
// The admitting twins (a user class that implements the bound, a function type
// and an inline array at an UNBOUNDED parameter) are green on the base and live
// in the conformance corpus (lane scratch:
// /var/tmp/bezel-scratch/r44-m88-10104/probes/corpus-candidates/).
//
// ORACLE NOTE. These rows are REJECTION-only: the program is refused at
// compile time, so it never runs — there is no stdout, no exit code and no
// allocation to leak (the neighbouring §14.2 rejection rows, #10069's, #10065's
// and #10081's, assert the same way). What each row pins is the ONE
// diagnostic, its line:column and its text, and that the program did NOT run:
// a green row here is a row whose program was REJECTED.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAot;

namespace {

// The issue's literal repro, verbatim: the user interface `IEntity<K>`, the
// generic `Repo<K, T> where T: IEntity<K>`, and the naming `Repo<int,
// (int) -> int>` / `Repo<int, [2]int>` — the function type and the inline
// array, neither of which implements any user interface.
const std::string kPrelude =
    "module M;\n"
    "public interface IEntity<K>\n"
    "  readonly property Id: K;\n"
    "end IEntity;\n"
    "public class Repo<K, T> where T: IEntity<K>\n"
    "end Repo;\n";

const std::string kMain =
    "public class Program\n"
    "  public static method Main()\n"
    "    Console.WriteLine(\"ok\");\n"
    "  end Main;\n"
    "end Program;\n";

// The ONE diagnostic the refusal reports, at the naming site — the function
// type spelled as its §27.1 form.
const char* kFnRefusal =
    "type argument `(int) -> int` does not satisfy the constraint "
    "`where T: IEntity<int>` (\xC2\xA7" "14.2)";

// The same refusal for the inline array, spelled as its §15.1 form.
const char* kArrRefusal =
    "type argument `[2]int` does not satisfy the constraint "
    "`where T: IEntity<int>` (\xC2\xA7" "14.2)";

}  // namespace

// Row 1 — the issue's repro verbatim: the FUNCTION TYPE naming in a FIELD. The
// diagnostic lands at the naming (line 8, column 15).
BEZEL_TEST(constraint_function_type_inline_array_argument_10104,
           function_type_argument_refused_in_field) {
    auto r = runAot(kPrelude +
        "public class Use\n"
        "  private _r: Repo<int, (int) -> int>?;\n"
        "end Use;\n" + kMain);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, kFnRefusal));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":8:15: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(
                        r, "does not satisfy the constraint"),
                    1);
}

// Row 2 — the issue's other shape: the INLINE ARRAY naming in a FIELD (line
// 8, column 15).
BEZEL_TEST(constraint_function_type_inline_array_argument_10104,
           inline_array_argument_refused_in_field) {
    auto r = runAot(kPrelude +
        "public class Use\n"
        "  private _s: Repo<int, [2]int>?;\n"
        "end Use;\n" + kMain);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, kArrRefusal));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":8:15: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(
                        r, "does not satisfy the constraint"),
                    1);
}

// Row 3 — the same function-type naming in a LOCAL's type annotation (line 9,
// column 12).
BEZEL_TEST(constraint_function_type_inline_array_argument_10104,
           function_type_argument_refused_in_local) {
    auto r = runAot(kPrelude +
        "public class Use\n"
        "  public static method Run()\n"
        "    var r: Repo<int, (int) -> int>? := null;\n"
        "  end Run;\n"
        "end Use;\n" + kMain);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, kFnRefusal));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":9:12: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(
                        r, "does not satisfy the constraint"),
                    1);
}

// Row 4 — the same function-type naming in a PARAMETER's type (line 8,
// column 31).
BEZEL_TEST(constraint_function_type_inline_array_argument_10104,
           function_type_argument_refused_in_parameter) {
    auto r = runAot(kPrelude +
        "public class Use\n"
        "  public static method Run(r: Repo<int, (int) -> int>?)\n"
        "  end Run;\n"
        "end Use;\n" + kMain);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, kFnRefusal));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":8:31: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(
                        r, "does not satisfy the constraint"),
                    1);
}

// Row 5 — the inline-array naming in a RETURN TYPE (line 8, column 24).
BEZEL_TEST(constraint_function_type_inline_array_argument_10104,
           inline_array_argument_refused_in_return_type) {
    auto r = runAot(kPrelude +
        "public class Use\n"
        "  public method Run(): Repo<int, [2]int>?\n"
        "    return null;\n"
        "  end Run;\n"
        "end Use;\n" + kMain);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, kArrRefusal));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":8:24: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(
                        r, "does not satisfy the constraint"),
                    1);
}

// Row 6 — the function-type naming in a `new` EXPRESSION (line 9, column 18):
// the construction site is an instantiation site too (§14.1).
BEZEL_TEST(constraint_function_type_inline_array_argument_10104,
           function_type_argument_refused_in_new_expression) {
    auto r = runAot(kPrelude +
        "public class Program\n"
        "  public static method Main()\n"
        "    var r := new Repo<int, (int) -> int>();\n"
        "    Console.WriteLine(\"ok\");\n"
        "  end Main;\n"
        "end Program;\n");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, kFnRefusal));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":9:18: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(
                        r, "does not satisfy the constraint"),
                    1);
}

// Row 7 — the function-type naming with a `ref` PARAMETER MODIFIER (line 8,
// column 15): the refusal is the same, and the diagnostic spells the function
// type in its §27.1 form, modifier included.
BEZEL_TEST(constraint_function_type_inline_array_argument_10104,
           function_type_argument_modifier_spelling_refused_in_field) {
    auto r = runAot(kPrelude +
        "public class Use\n"
        "  private _r: Repo<int, (ref int) -> int>?;\n"
        "end Use;\n" + kMain);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "type argument `(ref int) -> int` does not satisfy the constraint "
           "`where T: IEntity<int>` (\xC2\xA7" "14.2)"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":8:15: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(
                        r, "does not satisfy the constraint"),
                    1);
}
