// Regression for #10531: a record is admitted at a `where T: ISerializable`
// bound at the type NAMING site, where the type-argument CALL site refuses
// it (§14.2, §14.1, v0.361).
//
// THE RULE
// ========
// spec §14.2 (v0.361) *Interface conformance* (docs/Bezel_Language_Spec.md):
//
//   "For an interface I and a candidate type T, T **conforms to** I exactly
//    when one of the following holds: 1. **T is a class** that lists I (or any
//    interface extending I) in its inheritance clause ... 2. **T is a record**
//    that lists I (or any interface extending I) in its inheritance clause and
//    declares matching members"
//
// and *Type-parameter bounds*:
//
//   "`where T: IFoo` admits exactly the substitutions for which T conforms to
//    `IFoo` per the rule above."
//
// and spec §14.1 (v0.361) *Instantiation and its site*:
//
//   "Wherever a rule of this specification fires *at the instantiation site*
//    ... it fires at every such site"
//
// so the type NAMING site and the type-argument CALL site must AGREE about a
// candidate.
//
// THE DEFECT
// ==========
// `ISerializable` / `IDeserializable` are DECLARATION-LESS built-in
// interfaces: the compiler mints no `TypeSymbol` for them
// (`SemaContext::isSynthesizedBuiltinInterfaceName` mints one only for
// `IComparable`, `IEquatable`, `IEqualityComparer`, `IReadOnlySpan`,
// `INumber`, `ISteppable`, `IParsable`, `IFailure`), so the §14.2 walk has no
// interface list to read.
//
// The CALL site (`ExprTC::checkGenericMethodConstraints`,
// src/sema/ExprTypecheck_Calls.cpp — #2349's stdlib §2.14 / §2.15 arm) HAD an
// arm for that pair: it refused a named candidate that does not declare the
// interface. The NAMING site (`Resolver::checkOneConstraint`,
// src/sema/TypeResolution_Checks.cpp) had NO such arm — the shared predicate
// `candidateConformsToDeclLessBuiltinIface` DEFERRED the serialization
// vocabulary — so the SAME candidate got OPPOSITE verdicts at the two sites.
//
// MEASURED on the base r30-c1 (c07ce3714), with the issue's own repro:
//
//   `Repo<PlainRec>`  at `where T: ISerializable`    ACCEPTED (no diagnostic)
//   `Repo<PlainRec>`  at `where T: IDeserializable` ACCEPTED (no diagnostic)
//   `Repo<PlainCls>`  at `where T: ISerializable`    ACCEPTED (no diagnostic)
//   `Helper.Make<PlainRec>()` at the same bounds    REFUSED
//
// so the answer depended on the SITE, not on the candidate — the opposite of
// §14.1's rule, which asks the two to agree.
//
// THE FIX
// =======
// `candidateConformsToDeclLessBuiltinIface` (sema/TypeBoundConformance.hpp) —
// the SHARED §14.2 predicate the type NAMING site and the type-argument CALL
// site both read — now DECIDES the serialization vocabulary by §14.2's rules
// 1-4 and 7, and the CALL site's own copy of the question (its
// `inheritsBuiltinInterface` arm) is gone. One path, one answer.
//
// THE REGRESSION THE LAST THREE ROWS PIN (fix-forward of #10531)
// ===============================================================
// Routing the CALL site through that shared predicate DEFERS a NULLABLE
// argument before the predicate's serialization arm, so a nullable candidate
// stopped being decided at the call site and fell through to ADMISSION:
// `Helper.Make<PlainRec?>()` at `where T: ISerializable` COMPILED where the
// base REFUSED it, and `Json.ToText(x)` over `x: PlainRec?` RAN and printed
// an empty line. spec §14.2 (v0.361) *Type bounds* — "a class or interface
// bound admits only non-nullable substitutions" — rejects every one of them,
// and the base rejected them too, so the fix-forward restores the base's
// verdict: the predicate ANSWERS a nullable argument at the two serialization
// heads instead of deferring it.
//
// THE ADMITTING TWINS
// ===================
// A record that DOES declare the interface keeps its admission — §14.2 rule 2
// — and so do the shapes the CALL site already admitted (a PRIMITIVE, a TYPE
// PARAMETER, an INTERFACE candidate, a STDLIB VALUE BUILTIN, a built-in
// generic). Those twins are GREEN on the base and on the tip, so they are not
// gtest rows (lane contract §7): they are harvested into the conformance
// corpus from this lane's probe directory (`corpus-candidates/`).
//
// ORACLE
// ======
// The subject is a COMPILE-TIME rejection, so the oracle is the DIAGNOSTIC:
// each row asserts the exact §14.2 message and that the program did NOT run
// (`runAot` reports a rejection as `ran == false`, and
// `failedAtCompileTimeWithRealLocation` distinguishes a genuine rejection
// from a crash / signal / timeout — tests/support/aot_result_asserts.hpp).
// There is no runtime leg to loop over and no allocation to leak: the program
// is rejected before it is executed.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// True iff some ERROR-severity diagnostic contains `needle`.
bool hasErrorContaining(const JitResult& r, const std::string& needle) {
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.severity == bezel::Severity::Error &&
            d.message.find(needle) != std::string::npos)
            return true;
    return false;
}

}  // namespace

