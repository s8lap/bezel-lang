// fix #10069 (spec §14.2 *Interface conformance* and *Interface conformance*
// rules 1-7, v0.361): a naming whose type argument is a BUILT-IN GENERIC
// (`Repo<int, Array<int>>`) satisfied a USER type bound (`where T: IEntity<K>`)
// that the built-in implements nowhere.
//
// SPEC BASIS (QUOTED, v0.361 — spec §14.2 *Interface conformance*).
//   "For an interface I and a candidate type T, T **conforms to** I exactly
//    when one of the following holds:
//    1. **T is a class** that lists I (or any interface extending I) in its
//        inheritance clause ...
//    3. **T is an interface** that has I in its extension chain ...
//    5. **T is a primitive.** A primitive conforms to the interfaces its
//        standard-library declaration lists ...
//    6. **T is a type parameter** whose constraints guarantee conformance to I"
//   and §26: "An extension block cannot declare conformance."
//
// THE DEFECT. `Resolver::checkOneConstraint`'s type-bound arm refused a
// PRIMITIVE argument against a user bound (`string`, `int` — the issue's
// twins) but DEFERRED every DECLARATION-LESS argument. A built-in generic
// (`Array<int>`, `Dictionary<int, int>`) has no user declaration — the
// compiler knows it intrinsically — so it resolves to a declaration-less Named
// ref and the whole §14.2 check was skipped: the naming was ADMITTED
// silently. `Array<int>` lists no user interface in any inheritance clause
// and extends none (rules 1-4, 7), is not a primitive (rule 5) and is not a
// type parameter (rule 6), so it conforms to no user interface.
//
// ROWS (each RED on the base: the base ADMITS the program; ONE diagnostic,
// naming the naming site):
//   Row 1 — the issue's own repro, a FIELD.
//   Row 2 — the same, a LOCAL.
//   Row 3 — the same, a PARAMETER.
//   Row 4 — the same, a RETURN TYPE.
//   Row 5 — the same, a `new` EXPRESSION.
//   Row 6 — the `Dictionary<int, int>` variant.
//   Row 7 — the `Array<string>` variant.
// The admitting twins (a built-in generic at an UNBOUNDED parameter, a user
// class that implements the bound) are green on the base and live in the
// conformance corpus (lane scratch:
// /var/tmp/bezel-scratch/r44-m59-10069/probes/corpus-candidates/).
//
// ORACLE NOTE. These rows are REJECTION-only: the program is refused at
// compile time, so it never runs — there is no stdout, no exit code and no
// allocation to leak (the neighbouring §14.2 rejection rows, #10065's and
// #10081's, assert the same way). What each row pins is the ONE diagnostic,
// its line:column and its text, and that the program did NOT run: a green
// row here is a row whose program was REJECTED.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAot;

namespace {

// The issue's literal repro, verbatim: the user interface `IEntity<K>`, the
// generic `Repo<K, T> where T: IEntity<K>`, and the naming `Repo<int,
// Array<int>>` — the built-in generic argument that implements no user
// interface.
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

// The ONE diagnostic the refusal reports, at the naming site.
//
// fix #10614 (v0.361): the offending TYPE ARGUMENT is named with its own
// type arguments — the built-in generic `Array<int>` reads as `Array<int>`,
// not as the bare head `Array` (§14.1: an instantiation is the constructed
// type, and its type arguments are part of its identity).
const char* kRefusal =
    "type argument `Array<int>` does not satisfy the constraint "
    "`where T: IEntity<int>` (\xC2\xA7" "14.2)";

// The SAME refusal for the OTHER built-in generic, `Dictionary<int, int>`.
const char* kRefusalDictionary =
    "type argument `Dictionary<int, int>` does not satisfy the constraint "
    "`where T: IEntity<int>` (\xC2\xA7" "14.2)";

// ... and for the built-in generic over a RUNTIME-MANAGED element type,
// `Array<string>` — a DIFFERENT instantiation, so a DIFFERENT line.
const char* kRefusalStringElement =
    "type argument `Array<string>` does not satisfy the constraint "
    "`where T: IEntity<int>` (\xC2\xA7" "14.2)";

}  // namespace

