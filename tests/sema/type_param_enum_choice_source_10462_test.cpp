// Regression tests for issue #10462 — an ENUM or CHOICE source at a BARE
// type-parameter target was ACCEPTED at every conversion site, where the
// class/record sibling was already rejected.
//
// THE DEFECT. `checkAssignable`'s #5469 arm — the rule that rejects a
// CONCRETE source at a BARE type-parameter target — fired only when the
// source's declaration was a `Class` or a `Record`. §5.1's implicit-
// conversion list is CLOSED and names a type parameter only as the SOURCE of
// a conversion, so no row converts a concrete class, a record, an ENUM or a
// CHOICE to a bare type parameter — but the arm's TRIGGER SET named only the
// first two. An enum or a choice source was therefore ADMITTED, and the arm
// did not fire even at the local-variable site, where it fires for the
// class/record sibling.
//
// THE FOUR SITES (all four are exercised below):
//
//   (a) the LOCAL VARIABLE — `var y: T := Color.Green;`. The local-variable
//       site has no §14.1 deferral, so the #5469 arm runs here — but only
//       for a class/record source.
//
//   (b) the CLASS FIELD initializer — `public V: T := Color.Green;` in
//       `class Box<T>`. §14.1's deferral (#2926) skips the whole
//       `checkAssignable` call when the target mentions an unsubstituted
//       type parameter, and a bare `T` mentions one, so the arm never ran
//       there at all (#10453, the SITE half of this rule).
//
//   (c) the OPTIONAL-PARAMETER default (§22.5) — `method F<T>(z: T :=
//       Color.Green): T`.
//
//   (d) the AUTO-PROPERTY initializer — `public property P: T :=
//       Color.Green;`.
//
// MEASURED on the pre-fix compiler (the lane's base `r30-c1` @ `dd0381abb`):
// every one of the four programs compiled CLEAN (rc=0). The class/record
// sibling was rejected at each of the four sites (rc=1) — the contrast the
// issue reports.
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
// There is no row whose SOURCE is a concrete type and whose TARGET is a type
// parameter, so `Color` → `T` has no §5.1 conversion path. A constraint
// ADMITS substitutions (§14.2's table) and creates NO conversion, and §3.6
// rule 2 decides where the initializer is checked — "A generic body
// type-checks under the weakest assumption its constraints establish" — so
// the initializer must be assignable to EVERY admitted substitution, and an
// enum is not one of them under `notnull` (an `int` is admitted too), nor
// under `value` (an `int` is admitted too), nor under `class` (no enum is a
// class), nor under an interface or a class bound (a conforming class is
// admitted too). A choice is not one of them under `notnull` or `value` (an
// `int` is admitted too), nor under `class` (no choice is a class), nor
// under an interface or a class bound (a conforming class is admitted too) —
// and §35.10 records that no choice is defaultable at all, so `default(T)`
// is no remedy for a choice either.
//
// §22.5 "Permitted default-value expressions" requires the default-value
// expression to be "type-compatible with the parameter's declared type", and
// the §5.1 conversion rule is what decides that compatibility — the same
// `checkAssignable` every other §5.1 conversion site runs (the reading
// #2925 established, and the one the compiler implements at every other
// site). §22.8 "Field initializers" and §23.1 "Auto-properties" are the two
// other sites this file exercises.
//
// ORACLE. Each row asserts rejection AND the #5469 arm's own wording AND
// the site's own phrase AND the source type's own name, so a row cannot pass
// on an unrelated rejection. Every row is RED on the pre-fix compiler, where
// the programs compile clean.
//
// Cite: spec §5.1 (implicit conversions — the closed list; a type parameter
// appears only as the SOURCE of a conversion), §3.6 rule 2 (a generic body
// type-checks under the weakest assumption its constraints establish), §14.2
// (constraints — the constraint table), §22.5 (*Permitted default-value
// expressions*), §22.8 (*Field initializers*), §23.1 (*Auto-properties*),
// §35.10 (*Choices: default with*), v0.361. Related: #5469 (the arm that
// decides this rule at the local-variable site), #10453 (the SITE half of
// this rule — the three initializer sites never reach the arm), #4810 (the
// primitive sibling arm), #8639 (the constraint gate), #2926 (the §14.1
// deferral this fix reaches through), #7113 (the enum-to-underlying-integer
// asymmetry — a different §5.1 row).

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
constexpr const char* kArmWording =
    "is not implicitly convertible to the type parameter";

// The #5469 arm's rule clause — the §5.1 sentence that decides the shape.
// fix #10462 (§5.1, §3.6 rule 2, §14.2, v0.361): the clause names a
// CONCRETE TYPE, because the arm's trigger set covers every concrete kind —
// a class, a record, an enum and a choice — not only a class and a record.
constexpr const char* kRuleClause =
    "§5.1 lists no conversion from a concrete type to a bare "
    "type parameter";