// ============================================================================
// #10531's REPRO A — the issue's own program, verbatim: a plain record at
// `where T: ISerializable`, named in a FIELD TYPE.
//
// RED on the base (the program compiled with NO diagnostic) and GREEN with the
// fix (the §14.2 diagnostic fires at the naming site).
// ============================================================================

// per §14.2 rules 1-4 and 7, §14.1 (v0.361), fix #10531
BEZEL_TEST(decl_less_builtin_iface_bound_naming_site_10531,
           record_at_iserializable_bound_is_rejected_at_the_naming_site_14_2) {
    auto r = runAot(R"(
module M;
public record PlainRec
  public method N(): int
    return 1;
  end N;
end PlainRec;
public class Repo<T> where T: ISerializable
end Repo;
public class Use
  private _r: Repo<PlainRec>?;
end Use;
public class Program
  public static method Main()
    Console.WriteLine("ok");
  end Main;
end Program;
)");
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorContaining(
        r, "type argument `PlainRec` does not satisfy the constraint "
           "`where T: ISerializable` (§14.2)"));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
}

// ============================================================================
// #10531's REPRO B — the same program with `where T: IDeserializable`.
//
// The pair is the OTHER head of the serialization vocabulary (stdlib §2.15),
// and it is a different head: a record that declares `IDeserializable` must
// keep its admission, so the arm must be head-aware.
// ============================================================================

// per §14.2 rules 1-4 and 7, §14.1 (v0.361), fix #10531
BEZEL_TEST(decl_less_builtin_iface_bound_naming_site_10531,
           record_at_ideserializable_bound_is_rejected_at_the_naming_site_14_2) {
    auto r = runAot(R"(
module M;
public record PlainRec
  public method N(): int
    return 1;
  end N;
end PlainRec;
public class Repo<T> where T: IDeserializable
end Repo;
public class Use
  private _r: Repo<PlainRec>?;
end Use;
public class Program
  public static method Main()
    Console.WriteLine("ok");
  end Main;
end Program;
)");
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorContaining(
        r, "type argument `PlainRec` does not satisfy the constraint "
           "`where T: IDeserializable` (§14.2)"));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
}

// ============================================================================
// #10531's REPRO C — a CLASS candidate, the third row of the issue's own
// table (`Repo<PlainCls>` ACCEPTED at the naming site, REFUSED at the call
// site).
//
// The refusal is not record-specific: §14.2 rule 1 (a class) reads the same
// inheritance clause as rule 2 (a record), so a class that lists no
// serialization interface does not conform either.
// ============================================================================

// per §14.2 rules 1-4 and 7, §14.1 (v0.361), fix #10531
BEZEL_TEST(decl_less_builtin_iface_bound_naming_site_10531,
           class_at_iserializable_bound_is_rejected_at_the_naming_site_14_2) {
    auto r = runAot(R"(
module M;
public class PlainCls
  public method N(): int
    return 1;
  end N;
end PlainCls;
public class Repo<T> where T: ISerializable
end Repo;
public class Use
  private _r: Repo<PlainCls>?;
end Use;
public class Program
  public static method Main()
    Console.WriteLine("ok");
  end Main;
end Program;
)");
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorContaining(
        r, "type argument `PlainCls` does not satisfy the constraint "
           "`where T: ISerializable` (§14.2)"));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
}

// ============================================================================
// #10531's REPRO D — the OTHER NAMING SITES: a PARAMETER TYPE, a RETURN TYPE
// and a LOCAL ANNOTATION, all in one program.
//
// §14.1 requires the rule to fire "at every such site", so each spelling of
// the naming must refuse. The three sites are one program here, and the row
// asserts the diagnostic fires THREE times — once per site — so a fix that
// covered only the field type (or only the first naming the compiler reaches)
// would still be red.
// ============================================================================

