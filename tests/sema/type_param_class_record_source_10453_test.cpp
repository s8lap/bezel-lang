// Regression tests for issue #10453 — a CONCRETE CLASS/RECORD source at a
// BARE type-parameter target was ACCEPTED at three initializer sites, where
// the local-variable site already rejects it.
//
// THE DEFECT. §14.1's deferral (`mentionsUnsubstitutedTypeParam`) makes the
// three sites below SKIP the whole `checkAssignable` call whenever the
// target's declared type mentions an unsubstituted type parameter — and a
// bare `T` mentions one. `checkAssignable`'s #5469 arm (a concrete
// class/record source into a bare type parameter) therefore never ran at
// those three sites, although it runs — and rejects — at the local-variable
// site, which has no such deferral.
//
// THE THREE SITES (all three are exercised below):
//
//   (a) the OPTIONAL-PARAMETER DEFAULT (§22.5) — `method F<T>(z: T := new
//       Point(3, 4)): T`. The declaration compiled clean; the CALL at
//       `Holder.F<int>()` then emitted MALFORMED IR ("Function return type
//       does not match operand type of return inst! ret %record.Point %2 /
//       i32"), then "codegen error: IR verification failed (malformed IR
//       emitted)".
//
//   (b) the CLASS FIELD initializer — `public V: T := new Point(7, 9);` in
//       `class Box<T>`. The declaration compiled clean; at `Box<int>` the
//       record was stored into an `int` slot, and the program read the
//       record's FIRST FIELD (`7`) as the `int` — a silent type confusion
//       (§5.1).
//
//   (c) the AUTO-PROPERTY initializer — `public property P: T := new
//       Point(7, 9);` — the same shape as (b).
//
// SPEC (v0.361). §5.1 "Implicit conversions" lists the implicit conversions
// and its reference-conversion list names a type parameter ONLY as the SOURCE
// of a conversion:
//
//   "**Reference conversions.** The following conversions are implicit …
//    - identity: every type converts to itself;
//    - class to base class, transitively, up to `Object`;
//    - **any type to `Object`** …
//    - a type to an interface it implements or conforms to …
//    - interface to extended interface, directly or transitively;
//    - **a type parameter to an interface or class its constraints guarantee
//      conformance to** (§14.2) …
//    - the variance-induced conversions of §12.9 …"
//
// There is no row whose SOURCE is a concrete class/record and whose TARGET is
// a type parameter, so `Point` → `T` has no §5.1 conversion path. A
// constraint ADMITS substitutions (§14.2's table) and creates NO conversion,
// and §3.6 rule 2 decides where the initializer is checked — "A generic body
// type-checks under the weakest assumption its constraints establish" — so
// the initializer must be assignable to EVERY admitted substitution, and a
// record is not one of them under `notnull` (an `int` is admitted too), nor
// under `value` (an `int` is admitted too), nor under `class` (no record is
// a class), nor under an interface or a class bound (a conforming class is
// admitted too).
//
// §22.5 "Permitted default-value expressions" requires the default-value
// expression to be "type-compatible with the parameter's declared type", and
// the §5.1 conversion rule is what decides that compatibility — the same
// `checkAssignable` every other §5.1 conversion site runs (the reading
// #2925 established, and the one the compiler implements at every other
// site). §22.8 "Field initializers" and §23.1 "Auto-properties" are the two
// other sites this file exercises.
//
// THE LOCAL-VARIABLE SITE already applies exactly this rule — its own
// wording, from the #5469 arm:
//
//   var y: T := new Point(1, 2);
//   → the initializer for `y` has a type that is not implicitly convertible
//     to the target type (§5.1): the type `Point` is not implicitly
//     convertible to the type parameter `T` — §5.1 lists no conversion from a
//     concrete class or record to a bare type parameter; constrain `T` to the
//     class or an interface it implements, or construct the target type
//     directly
//
// so the three sites were inconsistent with a rule the compiler already
// enforces elsewhere, and the inconsistency was observable as malformed IR
// (a) and as a silent wrong value (b).
//
// ORACLE. Each row asserts rejection AND the #5469 arm's own wording AND
// the site's own phrase, so a row cannot pass on an unrelated rejection (the
// field site, for one, also carries an §28.5 ownership diagnostic for a
// class source). Every row is RED on the pre-fix compiler, where the
// programs compile clean (and the called ones fail in codegen with the
// malformed-IR report instead).
//
// Cite: spec §5.1 (implicit conversions — the closed list; a type parameter
// appears only as the SOURCE of a conversion), §3.6 rule 2 (a generic body
// type-checks under the weakest assumption its constraints establish), §14.2
// (constraints — the constraint table; *Dispatched generic methods* —
// "Requirements are decided at the body"), §22.5 (*Permitted default-value
// expressions*), §22.8 (*Field initializers*), §23.1 (*Auto-properties*),
// v0.361. Related: #5469 (the arm that decides this rule at the
// local-variable site), #4810 (the primitive sibling arm and the field /
// auto-property arms), #8639 (the constraint gate), #2926 (the §14.1
// deferral this fix narrows), #8687 (the primitive source at the
// optional-parameter default site).

