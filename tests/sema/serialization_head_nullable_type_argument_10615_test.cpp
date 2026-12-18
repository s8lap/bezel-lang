// Regression for #10615: a NULLABLE type argument at the two SERIALIZATION
// heads is REFUSED at the type NAMING site and ADMITTED at the type-argument
// CALL site, so the two §14.2 sites disagree (§14.2, §14.1, v0.362).
//
// THE RULE
// ========
// spec §14.2 (v0.362) *Type bounds* (docs/Bezel_Language_Spec.md:2550):
//
//   "A type-bound constraint — naming a class or interface — implies non-null
//    T. A nullable type `MyClass?` or `IFoo?` is distinct from its non-nullable
//    form ([§7.1]) and a `null` value satisfies no interface contract, so a
//    class or interface bound admits only non-nullable substitutions, as
//    `where T: class` does; inside the generic body, T is non-nullable and
//    `T?` is its nullable companion."
//
// and §14.2's bounds table (docs/Bezel_Language_Spec.md:2540):
//
//   `where T: IFoo` | "Non-nullable types conforming to `IFoo`: classes
//    implementing it, records and enums implementing it, interfaces extending
//    it, and primitives conforming through their standard-library declarations
//    or the compiler-provided conformances of [§11.8]."
//
// and spec §14.1 (v0.362) *Instantiation and its site*
// (docs/Bezel_Language_Spec.md:2526):
//
//   "Wherever a rule of this specification fires *at the instantiation site* —
//    §3.6 rule 2's per-instantiation property evaluation, this section's
//    constraint checks (§14.2), ... — it fires at every such site"
//
// so a nullable type argument satisfies NO type bound, and that check fires at
// EVERY instantiation site — the type NAMING site and the type-argument CALL
// site must AGREE about a candidate.
//
// THE DEFECT
// ==========
// The type NAMING site (`Resolver::checkOneConstraint`,
// src/sema/TypeResolution_Checks.cpp) refuses EVERY nullable argument at a
// type bound — fix #10107's own arm, read BEFORE the conformance arms.
//
// The type-argument CALL site (`ExprTC::checkGenericMethodConstraints`,
// src/sema/ExprTypecheck_Calls.cpp) asks the SHARED predicate
// `candidateConformsToDeclLessBuiltinIface` (sema/TypeBoundConformance.hpp) for
// the two serialization heads, and that predicate read the answer by
// CONFORMANCE alone — so a nullable candidate that DOES declare the head was
// ADMITTED at the call site while the SAME candidate was REFUSED at the naming
// site.
//
// MEASURED on the base r30-c1, with the issue's own repro:
//
//   `Repo<SerRec?>`      at `where T: ISerializable`      REFUSED (naming site)
//   `Helper.Make<SerRec?>()` at `where T: ISerializable`  ADMITTED (call site)
//
// — the same candidate, opposite verdicts, at the two sites §14.1 requires to
// agree. The INFERRED spelling (`Helper.Take(x)` over `x: SerRec?`) and the
// standard library's own serialization facade (`Json.ToText(x)` over
// `x: SerRec?`) were ADMITTED at the call site too.
//
// THE FIX
// =======
// `candidateConformsToDeclLessBuiltinIface` — the ONE §14.2 predicate the type
// NAMING site and the type-argument CALL site both read — now answers a
// NULLABLE argument at the two serialization heads with `Rejects`: a nullable
// type argument satisfies NO type bound (§14.2 *Type bounds*), and the rule is
// decided on the argument ALONE, so it needs no conformance knowledge. The
// naming site already refused every nullable argument at every type bound, so
// the two sites now answer the same question the same way.
//
// The OTHER heads keep their verdicts: a nullable argument at
// `where T: IDisposable` / `IList<int>` / `IEnumerable<int>` / `IFormattable`
// is still deferred there (#10500's separate defect), and a USER-declared
// bound's verdict is unchanged.
//
// THE ADMITTING TWINS
// ===================
// A non-nullable candidate that declares the head keeps its admission — §14.2
// rule 2 — and so do the shapes the CALL site already admitted (a PRIMITIVE, a
// TYPE PARAMETER, an INTERFACE candidate, a STDLIB VALUE BUILTIN, a built-in
// generic) and the other declaration-less heads' verdicts. Those twins are
// GREEN on the base and on the tip, so they are not gtest rows (lane contract
// §7): they are harvested into the conformance corpus from this lane's probe
// directory (`corpus-candidates/`).
//
// ORACLE
// ======
// The subject is a COMPILE-TIME rejection, so the oracle is the DIAGNOSTIC:
// each row asserts the exact §14.2 message and that the program did NOT run
// (`runAot` reports a rejection as `ran == false`, and
// `failedAtCompileTimeWithRealLocation` distinguishes a genuine rejection from
// a crash / signal / timeout — tests/support/aot_result_asserts.hpp). There is
// no runtime leg to loop over and no allocation to leak: the program is
// rejected before it is executed.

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
// #10615's REPRO A — the issue's own program, VERBATIM: a record that DOES
// declare `ISerializable` at a `where T: ISerializable` bound, named at the
// type NAMING site (`Repo<SerRec?>` in a field type) and supplied at the
// type-argument CALL site (`Helper.Make<SerRec?>()`).
//
// The row asserts the §14.2 diagnostic fires TWICE — once per site — so a fix
// that covered only one of the two sites would still be red, and a fix that
// fired at neither would be red too.
//
// RED on the base (the base reported the NAMING site only — ONE diagnostic) and
// GREEN with the fix (BOTH sites report).
// ============================================================================