// per §14.2 rules 1-4 and 7, §14.1 (v0.361), fix #10531
BEZEL_TEST(decl_less_builtin_iface_bound_naming_site_10531,
           record_at_iserializable_bound_is_rejected_at_every_naming_site_14_2) {
    auto r = runAot(R"(
module M;
public record PlainRec
  public method N(): int
    return 1;
  end N;
end PlainRec;
public class Repo<T> where T: ISerializable
end Repo;
public class Use
  public method Take(p: Repo<PlainRec>)
    Console.WriteLine("t");
  end Take;
  public method Give(): Repo<PlainRec>?
    return null;
  end Give;
  public static method Main()
    var local: Repo<PlainRec>? := null;
    Console.WriteLine("ok");
  end Main;
end Use;
)");
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorContaining(
        r, "type argument `PlainRec` does not satisfy the constraint "
           "`where T: ISerializable` (§14.2)"));
    // The PARAMETER TYPE, the RETURN TYPE and the LOCAL ANNOTATION — three
    // namings, three refusals.
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(
                         r,
                         "does not satisfy the constraint "
                         "`where T: ISerializable`"),
                     3);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
}

// ============================================================================
// #10531's REPRO F — a NULLABLE BOUND (`where T: ISerializable?`).
//
// The bound's nullability is §14.2's own DECLARATION error ("A bound naming
// any other type — ... or a nullable type — is a compile error at the
// declaration"), which this compiler does not enforce — so the shape is
// reachable. The CONFORMANCE question does not depend on it, and the CALL
// site DECIDED the candidate at such a bound before the fix; the naming site
// must give the SAME answer, or the two sites disagree again.
//
// This row pins the NAMING site's verdict at a nullable BOUND: the candidate
// is refused there exactly as it is at a non-nullable bound, so the two §14.2
// sites still AGREE (§14.1).
//
// It is a NAMING-site row — the program names `Repo<PlainRec>` in a field
// type and calls nothing — so it pins NOTHING at the call site. The CALL
// site's verdict at a nullable BOUND (`Helper.Make<PlainRec>()` at
// `where T: ISerializable?`) is a separate shape: it is unchanged by this
// fix (measured over the call-site matrix, base vs tip: identical) and no
// gtest row here pins it.
// ============================================================================

// per §14.2 rules 1-4 and 7, §14.1 (v0.361), fix #10531
BEZEL_TEST(decl_less_builtin_iface_bound_naming_site_10531,
           record_at_nullable_iserializable_bound_is_rejected_at_the_naming_site_14_2) {
    auto r = runAot(R"(
module M;
public record PlainRec
  public method N(): int
    return 1;
  end N;
end PlainRec;
public class Repo<T> where T: ISerializable?
end Repo;
public class Use
  private _r: Repo<PlainRec>?;
end Use;
public class Program
  public static method Main()
    Console.WriteLine("ok");
  end Main;
end Program;
)");
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorContaining(
        r, "type argument `PlainRec` does not satisfy the constraint "
           "`where T: ISerializable?` (§14.2)"));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
}

// ============================================================================
// #10531's REPRO E — a type argument NESTED IN ANOTHER GENERIC.
//
// `Holder<Repo<PlainRec>>` names `Repo<PlainRec>` as `Holder`'s type
// argument, and `Repo`'s own `where T: ISerializable` binds at THAT naming —
// §14.1 again: the rule fires at every instantiation site, and the inner
// instantiation is one.
// ============================================================================

// per §14.2 rules 1-4 and 7, §14.1 (v0.361), fix #10531
BEZEL_TEST(decl_less_builtin_iface_bound_naming_site_10531,
           record_at_iserializable_bound_is_rejected_inside_a_nested_generic_14_2) {
    auto r = runAot(R"(
module M;
public record PlainRec
  public method N(): int
    return 1;
  end N;
end PlainRec;
public class Repo<T> where T: ISerializable
end Repo;
public class Holder<T>
end Holder;
public class Use
  private _h: Holder<Repo<PlainRec>>?;
end Use;
public class Program
  public static method Main()
    Console.WriteLine("ok");
  end Main;
end Program;
)");
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorContaining(
        r, "type argument `PlainRec` does not satisfy the constraint "
           "`where T: ISerializable` (§14.2)"));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
}