// The LOCAL-VARIABLE site's own `what`.
constexpr const char* kInitializerForLocal = "the initializer for `";

// The FIELD site's own `what`.
constexpr const char* kInitializerForField = "initializer for field";

// The AUTO-PROPERTY site's own `what`.
constexpr const char* kInitializerForProperty = "initializer for property";

// The §22.5 site's own `what` — the default value of a PARAMETER. A row
// that pinned only the general arm would also pass on the local-variable
// diagnostic, so the site's own phrase is pinned too.
constexpr const char* kDefaultValueOfParameter = "default value of parameter";

// True when the program is REJECTED and the rejection carries the #5469
// arm's wording, its rule clause, the source type's own name, and the
// site's own phrase.
bool rejectedAtSite(const std::string& program, const char* sitePhrase,
                    const char* sourceTypeName) {
    auto r = runAot(program);
    if (r.ran) return false;
    for (const auto& d : r.diagnostics.diagnostics()) {
        if (d.severity != bezel::Severity::Error) continue;
        if (d.message.find(kArmWording) == std::string::npos) continue;
        if (d.message.find(kRuleClause) == std::string::npos) continue;
        if (d.message.find(std::string("the type `") + sourceTypeName + "`") ==
            std::string::npos)
            continue;
        if (d.message.find(sitePhrase) == std::string::npos) continue;
        return true;
    }
    return false;
}

}  // namespace

// ═════════ Reject rows ════════════════════════════════════════════════════

// (a) The LOCAL-VARIABLE site — the issue's own (b) shape, the site where
// the class/record sibling IS rejected and the enum sibling was NOT.
//
// MEASURED on the pre-fix compiler: the program compiled clean. This row
// FAILS there.
BEZEL_TEST(type_param_enum_choice_source_10462,
           local_var_enum_source_rejected_spec_5_1) {
    BEZEL_EXPECT_TRUE(rejectedAtSite(
        R"BZ(
module Conf;
public enum Color
  Red,
  Green;
end Color;
public class Holder
  public method F<T>(): T
    var y: T := Color.Green;
    return y;
  end F;
end Holder;
public class Program
  public static method Main(): int
    var h := new Holder();
    var p := h.F<int>();
    Console.WriteLine(p);
    return 0;
  end Main;
end Program;
)BZ",
        kInitializerForLocal, "Color"));
}

// (a) again, with a CHOICE source — the issue's m19 shape. §35.10: no
// choice is defaultable, so `default(T)` is no remedy for a choice either,
// and §5.1 names no row that converts a choice to a bare type parameter.
//
// MEASURED on the pre-fix compiler: the program compiled clean. This row
// FAILS there.
BEZEL_TEST(type_param_enum_choice_source_10462,
           local_var_choice_source_rejected_spec_5_1) {
    BEZEL_EXPECT_TRUE(rejectedAtSite(
        R"BZ(
module Conf;
public choice Opt
  Some(n: int),
  None;
end Opt;
public class Holder
  public method F<T>(): T
    var y: T := Opt.None;
    return y;
  end F;
end Holder;
public class Program
  public static method Main(): int
    return 0;
  end Main;
end Program;
)BZ",
        kInitializerForLocal, "Opt"));
}

// (b) The CLASS FIELD initializer — the issue's own (a) shape. This is the
// silent type confusion the issue reports: at `Box<Point>` the enum's payload
// landed in the record's FIRST WORD.
//
// MEASURED on the pre-fix compiler: the program compiled clean, and at
// `Box<Point>` the program printed `1` and `0` — the enum's value read out
// of the record's first field. This row FAILS there.
BEZEL_TEST(type_param_enum_choice_source_10462,
           class_field_enum_source_rejected_spec_5_1) {
    BEZEL_EXPECT_TRUE(rejectedAtSite(
        R"BZ(
module Conf;
public enum Color
  Red,
  Green;
end Color;
public record Point(X: int, Y: int);
public class Box<T>
  public V: T := Color.Green;
end Box;
public class Program
  public static method Main(): int
    var b := new Box<Point>();
    Console.WriteLine(b.V.X);
    Console.WriteLine(b.V.Y);
    return 0;
  end Main;
end Program;
)BZ",
        kInitializerForField, "Color"));
}

// (b) again, with a CHOICE source — the issue's m20 shape.
//
// MEASURED on the pre-fix compiler: the program compiled clean. This row
// FAILS there.
BEZEL_TEST(type_param_enum_choice_source_10462,
           class_field_choice_source_rejected_spec_5_1) {
    BEZEL_EXPECT_TRUE(rejectedAtSite(
        R"BZ(
module Conf;
public choice Opt
  Some(n: int),
  None;
end Opt;
public class Box<T>
  public V: T := Opt.None;
end Box;
public class Program
  public static method Main(): int
    return 0;
  end Main;
end Program;
)BZ",
        kInitializerForField, "Opt"));
}