// per §14.2 *Type bounds*, §14.1 (v0.362), fix #10615
BEZEL_TEST(serialization_head_nullable_type_argument_10615,
           nullable_type_argument_is_refused_at_both_serialization_sites_14_2) {
    auto r = runAot(R"(
module M;

public record SerRec(X: int): ISerializable, IDeserializable;

public class Helper
  public static method Make<T>(): int where T: ISerializable
    return 1;
  end Make;
end Helper;

public class Repo<T> where T: ISerializable
end Repo;

public class Use
  private _r: Repo<SerRec?>?;
end Use;

public class Program
  public static method Main()
    var r := Helper.Make<SerRec?>();
    Console.WriteLine(r);
  end Main;
end Program;
)");
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorContaining(
        r, "type argument `SerRec?` does not satisfy the constraint "
           "`where T: ISerializable` (§14.2)"));
    // The NAMING site (`Repo<SerRec?>`) and the CALL site
    // (`Helper.Make<SerRec?>()`) — two sites, two refusals, one wording.
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(
                         r,
                         "does not satisfy the constraint "
                         "`where T: ISerializable`"),
                     2);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
}

// ============================================================================
// #10615's REPRO B — the OTHER head of the serialization vocabulary
// (stdlib §2.14): `where T: IDeserializable`.
//
// The pair is two heads, so a head-aware fix is required: the refusal must
// name the bound the program wrote.
// ============================================================================

// per §14.2 *Type bounds*, §14.1 (v0.362), fix #10615
BEZEL_TEST(serialization_head_nullable_type_argument_10615,
           nullable_type_argument_is_refused_at_the_call_site_at_ideserializable_14_2) {
    auto r = runAot(R"(
module M;
public record SerRec(X: int): ISerializable, IDeserializable;
public class Helper
  public static method Make<T>(): int where T: IDeserializable
    return 1;
  end Make;
end Helper;
public class Program
  public static method Main()
    var r := Helper.Make<SerRec?>();
    Console.WriteLine(r);
  end Main;
end Program;
)");
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorContaining(
        r, "type argument `SerRec?` does not satisfy the constraint "
           "`where T: IDeserializable` (§14.2)"));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
}

