// Regression tests for issue #8687 — an OPTIONAL-PARAMETER DEFAULT VALUE
// (§22.5) whose type is a CONCRETE PRIMITIVE, at a parameter typed by a bare
// type parameter, was accepted and then miscompiled.
//
// The issue's repro (silent acceptance, then malformed IR):
//
//   public record Point(X: int, Y: int);
//   public class Holder
//     public static method F<T>(x: T, z: T := 5): T where T: value
//       return z;
//     end F;
//     public static method Main(): int
//       var p := Holder.F(new Point(1, 2));
//       …
//
// - Without the call (only the declaration), `bezelc` compiled clean — with
//   `where T: value` and also with an unconstrained `T`.
// - With the call: "Function return type does not match operand type of
//   return inst! ret i32 %4 … %record.Point = type { i32, i32 }", then
//   "codegen error: IR verification failed (malformed IR emitted)".
//
// SPEC (v0.361). §5.1 "Implicit conversions" lists the implicit conversions,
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
// parameter, so `int` → `T` has no §5.1 conversion path. The other two
// candidate paths fail too: constant narrowing needs "any integer type whose
// range contains its value" (§5.1) and a type parameter is not an integer
// type, and the numeric table widens to a CONCRETE integer type.
//
// §14.2's constraint table states what substitutions a constraint ADMITS
// (`notnull` admits "Non-nullable types only (value or reference)"; `value`
// admits "records, enums, choices …, primitives …, the unit type"; `class`
// admits "Non-nullable reference types only"; an interface bound admits the
// conforming types; a class bound admits "Non-nullable subtypes"). A
// constraint ADMITS substitutions; it does not create a conversion. §3.6
// rule 2 then decides where the initializer is checked: "A generic body
// type-checks under the weakest assumption its constraints establish" — so
// the default must be assignable to EVERY admitted substitution, and `int` is
// not one of them under `notnull` (a `string` is admitted too), nor under
// `value` (a record is admitted too), nor under `class` (no primitive is a
// class), nor under an interface or a class bound (a conforming class is
// admitted too).
//
// The constraint does NOT defer this check to the instantiation. §7.10's
// "operations that copy T … are checked at instantiation" is the COPY DEMAND
// (§7.10's next paragraph: "That check is not the `value` constraint's: it
// is a requirement of the body's use of any type parameter whose constraints
// admit a move-only substitution"), and `z: T := 5` is not an operation that
// copies a T — it copies an `int` INTO a T slot.
//
// §22.5 "Permitted default-value expressions": "A default-value expression
// must be type-compatible with the parameter's declared type" — and §5.1
// names itself as the rule default-argument typing uses: "Collection-literal
// element typing ([§15.4]) and default-argument typing use this same rule."
//
// THE SITE. The optional-parameter default is the FIFTH initializer site. The
// other four already reject this shape: the local variable (`var y: T := 5;`
// — #4810/#8639), the field initializer and the auto-property initializer
// (#4810/#8639), and the `??` right operand (#8596/#8639). The parameter
// default never reached the same `checkAssignable` arm, because the §14.1
// deferral #2926 introduced for it (`mentionsUnsubstitutedTypeParam`) skips
// the WHOLE check whenever the parameter's declared type mentions an
// unsubstituted type parameter — and a bare `T` mentions one.
//
// §14.1's deferral has NO mechanism for the FORWARD direction (a concrete
// source into a bare type-parameter target): the body is not re-checked at
// the instantiation, so nothing catches it later. MEASURED on r30-c1
// (3733d7373): the declaration compiled clean, constrained or not, and the
// CALL emitted the malformed IR above.
//
// ORACLE. The four reject rows assert rejection AND the diagnostic's own
// wording, so a row cannot pass on an unrelated rejection. They FAIL on the
// pre-fix compiler, where the programs compile clean (and the called ones
// fail in codegen with the malformed-IR report instead).
//
// The two ACCEPT rows below are the suite's NAMED BOUNDARY CONTROLS: they
// are green on the base and on the fix, and each is RED under a named wrong
// fix (see the commit body). Every other admitting twin of this shape is a
// corpus candidate under the lane's probe directory, not a gtest row.
//
// Cite: spec §5.1 (implicit conversions — the closed list, constant
// narrowing; default-argument typing), §3.6 rule 2 (a generic body type-checks
// under the weakest assumption its constraints establish), §14.2 (constraints;
// *Dispatched generic methods* — "Requirements are decided at the body"),
// §22.5 (*Permitted default-value expressions* — "type-compatible with the
// parameter's declared type"), §7.10 (the copy demand), §17.11 (`default(T)`),
// v0.361. Related: #4810 (the local-variable/field arm), #8639 (the
// constraint gate), #5469 (the class/record sibling arm), #2926 (the §14.1
// deferral this fix narrows), #8596 (the `??` right operand).

