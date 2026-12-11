// fix #10125 (spec §14.2 *Interface conformance* and *Constraints*, v0.361):
// a generic METHOD CALL did not check a BUILT-IN GENERIC type argument
// (explicit `G<Array<int>>()`, or one INFERRED from the arguments) against a
// USER type bound (`where T: IUser`) that the built-in implements nowhere.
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
//   and §14.1: "Wherever a rule of this specification fires *at the
//   instantiation site* — ... this section's constraint checks (§14.2) ... —
//   it fires at every such site."
//
// THE DEFECT. `ExprTC::typeCall`'s method-generic constraint check
// (`checkMethodGenericConstraints`, src/sema/ExprTypecheck_Calls.cpp) refuses
// a PRIMITIVE argument against a user bound, but DEFERRED every
// DECLARATION-LESS argument that is not a primitive:
//
//     if (!argDecl) {
//         if (argRef->kind != TypeRef::Kind::Primitive) continue;  // defer
//         ...
//     }
//
// A built-in generic (`Array<int>`, `Dictionary<int, int>`) has no user
// declaration — the compiler knows it intrinsically, and it resolves to a
// declaration-less Named ref — so the whole §14.2 check was skipped and the
// CALL was admitted silently. `Array<int>` lists no user interface in any
// inheritance clause and extends none (rules 1-4, 7), is not a primitive
// (rule 5) and is not a type parameter (rule 6), so it conforms to no user
// interface. This is the CALL-SITE twin of #10069, whose fix covers only the
// type NAMING site (`Resolver::checkOneConstraint`).
//
// ROWS (each RED on the base: the base ADMITS the program; ONE diagnostic per
// offending call, naming the call site):
//   Row 1 — the EXPLICIT type-argument call.
//   Row 2 — the INFERRED type-argument call.
//   Row 3 — the issue's own repro, verbatim (BOTH offending calls).
//   Row 4 — the `Dictionary<int, int>` variant.
//   Row 5 — the TWIN: the naming site and the call site agree on the SAME
//           (type argument, bound) pair, over a user interface that extends a
//           built-in collection interface.
// The admitting twins (a built-in generic at a BUILT-IN bound, a user class
// that implements the bound, a type parameter in scope) are green on the base
// and live in the conformance corpus (lane scratch:
// /var/tmp/bezel-scratch/r44-m76-10125/probes/corpus-candidates/).
//
// ONE NEIGHBOURING ROW IS FIX-FORWARDED BY THIS FIX.
// `tests/sema/constraint_collection_member_7086_test.cpp`'s row 7 ("the
// INHERITED case: `IList<T>` is the base of a USER interface") asserted that
// the CALL `G(a)` — `a: Array<int>`, `where T: MyI`, `MyI: IList<int>` — is
// ADMITTED and really mutates the array. It rode on the very deferral this
// fix removes: `Array<int>` conforms to NO user interface (§14.2
// *Interface conformance*: the built-in's stdlib declaration lists
// `IList<T>`, not `MyI`), and the naming site has refused that pair since
// #10069. The row is fix-forwarded to the refusal, and it still pins its own
// subject: the diagnostic names the BOUND, not a missing member, so the
// member surface reached through the user interface is still established.
//
// ORACLE NOTE. These rows are REJECTION-only: the program is refused at
// compile time, so it never runs — there is no stdout, no exit code and no
// allocation to leak (the neighbouring §14.2 rejection rows, #10069's and
// #10065's, assert the same way). What each row pins is the ONE diagnostic,
// its line:column and its text, and that the program did NOT run: a green
// row here is a row whose program was REJECTED.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAot;

namespace {

// The issue's literal repro, in the language's own shape: Bezel has no
// top-level methods (§2.2 — "Bezel itself has no top-level methods, fields
// or statements"), so the issue's `fn G<T>()` / `fn F<T>(x: T)` are the
// generic METHODS of a class, and the interface is `IUser`.
const std::string kInterface =
    "module M;\n"
    "\n"
    "public interface IUser\n"
    "  method Id(): int;\n"
    "end IUser;\n"
    "\n";

// The generic method with the USER bound, and the class that carries it.
const std::string kUtilG =
    "public class Util\n"
    "  public method G<T>(): int where T: IUser\n"
    "    return 0;\n"
    "  end G;\n"
    "end Util;\n"
    "\n";

const std::string kUtilF =
    "public class Util\n"
    "  public method F<T>(x: T): int where T: IUser\n"
    "    return 0;\n"
    "  end F;\n"
    "end Util;\n"
    "\n";

// The ONE diagnostic the refusal reports, at the call site.
//
// fix #10614 (v0.361): the offending TYPE ARGUMENT is named with its own
// type arguments — the built-in generic `Array<int>` reads as `Array<int>`,
// not as the bare head `Array` (§14.1: an instantiation is the constructed
// type, and its type arguments are part of its identity).
const char* kRefusal =
    "type argument `Array<int>` does not satisfy the constraint "
    "`where T: IUser` (\xC2\xA7" "14.2)";

const char* kRefusalDictionary =
    "type argument `Dictionary<int, int>` does not satisfy the constraint "
    "`where T: IUser` (\xC2\xA7" "14.2)";

}  // namespace