// ============================================================================
// #10615's REPRO C — the INFERRED spelling of the same shape: the type
// argument is not written at the call, so the candidate arrives through the
// INFERENCE path (`T` := the argument's type `SerRec?`).
//
// A fix that decided only the EXPLICIT spelling would still admit this one,
// so the shape gets its own row.
// ============================================================================

// per §14.2 *Type bounds*, §14.1 (v0.362), fix #10615
BEZEL_TEST(serialization_head_nullable_type_argument_10615,
           inferred_nullable_type_argument_is_refused_at_the_call_site_14_2) {
    auto r = runAot(R"(
module M;
public record SerRec(X: int): ISerializable, IDeserializable;
public class Helper
  public static method Take<T>(v: T): int where T: ISerializable
    return 1;
  end Take;
end Helper;
public class Program
  public static method Main()
    var x: SerRec? := null;
    var r := Helper.Take(x);
    Console.WriteLine(r);
  end Main;
end Program;
)");
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorContaining(
        r, "type argument `SerRec?` does not satisfy the constraint "
           "`where T: ISerializable` (§14.2)"));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
}

// ============================================================================
// #10615's REPRO D — a NULLABLE argument of a candidate kind that is NOT a
// DECLARED type: a PRIMITIVE (`int?`).
//
// §14.2 *Type bounds* decides the rule on the ARGUMENT ALONE — "a class or
// interface bound admits only non-nullable substitutions" — so it needs no
// conformance knowledge, and it holds for every candidate kind: a record, a
// class, an enum, a choice, an interface, a primitive, a built-in generic, a
// stdlib value builtin. A fix that read the rule as a CONFORMANCE question
// would decide only the DECLARED kinds and leave this one admitted.
//
// The naming site refuses `Repo<int?>` at the same bound (the same rule, read
// there before every conformance arm), so the two sites must agree.
// ============================================================================

// per §14.2 *Type bounds*, §14.1 (v0.362), fix #10615
BEZEL_TEST(serialization_head_nullable_type_argument_10615,
           nullable_primitive_type_argument_is_refused_at_the_call_site_14_2) {
    auto r = runAot(R"(
module M;
public class Helper
  public static method Make<T>(): int where T: ISerializable
    return 1;
  end Make;
end Helper;
public class Program
  public static method Main()
    var r := Helper.Make<int?>();
    Console.WriteLine(r);
  end Main;
end Program;
)");
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorContaining(
        r, "type argument `int?` does not satisfy the constraint "
           "`where T: ISerializable` (§14.2)"));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
}

// ============================================================================
// #10615's REPRO E — the STANDARD LIBRARY's own serialization facade.
//
// `Json.ToText<T>(value: T): string where T: ISerializable` (stdlib §2.15)
// is an IMPORTED generic method with the very same bound, so the call site's
// verdict over a nullable value is the same question — and this is where the
// defect HURT: with the nullable argument admitted, the program RAN and
// printed an EMPTY line, i.e. a silently empty serialization instead of a
// diagnostic.
//
// The oracle is the diagnostic (the program is rejected before it executes),
// so there is no runtime leg and nothing to loop over.
// ============================================================================

// per §14.2 *Type bounds*, §14.1 (v0.362), fix #10615
// stdlib §2.15 (v0.361) — the facade's own bound.
BEZEL_TEST(serialization_head_nullable_type_argument_10615,
           nullable_argument_to_the_stdlib_json_facade_is_refused_14_2) {
    auto r = runAot(R"(
module M;
import System.Serialization;
public record SerRec(X: int): ISerializable, IDeserializable;
public class Program
  public static method Main()
    var x: SerRec? := null;
    Console.WriteLine(Json.ToText(x));
  end Main;
end Program;
)");
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorContaining(
        r, "type argument `SerRec?` does not satisfy the constraint "
           "`where T: ISerializable` (§14.2)"));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
}
