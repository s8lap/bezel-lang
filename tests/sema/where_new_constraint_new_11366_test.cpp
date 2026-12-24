// fix #11366 (§14.2 / §17.11 / §37.8, v0.377): the `where T: new()`
// constraint admitted substitutions that satisfy NEITHER of §14.2's two arms,
// and the generic body's `new T()` then produced a value the program
// dereferenced as if it were constructed.
//
// THE RULE. §14.2's bounds table reads:
//
//   "`where T: new()` | Class types with a `public` parameterless
//   constructor, `abstract` and `closed` classes excluded (§12.5);
//   defaultable value types (§17.11), every nullable value type among them.
//   A nullable reference type is excluded."
//
// and the paragraph spells the two arms out: a CLASS arm (a `public`
// parameterless constructor) and a VALUE arm ("A value-type substitution
// satisfies the constraint exactly when it is defaultable (§17.11), and
// `new T()` for it is equivalent to `default(T)`"), and closes with "A
// nullable reference type (`Widget?`, `IFoo?`, `string?`) satisfies neither
// arm: it is not a class type, so it names no constructor for `new T()` to
// call, and it is not a value type."
//
// THE DEFECT (measured on the base, issue #11366):
//
//   * `G<string>()` — a `string` is a RUNTIME-MANAGED REFERENCE type
//     (§37.8: "None of them is a class"), not a class type and not a value
//     type, so it satisfies neither arm. It compiled (with one `internal:`
//     note) and the program then died with SIGSEGV: `new T()` produced a
//     null string the program read `.Length` of.
//   * `G<RB>()` over `record RB(S: string)` — the record is not
//     DEFAULTABLE (§17.11: "A record any of whose declared fields is not
//     defaultable — a non-nullable reference type ..."), so the value arm
//     refuses it. It compiled with NO diagnostic and the program died with
//     SIGSEGV: `new T()` produced a record whose field held a null
//     reference.
//   * `G<string?>()` and `G<Widget?>()` — a nullable reference type
//     satisfies neither arm. They compiled, silently.
//
// WHY THE TWO SITES DISAGREED. The question was answered in TWO places: the
// type-naming site (`Resolver::checkOneConstraint`) and the method-call site
// (`ExprTC::checkGenericMethodConstraints`). The method-call site carried its
// OWN copy and DEFERRED on a record substitution ("the exhaustive check is
// in Resolver::argSatisfiesNew"), so the record was never decided there —
// while the type-naming site refused it. The `string` case was deferred by
// BOTH (a `string` has no TypeSymbol, so the "no declaration -> defer" arm
// answered for it).
//
// THE FIX. The question now has ONE authority —
// `sema::typeSatisfiesNewConstraint` (src/sema/TypeResolution.hpp) — which
// the type-naming site, the method-call site and the type-alias site all
// read, and which answers the value arm through the EXISTING defaultability
// question (`sema::typeHasNoDefault`, the same authority `default(T)` itself
// reads) rather than through a second walk.
//
// These rows are the ISSUE's own repros. Each is RED on the base (the base
// compiles the program, and the program dies with SIGSEGV at run time) and
// GREEN with the fix (a clean §14.2 refusal at the instantiation site).
//
// The admitting twins — `G<int>()`, `G<int?>()`, `G<Point>()` over a record
// of numbers, `G<RBN>()` over a record with a `string?` field, and
// `G<Widget>()` over a class with a `public` parameterless constructor — are
// NOT gtest rows: they are green on the base, so they pin nothing. They are
// filed as corpus candidates with their spec sentences under the lane's
// probe directory (`corpus-candidates/`, lane contract §7).

#include "support/aot_result_asserts.hpp"  // failedAtCompileTimeWithRealLocation, diagnosticMessageContains
#include "support/aot_support.hpp"         // runAot
#include "test_harness.hpp"

using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

namespace {

// The issue's own generic factory: its body constructs its type parameter —
// the shape §14.2's `new()` row is about. The type argument is the
// SUBSTITUTION the constraint is read at.
const char* kG =
    "public class Program "
    "  public static method G<T>(): owned T where T: new() "
    "    return new T(); "
    "  end G; ";

// A generic TYPE whose parameter carries the same constraint — the second
// site the constraint is read at (§14.1's instantiation sites).
const char* kHolder = "public class Holder<T> where T: new() end Holder; ";

// Asserts a clean, real-location §14.2 refusal at the substitution site.
void expectNewConstraintRejected(const std::string& program) {
    auto r = runAot(program);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(
        diagnosticMessageContains(r, "does not satisfy the constraint"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "new()"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "\xC2\xA7" "14.2"));
}

}  // namespace

// =====================================================================
// fix #11366 / §14.2 / §37.8 — a `string` substitution satisfies neither arm
// =====================================================================