// Row 1 — the issue's repro verbatim: the naming in a FIELD. The diagnostic
// lands at the naming (line 8, column 15).
BEZEL_TEST(constraint_builtin_generic_argument_10069,
           builtin_generic_argument_refused_in_field) {
    auto r = runAot(kPrelude +
        "public class Use\n"
        "  private _r: Repo<int, Array<int>>?;\n"
        "end Use;\n" + kMain);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, kRefusal));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":8:15: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(
                        r, "does not satisfy the constraint"),
                    1);
}

// Row 2 — the same naming in a LOCAL's type annotation (line 9, column 12).
BEZEL_TEST(constraint_builtin_generic_argument_10069,
           builtin_generic_argument_refused_in_local) {
    auto r = runAot(kPrelude +
        "public class Use\n"
        "  public static method Run()\n"
        "    var r: Repo<int, Array<int>>? := null;\n"
        "  end Run;\n"
        "end Use;\n" + kMain);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, kRefusal));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":9:12: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(
                        r, "does not satisfy the constraint"),
                    1);
}

// Row 3 — the same naming in a PARAMETER's type (line 8, column 31).
BEZEL_TEST(constraint_builtin_generic_argument_10069,
           builtin_generic_argument_refused_in_parameter) {
    auto r = runAot(kPrelude +
        "public class Use\n"
        "  public static method Run(r: Repo<int, Array<int>>?)\n"
        "  end Run;\n"
        "end Use;\n" + kMain);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, kRefusal));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":8:31: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(
                        r, "does not satisfy the constraint"),
                    1);
}

// Row 4 — the same naming in a RETURN TYPE (line 8, column 24).
BEZEL_TEST(constraint_builtin_generic_argument_10069,
           builtin_generic_argument_refused_in_return_type) {
    auto r = runAot(kPrelude +
        "public class Use\n"
        "  public method Run(): Repo<int, Array<int>>?\n"
        "    return null;\n"
        "  end Run;\n"
        "end Use;\n" + kMain);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, kRefusal));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":8:24: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(
                        r, "does not satisfy the constraint"),
                    1);
}

// Row 5 — the same naming in a `new` EXPRESSION (line 9, column 18): the
// construction site is an instantiation site too (§14.1).
BEZEL_TEST(constraint_builtin_generic_argument_10069,
           builtin_generic_argument_refused_in_new_expression) {
    auto r = runAot(kPrelude +
        "public class Program\n"
        "  public static method Main()\n"
        "    var r := new Repo<int, Array<int>>();\n"
        "    Console.WriteLine(\"ok\");\n"
        "  end Main;\n"
        "end Program;\n");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, kRefusal));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":9:18: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(
                        r, "does not satisfy the constraint"),
                    1);
}

// Row 6 — the OTHER built-in generic, `Dictionary<int, int>` (line 8, column
// 15): the refusal names the built-in's instantiation whole, so it names
// `Dictionary<int, int>`.
BEZEL_TEST(constraint_builtin_generic_argument_10069,
           builtin_dictionary_argument_refused_in_field) {
    auto r = runAot(kPrelude +
        "public class Use\n"
        "  private _r: Repo<int, Dictionary<int, int>>?;\n"
        "end Use;\n" + kMain);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, kRefusalDictionary));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":8:15: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(
                        r, "does not satisfy the constraint"),
                    1);
}

// Row 7 — the built-in generic over a RUNTIME-MANAGED element type,
// `Array<string>` (line 8, column 15): the element type does not change the
// verdict — the built-in conforms to no user interface either way — but it
// DOES change the line: `Array<string>` is a different instantiation from
// `Array<int>` (§14.1), so the refusal names this one whole.
BEZEL_TEST(constraint_builtin_generic_argument_10069,
           builtin_generic_string_element_argument_refused_in_field) {
    auto r = runAot(kPrelude +
        "public class Use\n"
        "  private _r: Repo<int, Array<string>>?;\n"
        "end Use;\n" + kMain);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, kRefusalStringElement));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":8:15: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(
                        r, "does not satisfy the constraint"),
                    1);
}