// Row 1 — the EXPLICIT type-argument call: `u.G<Array<int>>()`. The
// diagnostic lands at the call (line 16, column 15).
BEZEL_TEST(constraint_builtin_generic_argument_call_10125,
           builtin_generic_argument_refused_at_explicit_call) {
    auto r = runAot(kInterface + kUtilG +
        "public class Program\n"
        "  public static method Main()\n"
        "    using var u := new Util();\n"
        "    var r1 := u.G<Array<int>>();\n"
        "    Console.WriteLine(r1);\n"
        "  end Main;\n"
        "end Program;\n");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, kRefusal));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":16:15: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(
                        r, "does not satisfy the constraint"),
                    1);
}

// Row 2 — the INFERRED type-argument call: `u.F(a)` with `a: Array<int>`,
// so §14.5's inference binds T = Array<int> and the same bound decides it
// (line 17, column 15).
BEZEL_TEST(constraint_builtin_generic_argument_call_10125,
           builtin_generic_argument_refused_at_inferred_call) {
    auto r = runAot(kInterface + kUtilF +
        "public class Program\n"
        "  public static method Main()\n"
        "    using var u := new Util();\n"
        "    var a: Array<int> := [1, 2, 3];\n"
        "    var r2 := u.F(a);\n"
        "    Console.WriteLine(r2);\n"
        "  end Main;\n"
        "end Program;\n");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, kRefusal));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":17:15: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(
                        r, "does not satisfy the constraint"),
                    1);
}

// Row 3 — the issue's own repro, verbatim: BOTH offending calls in ONE
// program. Each offending call reports its OWN single diagnostic (the
// refusals are per call site, not per program), so the program carries two —
// one at line 21, one at line 22.
BEZEL_TEST(constraint_builtin_generic_argument_call_10125,
           builtin_generic_argument_refused_in_issue_repro) {
    auto r = runAot(kInterface +
        "public class Util\n"
        "  public method G<T>(): int where T: IUser\n"
        "    return 0;\n"
        "  end G;\n"
        "\n"
        "  public method F<T>(x: T): int where T: IUser\n"
        "    return 0;\n"
        "  end F;\n"
        "end Util;\n"
        "\n"
        "public class Program\n"
        "  public static method Main()\n"
        "    using var u := new Util();\n"
        "    var a: Array<int> := [1, 2, 3];\n"
        "    var r1 := u.G<Array<int>>();\n"
        "    var r2 := u.F(a);\n"
        "    Console.WriteLine(r1 + r2);\n"
        "  end Main;\n"
        "end Program;\n");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, kRefusal));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":21:15: "));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":22:15: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(
                        r, "does not satisfy the constraint"),
                    2);
}

// Row 4 — the `Dictionary<int, int>` variant: the same built-in generic
// family, refused with the same single diagnostic (line 16, column 15).
BEZEL_TEST(constraint_builtin_generic_argument_call_10125,
           builtin_generic_dictionary_argument_refused_at_call) {
    auto r = runAot(kInterface + kUtilG +
        "public class Program\n"
        "  public static method Main()\n"
        "    using var u := new Util();\n"
        "    var r1 := u.G<Dictionary<int, int>>();\n"
        "    Console.WriteLine(r1);\n"
        "  end Main;\n"
        "end Program;\n");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, kRefusalDictionary));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":16:15: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(
                        r, "does not satisfy the constraint"),
                    1);
}

// Row 5 — the TWIN: the naming site and the call site must give the SAME
// verdict for the same (type argument, bound) pair. The bound here is a
// USER interface that EXTENDS a built-in collection interface (`MyI:
// IList<int>`), so the question is the one #7086's own row 7 turned on:
// does the built-in collection `Array<int>` conform to `MyI`?
//
// §14.2 *Interface conformance* says no: the candidate's own declaration
// decides, and the built-in's standard-library declaration (stdlib §4.4)
// lists `IList<T>`, NOT the user interface `MyI` — `MyI` EXTENDS
// `IList<int>`, which is the other direction, and no rule makes a candidate
// conform to an interface it does not list. The NAMING site has said so
// since #10069; the CALL site says so since this fix. So this program
// carries BOTH refusals — one at the naming (line 15, column 12) and one at
// the call (line 17, column 14) — and on the base it carried only the
// naming one: the call site deferred, so the two sites disagreed.
BEZEL_TEST(constraint_builtin_generic_argument_call_10125,
           naming_site_and_call_site_agree_on_a_user_interface_bound) {
    auto r = runAot(
        "module M;\n"
        "\n"
        "public interface MyI: IList<int>\n"
        "end MyI;\n"
        "\n"
        "public class Box<T> where T: MyI\n"
        "end Box;\n"
        "\n"
        "public class C\n"
        "  public static method G<T>(x: T): int where T: MyI\n"
        "    return 0;\n"
        "  end G;\n"
        "\n"
        "  public static method Main(): int\n"
        "    var b: Box<Array<int>>? := null;\n"
        "    var a: Array<int> := [1, 2, 3];\n"
        "    var r := G(a);\n"
        "    Console.WriteLine(r);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "type argument `Array<int>` does not satisfy the constraint "
           "`where T: MyI` (\xC2\xA7" "14.2)"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":15:12: "));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":17:14: "));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(
                        r, "does not satisfy the constraint"),
                    2);
}