// The issue's own repro: `G<string>()`. On the base this compiled (one
// `internal:` note) and the program then died with SIGSEGV, reading the
// `.Length` of the null string `new T()` produced.
BEZEL_TEST(where_new_constraint_new_11366,
           where_new_rejects_string_substitution_spec_14_2_37_8) {
    expectNewConstraintRejected(
        std::string("module M; import System; ") + kG +
        "  public static method Main(): int "
        "    var t := G<string>(); "
        "    Console.WriteLine(t.Length); "
        "    return 0; "
        "  end Main; "
        "end Program;");
}

// =====================================================================
// fix #11366 / §14.2 / §17.11 — a record with a non-nullable reference
// field is not defaultable, so the value arm refuses it
// =====================================================================

// The issue's own second repro: `G<RB>()` over `record RB(S: string)`.
// On the base this compiled with NO diagnostic at all and the program died
// with SIGSEGV on the record field's null reference. §17.11 names the
// shape: "A record any of whose declared fields is not defaultable — a
// non-nullable reference type ..." — and §14.2's value arm is "defaultable
// value types".
BEZEL_TEST(where_new_constraint_new_11366,
           where_new_rejects_record_with_reference_field_spec_14_2_17_11) {
    expectNewConstraintRejected(
        std::string("module M; import System; "
                    "public record RB(S: string) end RB; ") + kG +
        "  public static method Main(): int "
        "    var t := G<RB>(); "
        "    Console.WriteLine(t.S.Length); "
        "    return 0; "
        "  end Main; "
        "end Program;");
}

// =====================================================================
// fix #11366 / §14.2 — the SAME substitution at the TYPE-NAMING site
// =====================================================================

// The type-naming site refused the record substitution before the fix, so
// this row pins that the two sites still agree — and that the `string`
// substitution, which BOTH sites admitted, is now refused at both.
BEZEL_TEST(where_new_constraint_new_11366,
           where_new_rejects_string_at_type_naming_site_spec_14_2) {
    expectNewConstraintRejected(
        std::string("module M; import System; ") + kHolder +
        "class Program "
        "  public static method Main(): int "
        "    var h: Holder<string>; "
        "    return 0; "
        "  end Main; "
        "end Program;");
}

// =====================================================================
// fix #11366 / §14.2 — a NULLABLE reference type satisfies neither arm
// =====================================================================

// §14.2: "A nullable reference type (`Widget?`, `IFoo?`, `string?`)
// satisfies neither arm: it is not a class type, so it names no
// constructor for `new T()` to call, and it is not a value type." The
// nullable form of a CLASS is a reference type, so the class arm must
// refuse it too — `Widget` itself has a `public` parameterless
// constructor, so only the nullability distinguishes the two.
//
// On the base this compiled with no diagnostic.
BEZEL_TEST(where_new_constraint_new_11366,
           where_new_rejects_nullable_reference_type_spec_14_2) {
    expectNewConstraintRejected(
        std::string("module M; import System; "
                    "public class Widget "
                    "  public constructor() end constructor; "
                    "end Widget; ") + kG +
        "  public static method Main(): int "
        "    var t := G<Widget?>(); "
        "    Console.WriteLine(\"ok\"); "
        "    return 0; "
        "  end Main; "
        "end Program;");
}

// =====================================================================
// fix #11366 ROUND 2 / §14.2 / §17.11 — a NULLABLE VALUE type satisfies
// the constraint, and `new T()` there is `null`
// =====================================================================

// §14.2, verbatim: "A nullable value type (`int?`, `Priority?`, the nullable
// form of any record, enum or choice) is such a substitution and is always
// defaultable, so it satisfies the constraint, and `new T()` there is
// `null`."
//
// WHY THIS ROW EXISTS. The round-1 repair put the nullable-REFERENCE refusal
// in the CLASS arm of the shared authority, which therefore also refused the
// nullable form of a VALUE type — a VALID program §14.2 admits (and the
// base admitted). The nullability decision now sits ONCE, before the
// per-kind arms, and this row pins the admission and the VALUE the generic
// body produces.
//
// The record's OWN components do not come into it: `RecStr` declares a
// `string` field, so the record itself is NOT defaultable (§17.11: "A record
// any of whose declared fields is not defaultable — a non-nullable reference
// type ...") and the NON-nullable `RecStr` is refused by the value arm — but
// the NULLABLE form is admitted, and `new T()` there is `null`.
//
// RED without the fix: the type-naming site refused `Holder<RecStr?>` (the
// record arm answered "not defaultable" for the nullable form), so the
// program did not compile at all.
BEZEL_TEST(where_new_constraint_new_11366,
           where_new_admits_nullable_value_record_spec_14_2_17_11) {
    auto r = runAot(
        std::string("module M; import System; "
                    "public record RecStr(S: string) end RecStr; "
                    "public class Holder<T> where T: new() "
                    "  public static method Make(): owned T "
                    "    return new T(); "
                    "  end Make; "
                    "end Holder; "
                    "public class Program "
                    "  public static method Main(): int "
                    "    var v := Holder<RecStr?>.Make(); "
                    "    if v is null then "
                    "      Console.WriteLine(\"null\"); "
                    "    else "
                    "      Console.WriteLine(\"NOTNULL\"); "
                    "    end if; "
                    "    return 0; "
                    "  end Main; "
                    "end Program;"));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, "null\n");
}