#include "support/aot_support.hpp"  // runAot
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::runAot;

namespace {

// The #5469 arm's own wording — the phrase that names the SOURCE type and
// the type parameter. Distinctive: the #4916 wording for the PRIMITIVE
// sibling arm says "does not implicitly convert to the type parameter", and
// this one says "is not implicitly convertible to the type parameter", so a
// row that pinned only a shared fragment could not tell the two arms apart.
constexpr const char* kClassRecordArmWording =
    "is not implicitly convertible to the type parameter";

// The #5469 arm's rule clause — the §5.1 sentence that decides the shape.
// fix #10462 (§5.1, §3.6 rule 2, §14.2, v0.361): the clause now names a
// CONCRETE TYPE, because the arm's trigger set covers every concrete kind —
// a class, a record, an enum and a choice — not only a class and a record.
constexpr const char* kClassRecordRuleClause =
    "§5.1 lists no conversion from a concrete type to a bare "
    "type parameter";

// The §22.5 site's own `what` — the default value of a PARAMETER. A row
// that pinned only the general arm would also pass on the local-variable
// diagnostic, so the site's own phrase is pinned too.
constexpr const char* kDefaultValueOfParameter = "default value of parameter";

// The FIELD site's own `what`.
constexpr const char* kInitializerForField = "initializer for field";

// The AUTO-PROPERTY site's own `what`.
constexpr const char* kInitializerForProperty = "initializer for property";

// True when the program is REJECTED and the rejection carries the #5469
// arm's wording, its rule clause, and the site's own phrase.
bool rejectedAtSite(const std::string& program, const char* sitePhrase) {
    auto r = runAot(program);
    if (r.ran) return false;
    for (const auto& d : r.diagnostics.diagnostics()) {
        if (d.severity != bezel::Severity::Error) continue;
        if (d.message.find(kClassRecordArmWording) == std::string::npos)
            continue;
        if (d.message.find(kClassRecordRuleClause) == std::string::npos)
            continue;
        if (d.message.find(sitePhrase) == std::string::npos) continue;
        return true;
    }
    return false;
}

}  // namespace

// ═════════ Reject rows ════════════════════════════════════════════════════