#include "support/aot_support.hpp"  // runAot
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::runAot;

namespace {

// The GENERAL `checkAssignable` arm's wording — the #4916 split's NEW
// wording, which names the SOURCE type and cites §3.6 rule 2. Distinctive
// substring; the arm fires at every §5.1 conversion site (local var,
// argument, return, assignment, the `??` right operand, and — as of this
// fix — the optional-parameter default).
constexpr const char* kGeneralArmWording =
    "does not implicitly convert to the type parameter";

// The §22.5 site's own `what` — the default value of a PARAMETER. A row that
// pinned only the general lead would also pass on the local-variable
// diagnostic, so the site's own phrase is pinned too.
constexpr const char* kDefaultValueOfParameter = "default value of parameter";

// The #8639 constrained tail: the reason the constraint does not supply the
// conversion. A row that pinned only the lead would also pass on the
// pre-#8639 wording, so the tail is pinned too.
constexpr const char* kConstrainedTail =
    "lists no conversion from a concrete type to a type parameter";

// True when the program is REJECTED and the rejection carries the general
// arm's wording AND the §22.5 default-value-of-parameter phrase.
bool rejectedAtDefaultValueSite(const std::string& program) {
    auto r = runAot(program);
    if (r.ran) return false;
    for (const auto& d : r.diagnostics.diagnostics()) {
        if (d.severity != bezel::Severity::Error) continue;
        if (d.message.find(kGeneralArmWording) == std::string::npos) continue;
        if (d.message.find(kDefaultValueOfParameter) == std::string::npos)
            continue;
        return true;
    }
    return false;
}

// True when the program is REJECTED at the §22.5 default-value site with the
// general arm's wording AND the #8639 constrained tail.
bool rejectedAtDefaultValueSiteConstrained(const std::string& program) {
    auto r = runAot(program);
    if (r.ran) return false;
    for (const auto& d : r.diagnostics.diagnostics()) {
        if (d.severity != bezel::Severity::Error) continue;
        if (d.message.find(kGeneralArmWording) == std::string::npos) continue;
        if (d.message.find(kDefaultValueOfParameter) == std::string::npos)
            continue;
        if (d.message.find(kConstrainedTail) == std::string::npos) continue;
        return true;
    }
    return false;
}

}  // namespace

// ═════════ Reject rows ════════════════════════════════════════════════════

