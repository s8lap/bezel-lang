// Issue #10738: the §12.7/§17.4 own-type rule of a type test is enforced for
// PRIMITIVES but not for VALUE BUILTINS.
//
// Spec §12.7 (v0.361), *Type tests: `is`, `is not`, `as`*:
//
//   "Against a value type other than its own or its own nullable form that is
//    not a type parameter, a concrete value-typed operand is likewise a
//    compile error, as the §19.3 pattern naming another type is: its runtime
//    type is its static type (§8.2), so `i is long` over an `int`, `a is [4]int`
//    over a `[3]int` and `p as Q` over a record `Pt` could never succeed — `is`
//    tests the type, never whether the value would convert (§5.2). A test
//    naming the operand's own type is admitted: statically true (for `as`, the
//    value wrapped as `T?`), or, over the nullable form, the null test."
//
// and §17.4 (v0.361), *Type tests and ownership* — the same decision, reached
// through the `as` spelling.
//
// The value BUILTINS are RECORDS (stdlib §2.5 — DateTime / TimeSpan / DateOnly
// / TimeOnly, §2.6 — Guid, §6.1 — CancellationToken, §9.8 — Range, §10.0 —
// IntPtr / UIntPtr), so they are VALUE types; the compiler models them as a
// DECLARATION-LESS Named ref (#1463), which the rule's own predicate did not
// see. The defect: `g is DateTime` over a `Guid` was ADMITTED and answered
// `false` at runtime.
//
// Every row here is RED on the base and GREEN with the fix. The ADMITTING
// twins (an `Object` / interface operand against `DateTime`, a nullable
// `DateTime?` operand against its own type, a type pattern WITH a binding over
// an `Object` carrier) are base-green by design and live with the spec
// sentence under
// /var/tmp/bezel-scratch/r47-m19-sema-admit/probes/corpus-candidates/ , not
// here.

#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// True iff some reported ERROR carries the §12.7/§17.4 own-type diagnostic
// (pins THE rule, not just "some error").
bool rejectedByOwnTypeRule(const std::string& src) {
    auto r = runAot(src);
    for (const auto& d : r.diagnostics.diagnostics()) {
        if (d.severity != bezel::Severity::Error) continue;
        if (d.message.find("a concrete value-typed operand can only be tested") !=
            std::string::npos)
            return true;
    }
    return false;
}

// True iff some reported ERROR carries the §19.3 type-pattern half of the
// same decision (the pattern spelling of the rule).
bool rejectedByPatternRule(const std::string& src) {
    auto r = runAot(src);
    for (const auto& d : r.diagnostics.diagnostics()) {
        if (d.severity != bezel::Severity::Error) continue;
        if (d.message.find("naming a different value type") != std::string::npos)
            return true;
    }
    return false;
}

}  // namespace

// §12.7 (v0.361): the issue's own repro — a value builtin operand tested
// against ANOTHER value builtin. `Guid` is a record (stdlib §2.6) and
// `DateTime` is a record (stdlib §2.5), so the test could never succeed.
BEZEL_TEST(type_test_value_builtin_own_type_10738,
           guid_is_datetime_rejected) {
    BEZEL_EXPECT_TRUE(rejectedByOwnTypeRule(
        "module M; "
        "public class Program "
        "  public static method Main(): int "
        "    var g := Guid.NewGuid(); "
        "    Console.WriteLine(g is DateTime); "
        "    return 0; "
        "  end Main; "
        "end Program;"));
}

// §12.7 (v0.361): the NULLABLE FORM of the operand's own type is still a
// concrete value-typed operand — `h is DateTime` over a `Guid?` names a
// DIFFERENT value type and could never succeed either.
BEZEL_TEST(type_test_value_builtin_own_type_10738,
           nullable_guid_is_datetime_rejected) {
    BEZEL_EXPECT_TRUE(rejectedByOwnTypeRule(
        "module M; "
        "public class Program "
        "  public static method Main(): int "
        "    var g := Guid.NewGuid(); "
        "    var h: Guid? := g; "
        "    Console.WriteLine(h is DateTime); "
        "    return 0; "
        "  end Main; "
        "end Program;"));
}

// §17.4 (v0.361): the `as` spelling of the same decision — `g as DateTime`
// names a different value type and could never carry a value.
BEZEL_TEST(type_test_value_builtin_own_type_10738,
           guid_as_datetime_rejected) {
    BEZEL_EXPECT_TRUE(rejectedByOwnTypeRule(
        "module M; "
        "public class Program "
        "  public static method Main(): int "
        "    var g := Guid.NewGuid(); "
        "    var q := g as DateTime; "
        "    return 0; "
        "  end Main; "
        "end Program;"));
}

// §12.7 (v0.361): a PRIMITIVE operand against a value builtin target — the
// same "a different value type" decision, reached from the other side. `int`
// and `DateTime` are both value types, and the operand's runtime type is its
// static type (§8.2), so the test could never succeed.
BEZEL_TEST(type_test_value_builtin_own_type_10738,
           int_is_datetime_rejected) {
    BEZEL_EXPECT_TRUE(rejectedByOwnTypeRule(
        "module M; "
        "public class Program "
        "  public static method Main(): int "
        "    var i: int := 3; "
        "    Console.WriteLine(i is DateTime); "
        "    return 0; "
        "  end Main; "
        "end Program;"));
}

// §19.3 (v0.361): the type PATTERN shares ONE "different value type" decision
// with `is` / `as` (§12.7) — a value-typed scrutinee against a type pattern
// naming a different value type could never match.
BEZEL_TEST(type_test_value_builtin_own_type_10738,
           case_guid_against_datetime_pattern_rejected) {
    BEZEL_EXPECT_TRUE(rejectedByPatternRule(
        "module M; "
        "public class Program "
        "  public static method Main(): int "
        "    var g := Guid.NewGuid(); "
        "    case g of "
        "      var d: DateTime => do return 1; end, "
        "      _ => do return 9; end "
        "    end case; "
        "    return 0; "
        "  end Main; "
        "end Program;"));
}