// (a) The OPTIONAL-PARAMETER DEFAULT (§22.5) — the issue's own repro, with
// an UNCONSTRAINED method-level type parameter.
//
// MEASURED on the pre-fix compiler: the program compiled clean, and the
// CALL at `Holder.F<int>()` failed in codegen with "Function return type
// does not match operand type of return inst! ret %record.Point %2 / i32"
// and "codegen error: IR verification failed (malformed IR emitted)". This
// row asserts the DECLARATION is rejected, so it FAILS on the pre-fix
// compiler (where the declaration is accepted).
BEZEL_TEST(type_param_class_record_source_10453,
           optional_param_default_class_record_source_rejected_spec_5_1) {
    BEZEL_EXPECT_TRUE(rejectedAtSite(R"BZ(
module Conf;
public record Point(X: int, Y: int);
public class Holder
  public static method F<T>(z: T := new Point(3, 4)): T
    return z;
  end F;
  public static method Main(): int
    var p := Holder.F<int>();
    Console.WriteLine(p);
    return 0;
  end Main;
end Holder;
)BZ", kDefaultValueOfParameter));
}

// (a) again, with the CONSTRAINT `where T: value` — the issue's p05/q18
// shape. A constraint ADMITS substitutions (§14.2); it does not create a
// conversion (§5.1), and §3.6 rule 2's "weakest assumption" then requires
// the default to be assignable to EVERY admitted substitution — and under
// `value` a record is admitted too, so a record is not one of them. The
// #5469 arm was never constraint-gated (the local-variable site rejects
// this shape under every constraint kind), so this row must reject as well.
//
// MEASURED on the pre-fix compiler: the program compiled clean (constrained
// or not). This row FAILS there.
BEZEL_TEST(type_param_class_record_source_10453,
           constrained_optional_param_default_class_record_source_rejected_spec_5_1) {
    BEZEL_EXPECT_TRUE(rejectedAtSite(R"BZ(
module Conf;
public record Point(X: int, Y: int);
public class Holder
  public static method F<T>(z: T := new Point(3, 4)): T where T: value
    return z;
  end F;
  public static method Main(): int
    var p := Holder.F<Point>();
    Console.WriteLine(p.X);
    return 0;
  end Main;
end Holder;
)BZ", kDefaultValueOfParameter));
}

// (b) The CLASS FIELD initializer — the issue's own repro, read back as an
// `int` at `Box<int>`.
//
// MEASURED on the pre-fix compiler: the program compiled clean and PRINTED
// `7` — the record's first field, read out of an `int` slot (a silent type
// confusion, §5.1). This row asserts the DECLARATION is rejected, so
// it FAILS on the pre-fix compiler.
BEZEL_TEST(type_param_class_record_source_10453,
           class_field_class_record_source_rejected_spec_5_1) {
    BEZEL_EXPECT_TRUE(rejectedAtSite(R"BZ(
module Conf;
public record Point(X: int, Y: int);
public class Box<T>
  public V: T := new Point(7, 9);
end Box;
public class Program
  public static method Main(): int
    var b := new Box<int>();
    var i: int := b.V;
    Console.WriteLine(i);
    return 0;
  end Main;
end Program;
)BZ", kInitializerForField));
}

// (b) again, with the CONSTRAINT `where T: value` on the enclosing type.
// Same ground as the constrained parameter-default row above: the constraint
// admits substitutions, it creates no conversion.
//
// MEASURED on the pre-fix compiler: the program compiled clean. This row
// FAILS there.
BEZEL_TEST(type_param_class_record_source_10453,
           constrained_class_field_class_record_source_rejected_spec_5_1) {
    BEZEL_EXPECT_TRUE(rejectedAtSite(R"BZ(
module Conf;
public record Point(X: int, Y: int);
public class Box<T> where T: value
  public V: T := new Point(1, 2);
end Box;
public class Program
  public static method Main(): int
    return 0;
  end Main;
end Program;
)BZ", kInitializerForField));
}

// (c) The AUTO-PROPERTY initializer — the issue's third shape, the same
// defect as (b) at the auto-property spelling.
//
// MEASURED on the pre-fix compiler: the program compiled clean and printed
// `7`. This row FAILS there.
BEZEL_TEST(type_param_class_record_source_10453,
           auto_property_class_record_source_rejected_spec_5_1) {
    BEZEL_EXPECT_TRUE(rejectedAtSite(R"BZ(
module Conf;
public record Point(X: int, Y: int);
public class Box<T>
  public property P: T := new Point(7, 9);
end Box;
public class Program
  public static method Main(): int
    var b := new Box<int>();
    Console.WriteLine(b.P);
    return 0;
  end Main;
end Program;
)BZ", kInitializerForProperty));
}