// The same rule for an ENUM whose declared constants carry no zero: §17.11
// rejects `default(E)` for "an enum type with no declared constant of
// underlying value 0", but §14.2 admits the NULLABLE form of any enum — "it
// is always defaultable, so it satisfies the constraint, and `new T()` there
// is `null`" — so the nullable form of `Level` is admitted where the bare
// `Level` is refused.
//
// RED without the fix: both sites refused `Level?` (the enum arm answered
// "no zero constant" for the nullable form).
BEZEL_TEST(where_new_constraint_new_11366,
           where_new_admits_nullable_enum_without_zero_spec_14_2_17_11) {
    auto r = runAot(
        std::string("module M; import System; "
                    "public enum Level One := 1, High := 2; end Level; ") +
        kG +
        "  public static method Main(): int "
        "    var v := G<Level?>(); "
        "    if v is null then "
        "      Console.WriteLine(\"null\"); "
        "    else "
        "      Console.WriteLine(\"NOTNULL\"); "
        "    end if; "
        "    return 0; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, "null\n");
}

// And for a CHOICE: §35.10 keeps the choice out of the value-type arm ("a
// choice substitution always fails"), but §14.2 admits the NULLABLE form of
// any choice — "a nullable choice `C?` is a nullable value type and
// satisfies it" — and `new T()` there is `null`.
//
// RED without the fix: both sites refused `Ch?` (the choice arm answered for
// the nullable form too).
BEZEL_TEST(where_new_constraint_new_11366,
           where_new_admits_nullable_choice_spec_14_2_35_10) {
    auto r = runAot(
        std::string("module M; import System; "
                    "public choice Ch One(V: int), Two; end Ch; ") +
        kG +
        "  public static method Main(): int "
        "    var v := G<Ch?>(); "
        "    if v is null then "
        "      Console.WriteLine(\"null\"); "
        "    else "
        "      Console.WriteLine(\"NOTNULL\"); "
        "    end if; "
        "    return 0; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, "null\n");
}

// =====================================================================
// fix #11366 ROUND 2 / §11.7 / §22.7 — a STATIC class satisfies neither
// arm
// =====================================================================

// §22.7: "A `static` class declares no constructors and is not instantiable
// (§11.7), so it has none" — so it has no implicit parameterless
// constructor either (§22.7's implicit constructor is a class's OWN), and
// §11.7: "A static class may not be instantiated: `new` on a static class is
// a compile error." A static class therefore satisfies NEITHER arm of the
// §14.2 row; the constructor scan used to answer "yes" for it (it finds no
// constructor and concludes "implicit default ctor").
//
// RED without the fix: the substitution was ADMITTED, so the program compiled
// and the generic body's `new T()` produced nothing usable.
BEZEL_TEST(where_new_constraint_new_11366,
           where_new_rejects_static_class_spec_11_7_22_7) {
    expectNewConstraintRejected(
        std::string("module M; import System; "
                    "public static class StaticCls "
                    "  public static method N(): int => 1; "
                    "end StaticCls; ") + kG +
        "  public static method Main(): int "
        "    var t := G<StaticCls>(); "
        "    Console.WriteLine(\"ok\"); "
        "    return 0; "
        "  end Main; "
        "end Program;");
}

// =====================================================================
// fix #11366 ROUND 2 / §37.8 / §17.11 — a FUNCTION type satisfies neither
// arm
// =====================================================================

// §37.8: "Function-typed values ... None of them is a class" — so a function
// type names no constructor for `new T()` to call — and a function value has
// no zero (§17.11), so it is not a value type either. The kind used to fall
// through to the unconditional defer, which ADMITTED it.
//
// RED without the fix: the substitution was ADMITTED, so the program compiled
// and the generic body's `new T()` produced a null reference the program
// then called through.
BEZEL_TEST(where_new_constraint_new_11366,
           where_new_rejects_function_type_spec_37_8_17_11) {
    expectNewConstraintRejected(
        std::string("module M; import System; ") + kG +
        "  public static method Main(): int "
        "    var t := G<(int) -> int>(); "
        "    Console.WriteLine(\"ok\"); "
        "    return 0; "
        "  end Main; "
        "end Program;");
}
