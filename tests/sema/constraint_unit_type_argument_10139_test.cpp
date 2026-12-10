// fix #10139 (spec §14.2 *Interface conformance* rules 1-7, v0.361): the UNIT
// type `()` as the type argument for a USER type bound (`where T: IEntity<K>`)
// satisfied a bound that the unit type implements nowhere.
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
// twins) and a BUILT-IN GENERIC argument (#10069), and #10104 refused a
// FUNCTION TYPE and an INLINE ARRAY, but DEFERRED every argument whose
// `TypeRef::kind` is not `Named`. The UNIT type is the third such kind: it
// has no user declaration at all — the compiler knows its shape intrinsically
// (§4.7: the type with exactly one value) — so it lists no user interface in
// any inheritance clause and extends none (rules 1-4, 7), is not a primitive
// (rule 5) and is not a type parameter (rule 6). The naming was ADMITTED
// silently.
//
// SCOPE NOTE. The issue names a USER type bound; the refusal is not limited
// to one, because the unit type has NO conformance source at all: §14.2's
// rules 1-7 read the CANDIDATE's own declaration, and there is none, so the
// unit type conforms to no interface, user or built-in. Row 7 pins the
// BUILT-IN/stdlib bound (`where T: IComparable<int>`), which the same arm
// decides.
//
// ROWS (each RED on the base: the base ADMITS the program; ONE diagnostic,
// naming the naming site):
//   Row 1 — the issue's own repro, the UNIT type in a FIELD.
//   Row 2 — the same, in a LOCAL.
//   Row 3 — the same, in a PARAMETER.
//   Row 4 — the same, in a RETURN TYPE.
//   Row 5 — the same, in a `new` EXPRESSION.
//   Row 6 — the same, at a USER CLASS bound (`where T: Base`).
//   Row 7 — the same, at a BUILT-IN interface bound (`where T: IComparable<int>`).
// The admitting twins (the unit type at an UNBOUNDED parameter and at a
// `value` bound, where §14.2's bounds table admits it) are green on the base
// and live in the conformance corpus (lane scratch:
// /var/tmp/bezel-scratch/r44-m94-10139/probes/corpus-candidates/).
//
// ORACLE NOTE. These rows are REJECTION-only: the program is refused at
// compile time, so it never runs — there is no stdout, no exit code and no
// allocation to leak (the neighbouring §14.2 rejection rows, #10069's, #10104's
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
// generic `Repo<K, T> where T: IEntity<K>`, and the naming `Repo<int, ()>` —
// the unit type, which implements no user interface.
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

// A USER CLASS bound: §14.2's bounds table admits "Non-nullable subtypes of
// `SomeClass` (the class itself and its descendants)", and the unit type is
// neither.
const std::string kClassBoundPrelude =
    "module M;\n"
    "public class Base\n"
    "end Base;\n"
    "public class Repo<K, T> where T: Base\n"
    "end Repo;\n";

// A BUILT-IN interface bound: §14.2's rule 5 reads a PRIMITIVE's
// standard-library declaration, and the unit type is not a primitive.
const std::string kBuiltinBoundPrelude =
    "module M;\n"
    "public class Repo<T> where T: IComparable<int>\n"
    "end Repo;\n";

// The ONE diagnostic the refusal reports at the naming site — the unit type
// spelled as the house spells it ("unit", as `TypeSpelling.hpp` and this
// file's neighbours do).
const char* kUnitRefusal =
    "type argument `unit` does not satisfy the constraint "
    "`where T: IEntity<int>` (\xC2\xA7" "14.2)";

}  // namespace

// Row 1 — the issue's repro verbatim: the UNIT type naming in a FIELD. The
// diagnostic lands at the naming (line 8, column 15).
BEZEL_TEST(constraint_unit_type_argument_10139,
           unit_type_argument_refused_in_field) {
    auto r = runAot(kPrelude +
        "public class Use\n"
        "  private _r: Repo<int, ()>?;\n"
        "end Use;\n" + kMain);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, kUnitRefusal));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":8:15: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(
                        r, "does not satisfy the constraint"),
                    1);
}

// Row 2 — the same naming in a LOCAL's type annotation (line 9, column 12).
BEZEL_TEST(constraint_unit_type_argument_10139,
           unit_type_argument_refused_in_local) {
    auto r = runAot(kPrelude +
        "public class Use\n"
        "  public static method Run()\n"
        "    var r: Repo<int, ()>? := null;\n"
        "  end Run;\n"
        "end Use;\n" + kMain);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, kUnitRefusal));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":9:12: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(
                        r, "does not satisfy the constraint"),
                    1);
}

// Row 3 — the same naming in a PARAMETER's type (line 8, column 31).
BEZEL_TEST(constraint_unit_type_argument_10139,
           unit_type_argument_refused_in_parameter) {
    auto r = runAot(kPrelude +
        "public class Use\n"
        "  public static method Run(r: Repo<int, ()>?)\n"
        "  end Run;\n"
        "end Use;\n" + kMain);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, kUnitRefusal));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":8:31: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(
                        r, "does not satisfy the constraint"),
                    1);
}

// Row 4 — the same naming in a RETURN TYPE (line 8, column 24).
BEZEL_TEST(constraint_unit_type_argument_10139,
           unit_type_argument_refused_in_return_type) {
    auto r = runAot(kPrelude +
        "public class Use\n"
        "  public method Run(): Repo<int, ()>?\n"
        "    return null;\n"
        "  end Run;\n"
        "end Use;\n" + kMain);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, kUnitRefusal));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":8:24: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(
                        r, "does not satisfy the constraint"),
                    1);
}

// Row 5 — the same naming in a `new` EXPRESSION (line 9, column 18): the
// construction site is an instantiation site too (§14.1).
BEZEL_TEST(constraint_unit_type_argument_10139,
           unit_type_argument_refused_in_new_expression) {
    auto r = runAot(kPrelude +
        "public class Program\n"
        "  public static method Main()\n"
        "    var r := new Repo<int, ()>();\n"
        "    Console.WriteLine(\"ok\");\n"
        "  end Main;\n"
        "end Program;\n");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, kUnitRefusal));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":9:18: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(
                        r, "does not satisfy the constraint"),
                    1);
}

// Row 6 — the same naming at a USER CLASS bound (line 7, column 15): a class
// bound admits the class and its descendants, and the unit type is neither.
BEZEL_TEST(constraint_unit_type_argument_10139,
           unit_type_argument_refused_at_user_class_bound) {
    auto r = runAot(kClassBoundPrelude +
        "public class Use\n"
        "  private _r: Repo<int, ()>?;\n"
        "end Use;\n" + kMain);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "type argument `unit` does not satisfy the constraint "
           "`where T: Base` (\xC2\xA7" "14.2)"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":7:15: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(
                        r, "does not satisfy the constraint"),
                    1);
}

// Row 7 — the same naming at a BUILT-IN interface bound (line 5, column 15):
// the unit type is not a primitive, so rule 5's standard-library declaration
// has nothing to read, and it conforms to no interface at all.
BEZEL_TEST(constraint_unit_type_argument_10139,
           unit_type_argument_refused_at_builtin_interface_bound) {
    auto r = runAot(kBuiltinBoundPrelude +
        "public class Use\n"
        "  private _r: Repo<()>?;\n"
        "end Use;\n" + kMain);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "type argument `unit` does not satisfy the constraint "
           "`where T: IComparable<int>` (\xC2\xA7" "14.2)"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":5:15: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(
                        r, "does not satisfy the constraint"),
                    1);
}
