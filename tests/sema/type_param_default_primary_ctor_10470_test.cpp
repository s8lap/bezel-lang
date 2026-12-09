// Regression tests for issue #10470 — a PRIMARY-CONSTRUCTOR optional
// parameter (§22.10 / §22.5) whose type is a CONCRETE PRIMITIVE, at a
// parameter typed by a bare type parameter, was accepted and then
// miscompiled.
//
// The issue's repro:
//
//   class Box<T>(x: T, z: T := 5)
//   end Box;
//   // ... new Box<string>("a") ...
//
// MEASURED on r30-c1 (f49a3515d — the base that already carries the #8687
// fix): the compiler ACCEPTED the declaration and the construction, and the
// program SEGFAULTED at runtime (rc 139) after printing `a` — an `int` was
// stored into a `string` slot.
//
// THE SITE. §22.10 puts a primary-constructor parameter's `:= Expr` default
// in the class HEADER, and §22.5 "Permitted default-value expressions"
// requires the default-value expression to be "type-compatible with the
// parameter's declared type" — §5.1 names itself as the rule
// default-argument typing uses ("Collection-literal element typing
// ([§15.4]) and default-argument typing use this same rule").
//
// The METHOD / declared-constructor parameter default site has run that
// check since #8687 (v0.361, f49a3515d). The PRIMARY-CONSTRUCTOR site ran NO
// assignability check at all — only the #3750 owned-producer check — so the
// §22.10 twin of #8687's shape was admitted.
//
// A RECORD's positional list admits no default at all (A.3
// `PositionalField ::= Identifier ":" Type SerializedClause?` — the parser
// uses `parsePositionalFieldList` for a record and `parseParamList` for a
// class), so `record Rec<T>(x: T, z: T := 5)` is a PARSE error and there is
// no record-primary-ctor site to screen; and a DECLARED constructor's
// parameter defaults already run the #8687 check (they go through
// `runMethodBody`), so `constructor(x: T, z: T := 5)` was already rejected
// on the base. Both shapes are corpus candidates under the lane's probe
// directory, not gtest rows.
//
// SPEC (v0.361). §5.1's implicit-conversion list names a type parameter ONLY
// as the SOURCE of a conversion — there is no row whose source is a concrete
// type and whose target is a type parameter, so `int` → `T` has no §5.1
// conversion path. Constant narrowing needs "any integer type whose range
// contains its value" and a type parameter is not an integer type, and the
// numeric table widens to a CONCRETE integer type. A constraint ADMITS
// substitutions (§14.2) and creates no conversion, and §3.6 rule 2
// type-checks a body under the WEAKEST assumption its constraints establish —
// so the default must be assignable to EVERY admitted substitution, and `int`
// is not one of them under `notnull` (a `string` is admitted too), nor under
// `value` (a record is admitted too), nor under `class` (no primitive is a
// class), nor under an interface or a class bound (a conforming class is
// admitted too).
//
// THE WORDING. The rejection is the #8687 rejection, unchanged: the same site
// phrase ("the default value of parameter `z`") and the same general
// `checkAssignable` arm's text, so one rule, one needle. The gate is
// deliberately NARROW — a CONCRETE PRIMITIVE source into a BARE
// type-parameter target, the #4810 arm's own trigger set — so a source that
// is itself a type parameter (`z: T := x`), a `default(T)` (§17.11), or a
// concrete class/record (#5469) keeps the §14.1 deferral.
//
// ORACLE. The four reject rows assert rejection AND the diagnostic's own
// wording, so a row cannot pass on an unrelated rejection. They FAIL on the
// pre-fix compiler, where the programs compile clean (and the called one
// segfaults at runtime instead).
//
// The two ACCEPT rows below are the suite's NAMED BOUNDARY CONTROLS: they
// are green on the base and on the fix, and each is RED under a named wrong
// fix (see the commit body). The other admitting twins of this shape —
// `default(T)`, `T? := null`, a concrete-typed default in a generic class —
// are corpus candidates under the lane's probe directory
// (`probes/corpus-candidates/`), as the lane brief asks.
//
// Cite: spec §5.1 (implicit conversions — the closed list; default-argument
// typing), §3.6 rule 2 (a generic body type-checks under the weakest
// assumption its constraints establish), §14.2 (constraints), §22.5
// (*Permitted default-value expressions*), §22.10 (*Primary constructors*),
// §17.11 (`default(T)`), §11.6 (a nested type may not use the enclosing
// type's type parameters), v0.361. Related: #8687 (the method / declared
// -constructor parameter twin; the gate and the wording), #4810 (the
// local-variable / field arm), #8639 (the constraint tail), #5469 (the
// class / record sibling arm), #2926 (the §14.1 deferral this gate narrows),
// #3750 (the primary-ctor default's owned-producer check).