// The issue's own repro: a `where T: value` type parameter with a primitive
// default value. On the pre-fix compiler this compiled clean (the §14.1
// deferral skipped the whole check), so this row FAILS there.
BEZEL_TEST(type_param_default_param_8687,
           constrained_type_param_default_primitive_rejected_spec_5_1) {
    BEZEL_EXPECT_TRUE(rejectedAtDefaultValueSiteConstrained(R"BZ(
module Conf;
public record Point(X: int, Y: int);
public class Holder
  public static method F<T>(x: T, z: T := 5): T where T: value
    return z;
  end F;
  public static method Main(): int
    var p := Holder.F(new Point(1, 2));
    Console.WriteLine(p.X);
    Console.WriteLine(p.Y);
    return 0;
  end Main;
end Holder;
)BZ"));
}

// The SAME shape with an UNCONSTRAINED type parameter — the issue records
// that it is accepted too ("With `where T: value` and also with an
// unconstrained `T`"). §5.1's conversion list is closed and names a type
// parameter only as a SOURCE, so the constraint's presence is irrelevant to
// whether the conversion EXISTS.
BEZEL_TEST(type_param_default_param_8687,
           unconstrained_type_param_default_primitive_rejected_spec_5_1) {
    BEZEL_EXPECT_TRUE(rejectedAtDefaultValueSite(R"BZ(
module Conf;
public record Point(X: int, Y: int);
public class Holder
  public static method F<T>(x: T, z: T := 5): T
    return z;
  end F;
  public static method Main(): int
    var p := Holder.F(new Point(1, 2));
    Console.WriteLine(p.X);
    Console.WriteLine(p.Y);
    return 0;
  end Main;
end Holder;
)BZ"));
}

// The CLASS-level type parameter — the enclosing type's own `T`, not a
// method's. The §14.1 deferral's property ("the declared type mentions an
// unsubstituted type parameter") holds for the enclosing type's parameters
// just as for a method's, so this site was skipped too.
BEZEL_TEST(type_param_default_param_8687,
           class_level_type_param_default_primitive_rejected_spec_5_1) {
    BEZEL_EXPECT_TRUE(rejectedAtDefaultValueSite(R"BZ(
module Conf;
public class Box<T>
  public method F(z: T := 5): int
    return 0;
  end F;
end Box;
public class Program
  public static method Main(): int
    var b := new Box<int>();
    return 0;
  end Main;
end Program;
)BZ"));
}

// A STRING source, not an integer — the §5.1 list is closed, so the
// rejection is not an integer-width artefact: `string` is a primitive and
// no row converts a primitive to a type parameter.
BEZEL_TEST(type_param_default_param_8687,
           string_default_primitive_into_type_param_rejected_spec_5_1) {
    BEZEL_EXPECT_TRUE(rejectedAtDefaultValueSite(R"BZ(
module Conf;
public class Box<T>
  public method F(z: T := "abc"): int
    return 0;
  end F;
end Box;
public class Program
  public static method Main(): int
    var b := new Box<int>();
    return 0;
  end Main;
end Program;
)BZ"));
}

// ═════════ Named boundary controls (green on BOTH arms) ═══════════════════
// These two rows are the suite's named controls: each is green on the base
// and on the fix, and each is RED under the wrong fix the commit body names.
// Every other admitting twin of this shape is a corpus candidate under the
// lane's probe directory (`corpus-candidates/`), not a gtest row.

// CONTROL 1 — the #2926 FUNCTION-source twin. The §14.1 deferral this fix
// NARROWS must keep protecting this shape: a parameter whose declared type
// is a bare type parameter, defaulted by a value of FUNCTION type, is
// well-typed at its instantiation (`Box<(int) -> int>` makes
// `z: U := Box<U>.Noop` well-typed), and the deferral is what keeps the
// declaration from reaching `checkAssignable`'s Function→non-Function arm.
// WRONG FIX CAUGHT: dropping the deferral at this site wholesale (the
// over-broad reading of #8687) would reject this row — the same false
// reject #2926 measured at the FIELD site. MEASURED on the base and on the
// fix: this program is admitted (rc=0) at both.
BEZEL_TEST(type_param_default_param_8687,
           func_source_default_into_type_param_still_accepted_spec_14_1) {
    auto r = runAot(R"BZ(
module Conf;
public class Box<U>
  public static method Noop(x: int): int
    return x;
  end Noop;
  public method F(z: U := Box<U>.Noop): int
    return 0;
  end F;
end Box;
public class Program
  public static method Main(): int
    var b := new Box<(int) -> int>();
    return 0;
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
}

// CONTROL 2 — the legal spelling the diagnostic itself recommends:
// `z: T := default(T)`. §17.11 gives `default(T)` the type `T`, so it is
// compatible with the parameter's declared type (§22.5) by identity, and it
// is the remedy the rejection names ("use a `default(T)` expression"). The
// fix's gate fires only for a CONCRETE PRIMITIVE source, so it does not
// touch this one.
// WRONG FIX CAUGHT: a gate that fired at ANY source into a bare
// type-parameter target (or one that rejected the remedy its own diagnostic
// recommends) would reject this row. MEASURED on the base and on the fix:
// this program is admitted (rc=0) at both.
BEZEL_TEST(type_param_default_param_8687,
           default_typed_expression_into_type_param_param_accepted_spec_17_11) {
    auto r = runAot(R"BZ(
module Conf;
public class Box<T>
  public method F(z: T := default(T)): int
    return 0;
  end F;
end Box;
public class Program
  public static method Main(): int
    var b := new Box<int>();
    return 0;
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
}
