// fix #10096 (spec §14.2 *A type parameter as the type argument* case 2 and
// the §14.2 bounds table, v0.363): a naming whose type argument is a NULLABLE
// OPEN type parameter (`C<B?>`) satisfied the special bounds `notnull`,
// `class` and `value` that the concrete `C<int?>` is refused for.
//
// SPEC BASIS (QUOTED, v0.363 — spec §14.2).
//   case 2: "So `C<W?>` fails `notnull`, `class`, `value` and every type
//    bound"
//   the bounds table: "`where T: notnull` | Non-nullable types only (value or
//    reference). A nullable type, value or reference, is excluded." /
//    "`where T: class` | Non-nullable reference types only …" /
//    "`where T: value` | Non-nullable value types …"
//   §7.1: a nullable type is distinct from its non-nullable form.
//
// THE DEFECT. `Resolver::decideOpenParamTypeBound` (#9209, #10065, #10081)
// decides the constraint a naming states for an OPEN type parameter AT THE
// NAMING, and its loop over the inner parameter's constraint items examined
// only the `type` kind — so the `?` on the argument was read for a type bound
// and never for `notnull` / `class` / `value`. The concrete spelling of the
// same naming (`C<int?>`) was refused by `Resolver::checkOneConstraint`'s
// notnull/class/value arms, so the two spellings of ONE type disagreed.
//
// ROWS (each RED on the base: the base ADMITS the program, so the row's "the
// compiler refuses this at the naming" expectation fails there). Each program
// states the argument parameter's OWN constraint to be the one that GUARANTEES
// the bound, so the `?` is the ONLY reason to refuse — the base's guarantee
// question has no answer to give, and admits the program outright.
//   Row 1 — the issue's literal repro: `where T: notnull`, class level.
//   Row 2 — `where T: class`, class level.
//   Row 3 — `where T: value`, class level.
//   Row 4 — the METHOD-level spelling (`method M<B>(c: C<B?>?)`).
//
// NO LEAK LOOP: the program is REFUSED at compile time, so it never runs and
// allocates nothing at runtime — the 200-iteration leak loop the neighbouring
// runtime rows use has nothing to observe here (the sibling #10065 and #10081
// rows are shaped the same way).
//
// The admitting twins (`C<B>` non-null, `C<B>?` with the `?` on the container)
// are green on the base and live in the conformance corpus — a gtest row that
// is green on the base pins nothing.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAot;

namespace {

// The issue's literal repro (#10096), verbatim.
const std::string kNotNull =
    "module M;\n"
    "public class C<T> where T: notnull\n"
    "end C;\n"
    "public class W<B> where B: notnull\n"
    "  private _c: C<B?>?;\n"
    "end W;\n"
    "public class Program\n"
    "  public static method Main()\n"
    "    Console.WriteLine(\"ok\");\n"
    "  end Main;\n"
    "end Program;\n";

// The same program over the `class` bound — the argument parameter carries
// `class`, so it GUARANTEES the bound and the `?` is the only reason left.
const std::string kClass =
    "module M;\n"
    "public class C<T> where T: class\n"
    "end C;\n"
    "public class W<B> where B: class\n"
    "  private _c: C<B?>?;\n"
    "end W;\n"
    "public class Program\n"
    "  public static method Main()\n"
    "    Console.WriteLine(\"ok\");\n"
    "  end Main;\n"
    "end Program;\n";

// ... and over the `value` bound.
const std::string kValue =
    "module M;\n"
    "public class C<T> where T: value\n"
    "end C;\n"
    "public class W<B> where B: value\n"
    "  private _c: C<B?>?;\n"
    "end W;\n"
    "public class Program\n"
    "  public static method Main()\n"
    "    Console.WriteLine(\"ok\");\n"
    "  end Main;\n"
    "end Program;\n";

// The METHOD-level spelling (#10096's second half): a method's own type
// parameter binds at the call site (§14.2 case 1), so the `?` on the
// argument is the only thing decidable at the naming — and it fails the
// bound there.
const std::string kMethodLevel =
    "module M;\n"
    "public class C<T> where T: notnull\n"
    "end C;\n"
    "public class Program\n"
    "  public static method M<B>(c: C<B?>?) where B: notnull\n"
    "    Console.WriteLine(\"ok\");\n"
    "  end M;\n"
    "end Program;\n";

}  // namespace

// Row 1 — the issue's repro: a NULLABLE open type argument (`C<B?>`) against
// the `notnull` bound. The compiler refuses it at the naming (line 5,
// column 15) with the §14.2 bound diagnostic, and with EXACTLY ONE such
// diagnostic (the deferred path must not add a second one).
BEZEL_TEST(constraint_open_param_nullable_special_bound_10096,
           nullable_open_argument_refused_for_notnull_bound) {
    auto r = runAot(kNotNull);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "type argument `B?` does not satisfy the constraint "
           "`where T: notnull` (§14.2)"));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(
                        r, "does not satisfy the constraint"),
                    1);
    // ... and it lands at the naming `C<B?>`, not anywhere else.
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, ":5:15: "));
    // The program never ran, so it produced no output.
    BEZEL_EXPECT_TRUE(r.stdoutText.empty());
}

// Row 2 — the same shape over the `class` bound.
BEZEL_TEST(constraint_open_param_nullable_special_bound_10096,
           nullable_open_argument_refused_for_class_bound) {
    auto r = runAot(kClass);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "type argument `B?` does not satisfy the constraint "
           "`where T: class` (§14.2)"));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(
                        r, "does not satisfy the constraint"),
                    1);
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, ":5:15: "));
    BEZEL_EXPECT_TRUE(r.stdoutText.empty());
}

// Row 3 — the same shape over the `value` bound.
BEZEL_TEST(constraint_open_param_nullable_special_bound_10096,
           nullable_open_argument_refused_for_value_bound) {
    auto r = runAot(kValue);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "type argument `B?` does not satisfy the constraint "
           "`where T: value` (§14.2)"));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(
                        r, "does not satisfy the constraint"),
                    1);
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, ":5:15: "));
    BEZEL_EXPECT_TRUE(r.stdoutText.empty());
}

// Row 4 — the METHOD-level spelling: the refusal lands at the naming
// `C<B?>` in the parameter list (line 5, column 32).
BEZEL_TEST(constraint_open_param_nullable_special_bound_10096,
           nullable_method_level_argument_refused_for_notnull_bound) {
    auto r = runAot(kMethodLevel);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "type argument `B?` does not satisfy the constraint "
           "`where T: notnull` (§14.2)"));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(
                        r, "does not satisfy the constraint"),
                    1);
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, ":5:32: "));
    BEZEL_EXPECT_TRUE(r.stdoutText.empty());
}