#include "support/aot_support.hpp"  // runAot
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::runAot;

namespace {

// The GENERAL `checkAssignable` arm's wording — the #4916 split's wording,
// which names the SOURCE type and cites §3.6 rule 2. Distinctive substring;
// the arm fires at every §5.1 conversion site (local var, argument, return,
// assignment, the `??` right operand, the optional-parameter default, and —
// as of this fix — the primary-constructor parameter default).
constexpr const char* kGeneralArmWording =
    "does not implicitly convert to the type parameter";

// The §22.5 site's own `what` — the default value of a PARAMETER. The SAME
// phrase the #8687 method site reports (one rule, one needle). A row that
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

// The issue's own shape: a CLASS primary constructor whose optional
// parameter is typed by the class's bare type parameter, defaulted with a
// concrete primitive. On the pre-fix compiler this compiled clean (the
// primary-ctor default site ran no assignability check at all), so this row
// FAILS there.
BEZEL_TEST(type_param_default_primary_ctor_10470,
           class_primary_ctor_type_param_default_primitive_rejected_spec_5_1) {
    BEZEL_EXPECT_TRUE(rejectedAtDefaultValueSite(R"BZ(
module Conf;
public class Box<T>(x: T, z: T := 5)
end Box;
public class Program
  public static method Main(): int
    return 0;
  end Main;
end Program;
)BZ"));
}

// The SAME shape with a `where T: value` constraint. §5.1's conversion list
// is closed and names a type parameter only as a SOURCE, so the constraint's
// presence is irrelevant to whether the conversion EXISTS — and the
// constraint does not supply one either (§14.2 admits substitutions, it does
// not create conversions). This row also pins the #8639 constrained tail.
BEZEL_TEST(type_param_default_primary_ctor_10470,
           constrained_class_primary_ctor_type_param_default_primitive_rejected_spec_5_1) {
    BEZEL_EXPECT_TRUE(rejectedAtDefaultValueSiteConstrained(R"BZ(
module Conf;
public class Box<T>(x: T, z: T := 5) where T: value
end Box;
public class Program
  public static method Main(): int
    return 0;
  end Main;
end Program;
)BZ"));
}

// A NESTED generic class. §11.6 forbids a nested type from using the ENCLOSING
// type's type parameters, so the nested class declares its OWN `U` — and the
// §22.10 default site is the same site, at the same position, for a nested
// class as for a top-level one. MEASURED on the pre-fix base: the nested
// class's header defaults were not visited AT ALL (a nested class's
// primary-constructor defaults reached no type-check — not even the default
// expression itself), so this program compiled clean and
// `new Outer.Inner<string>("a")` segfaulted at runtime (rc 139).
BEZEL_TEST(type_param_default_primary_ctor_10470,
           nested_generic_class_primary_ctor_type_param_default_primitive_rejected_spec_5_1) {
    BEZEL_EXPECT_TRUE(rejectedAtDefaultValueSite(R"BZ(
module Conf;
public class Outer
  public class Inner<U>(x: U, z: U := 5)
    public method GetX(): U
      return x;
    end GetX;
  end Inner;
end Outer;
public class Program
  public static method Main(): int
    return 0;
  end Main;
end Program;
)BZ"));
}

// The ISSUE'S LITERAL REPRO, with the construction that used to segfault.
// The runtime shape is now a COMPILE diagnostic, so the row asserts the
// diagnostic — the same rejection, at the default expression, that a method's
// `z: T := 5` now gets (§5.1, §22.5, v0.361).
//
// The old runtime leg (a 200-iteration leak loop over
// `new Box<string>("a")`, with `assertNoLeak`) has nothing left to observe:
// the program no longer compiles, so there is no run, no stdout and no exit
// code to assert. The row therefore asserts the compile rejection and that
// the program did NOT run.
BEZEL_TEST(type_param_default_primary_ctor_10470,
           issue_repro_box_string_construction_rejected_spec_5_1) {
    auto r = runAot(R"BZ(
module Repro;
public class Box<T>(x: T, z: T := 5)
  public method GetX(): T
    return x;
  end GetX;
end Box;
public class Program
  public static method Main(): int
    var b := new Box<string>("a");
    Console.WriteLine(b.GetX());
    return 0;
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_FALSE(r.ran);
    bool rejected = false;
    for (const auto& d : r.diagnostics.diagnostics()) {
        if (d.severity != bezel::Severity::Error) continue;
        if (d.message.find(kGeneralArmWording) == std::string::npos) continue;
        if (d.message.find(kDefaultValueOfParameter) == std::string::npos)
            continue;
        rejected = true;
        break;
    }
    BEZEL_EXPECT_TRUE(rejected);
}

// ═════════ Named boundary controls (green on BOTH arms) ═══════════════════
// These two rows are the suite's named controls: each is green on the base
// and on the fix, and each is RED under the wrong fix the commit body names.
// The other admitting twins of this shape are corpus candidates under the
// lane's probe directory (`probes/corpus-candidates/`), as the lane brief
// asks.

// CONTROL 1 — the legal spelling the diagnostic itself recommends:
// `z: T := default(T)`. §17.11 gives `default(T)` the type `T`, so it is
// compatible with the parameter's declared type (§22.5) by identity, and it
// is the remedy the rejection names ("use a `default(T)` expression"). The
// gate fires only for a CONCRETE PRIMITIVE source, so it does not touch
// this one.
// WRONG FIX CAUGHT: a gate that fired at ANY source into a bare
// type-parameter target (or one that rejected the remedy its own diagnostic
// recommends) would reject this row. MEASURED on the base and on the fix:
// this program is admitted (rc=0) at both.
BEZEL_TEST(type_param_default_primary_ctor_10470,
           default_typed_expression_into_primary_ctor_type_param_accepted_spec_17_11) {
    auto r = runAot(R"BZ(
module Conf;
public class Box<T>(x: T, z: T := default(T))
end Box;
public class Program
  public static method Main(): int
    var b := new Box<int>(5);
    return 0;
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
}

// CONTROL 2 — a CONCRETE-typed default in a generic class. The gate's target
// test is "a BARE type-parameter target": `z: int := 5` names no type
// parameter at all, so §5.1 has nothing to say about it and the default is
// well-typed (§22.5) at every instantiation of `Box`.
// WRONG FIX CAUGHT: a gate that fired at ANY parameter of a generic class (or
// that fired at any default whose CLASS is generic) would reject this row.
// MEASURED on the base and on the fix: this program is admitted (rc=0) at
// both.
BEZEL_TEST(type_param_default_primary_ctor_10470,
           concrete_typed_default_in_generic_class_accepted_spec_22_5) {
    auto r = runAot(R"BZ(
module Conf;
public class Box<T>(x: T, z: int := 5)
end Box;
public class Program
  public static method Main(): int
    var b := new Box<string>("a");
    return 0;
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
}