// ============================================================================
// #10531's REPRO G — a NULLABLE type argument at the type-argument CALL site.
//
// THE REGRESSION THESE ROWS PIN. The shared predicate
// `candidateConformsToDeclLessBuiltinIface` DEFERS a NULLABLE argument
// before its serialization arm, so when the CALL site was routed through that
// predicate the call site stopped deciding the serialization vocabulary for a
// nullable argument and fell through to ADMISSION: `Helper.Make<PlainRec?>()`
// at `where T: ISerializable` COMPILED where the base REFUSED it.
//
// spec §14.2 (v0.361) *Type bounds*:
//
//   "A type-bound constraint — naming a class or interface — implies non-null
//    T ... a class or interface bound admits only non-nullable substitutions,
//    as `where T: class` does"
//
// so `PlainRec?` satisfies no bound, and `PlainRec` lists neither
// serialization interface, so it conforms in no reading. The refusal is the
// base's own verdict, restored.
// ============================================================================

// per §14.2 *Type bounds*, §14.1 (v0.361), fix #10531
BEZEL_TEST(decl_less_builtin_iface_bound_naming_site_10531,
           nullable_type_argument_at_iserializable_bound_is_rejected_at_the_call_site_14_2) {
    auto r = runAot(R"(
module M;
public record PlainRec
  public method N(): int
    return 1;
  end N;
end PlainRec;
public class Helper
  public static method Make<T>(): int where T: ISerializable
    return 1;
  end Make;
end Helper;
public class Program
  public static method Main()
    var r := Helper.Make<PlainRec?>();
    Console.WriteLine(r);
  end Main;
end Program;
)");
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorContaining(
        r, "type argument `PlainRec?` does not satisfy the constraint "
           "`where T: ISerializable` (§14.2)"));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
}

// ============================================================================
// #10531's REPRO H — the INFERRED spelling of the same shape: the type
// argument is not written at the call, so the candidate arrives through the
// INFERENCE path (`T` := the argument's type `PlainRec?`).
//
// A fix that decided only the EXPLICIT spelling would still admit this one,
// so the shape gets its own row.
// ============================================================================

// per §14.2 *Type bounds*, §14.1 (v0.361), fix #10531
BEZEL_TEST(decl_less_builtin_iface_bound_naming_site_10531,
           inferred_nullable_type_argument_at_iserializable_bound_is_rejected_at_the_call_site_14_2) {
    auto r = runAot(R"(
module M;
public record PlainRec
  public method N(): int
    return 1;
  end N;
end PlainRec;
public class Helper
  public static method Take<T>(v: T): int where T: ISerializable
    return 1;
  end Take;
end Helper;
public class Program
  public static method Main()
    var x: PlainRec? := null;
    var r := Helper.Take(x);
    Console.WriteLine(r);
  end Main;
end Program;
)");
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorContaining(
        r, "type argument `PlainRec?` does not satisfy the constraint "
           "`where T: ISerializable` (§14.2)"));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
}

// ============================================================================
// #10531's REPRO I — the STANDARD LIBRARY's own serialization facade.
//
// `Json.ToText<T>(value: T): string where T: ISerializable` (stdlib §2.15)
// is an IMPORTED generic method with the very same bound, so the call site's
// verdict over a nullable value is the same question — and this is where the
// regression HURT: with the nullable argument admitted, the program RAN and
// printed an EMPTY line, i.e. a silently empty serialization instead of a
// diagnostic.
//
// The oracle is the diagnostic (the program is rejected before it executes),
// so there is no runtime leg and nothing to loop over.
// ============================================================================

// per §14.2 *Type bounds*, §14.1 (v0.361), fix #10531
// stdlib §2.15 (v0.361) — the facade's own bound.
BEZEL_TEST(decl_less_builtin_iface_bound_naming_site_10531,
           nullable_argument_to_the_stdlib_json_facade_is_rejected_at_the_call_site_14_2) {
    auto r = runAot(R"(
module M;
import System.Serialization;
public record PlainRec
  public method N(): int
    return 1;
  end N;
end PlainRec;
public class Program
  public static method Main()
    var x: PlainRec? := null;
    Console.WriteLine(Json.ToText(x));
  end Main;
end Program;
)");
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorContaining(
        r, "type argument `PlainRec?` does not satisfy the constraint "
           "`where T: ISerializable` (§14.2)"));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
}