// (c) The OPTIONAL-PARAMETER DEFAULT (§22.5) — the issue's own (c) shape.
//
// MEASURED on the pre-fix compiler: the program compiled clean, and at
// `Holder.F<int>()` the program printed `1` — the enum's value read out of
// an `int` slot. This row FAILS there.
BEZEL_TEST(type_param_enum_choice_source_10462,
           optional_param_default_enum_source_rejected_spec_5_1) {
    BEZEL_EXPECT_TRUE(rejectedAtSite(
        R"BZ(
module Conf;
public enum Color
  Red,
  Green;
end Color;
public class Holder
  public static method F<T>(z: T := Color.Green): T
    return z;
  end F;
  public static method Main(): int
    var p := Holder.F<int>();
    Console.WriteLine(p);
    return 0;
  end Main;
end Holder;
)BZ",
        kDefaultValueOfParameter, "Color"));
}

// (c) again, with a CHOICE source.
//
// MEASURED on the pre-fix compiler: the program compiled clean. This row
// FAILS there.
BEZEL_TEST(type_param_enum_choice_source_10462,
           optional_param_default_choice_source_rejected_spec_5_1) {
    BEZEL_EXPECT_TRUE(rejectedAtSite(
        R"BZ(
module Conf;
public choice Opt
  Some(n: int),
  None;
end Opt;
public class Holder
  public static method F<T>(z: T := Opt.None): T
    return z;
  end F;
  public static method Main(): int
    return 0;
  end Main;
end Holder;
)BZ",
        kDefaultValueOfParameter, "Opt"));
}

// (d) The AUTO-PROPERTY initializer — the issue's (c) second shape, the
// same defect as (b) at the auto-property spelling.
//
// MEASURED on the pre-fix compiler: the program compiled clean. This row
// FAILS there.
BEZEL_TEST(type_param_enum_choice_source_10462,
           auto_property_enum_source_rejected_spec_5_1) {
    BEZEL_EXPECT_TRUE(rejectedAtSite(
        R"BZ(
module Conf;
public enum Color
  Red,
  Green;
end Color;
public class Box<T>
  public property P: T := Color.Green;
end Box;
public class Program
  public static method Main(): int
    var b := new Box<int>();
    Console.WriteLine(b.P);
    return 0;
  end Main;
end Program;
)BZ",
        kInitializerForProperty, "Color"));
}

// (d) again, with a CHOICE source.
//
// MEASURED on the pre-fix compiler: the program compiled clean. This row
// FAILS there.
BEZEL_TEST(type_param_enum_choice_source_10462,
           auto_property_choice_source_rejected_spec_5_1) {
    BEZEL_EXPECT_TRUE(rejectedAtSite(
        R"BZ(
module Conf;
public choice Opt
  Some(n: int),
  None;
end Opt;
public class Box<T>
  public property P: T := Opt.None;
end Box;
public class Program
  public static method Main(): int
    return 0;
  end Main;
end Program;
)BZ",
        kInitializerForProperty, "Opt"));
}

// (a) again, with the CONSTRAINT `where T: value` — the constraint admits
// substitutions (§14.2); it does not create a conversion (§5.1), and §3.6
// rule 2's "weakest assumption" then requires the initializer to be
// assignable to EVERY admitted substitution — and under `value` an `int` is
// admitted too, so an enum is not one of them. The #5469 arm was never
// constraint-gated (the local-variable site rejects the class/record sibling
// under every constraint kind), so this shape must reject as well.
//
// MEASURED on the pre-fix compiler: the program compiled clean. This row
// FAILS there.
BEZEL_TEST(type_param_enum_choice_source_10462,
           constrained_local_var_enum_source_rejected_spec_5_1) {
    BEZEL_EXPECT_TRUE(rejectedAtSite(
        R"BZ(
module Conf;
public enum Color
  Red,
  Green;
end Color;
public class Holder
  public method F<T>(): T where T: value
    var y: T := Color.Green;
    return y;
  end F;
end Holder;
public class Program
  public static method Main(): int
    return 0;
  end Main;
end Program;
)BZ",
        kInitializerForLocal, "Color"));
}

// (b) again, with the CONSTRAINT `where T: value` on the enclosing type —
// the same ground as the constrained local-variable row above.
//
// MEASURED on the pre-fix compiler: the program compiled clean. This row
// FAILS there.
BEZEL_TEST(type_param_enum_choice_source_10462,
           constrained_class_field_enum_source_rejected_spec_5_1) {
    BEZEL_EXPECT_TRUE(rejectedAtSite(
        R"BZ(
module Conf;
public enum Color
  Red,
  Green;
end Color;
public class Box<T> where T: value
  public V: T := Color.Green;
end Box;
public class Program
  public static method Main(): int
    return 0;
  end Main;
end Program;
)BZ",
        kInitializerForField, "Color"));
}
