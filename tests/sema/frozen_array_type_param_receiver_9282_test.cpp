// fix #9282 (§2.3 / §2.7 rule 1, stdlib §4.19 / §30.14, §23.4 / §23.3,
// v0.361) — the FrozenArray READ-ONLY-INDEXER rule must not answer for a
// receiver whose type is a TYPE PARAMETER.
//
// THE DEFECT (#9282).  §4.19 (stdlib) declares the standard library's
// `FrozenArray<T>` indexer GET-ONLY:
//
//     public class FrozenArray<T>: IEnumerable<T>
//       public property [i: int]: T { get }
//       ...
//
// and §30.14 freezes the value at construction, so a write through it is a
// PROGRAM ERROR.  The rule that says so is `ExprTC::checkPropertyWriteTarget`
// (`src/sema/ExprTypecheck.cpp`), the `ast::IndexExpr` arm's `isFrozenTy`
// predicate (fix #1723), which was keyed on the receiver's HEAD NAME.
//
// The always-available names ARE shadowable: §2.3 (v0.359) — "every other
// always-available name may be shadowed by local declarations under the
// normal name-resolution rules" — and §2.7 rule 1 (v0.359) says explicitly
// that "the type parameters in scope are among the types this rule finds,
// each of arity 0".  So a `class Box<FrozenArray>` binds the name to the
// TYPE PARAMETER, the receiver is NOT the standard library's
// `FrozenArray<T>`, and §4.19's rule — a property of THAT type — must not
// answer.
//
// A type parameter's TypeRef is `Kind::Named` with `declaration == nullptr`
// (the same shape the built-in carries) and its `astNode` is the
// type-parameter's identifier node, so `rt->headName() == "FrozenArray"`
// matched, and the write was REJECTED with a diagnostic that calls the
// receiver "deeply immutable" — which a type parameter is not.  The
// `isUserDeclaredTypeSym` discriminator (fix #9251) does NOT answer it: a
// type parameter is not a type DECLARATION at all.
//
// MEASURED on r30-c1 (this branch's base), `bezelc -c`, on the issue's own
// repro (`public class Box<FrozenArray> where FrozenArray: IBox`):
//
//     error: cannot assign through a `FrozenArray<T>` indexer — it is deeply
//     immutable and declares no setter (§4.19 / §30.14)
//
// — a FALSE REJECTION in the same direction as #9251: the receiver is an
// UNSUBSTITUTED type parameter constrained to an interface that HAS an
// indexer, so the write is a legal assignment target, and the rule that
// should answer is §23.4 / §23.3 (the indexer-member and setter rules) —
// not §4.19 / §30.14.
//
// THE FIX.  The rule now excludes a TYPE-PARAMETER receiver with the
// resolver's own record, `TypeRef::isResolvedTypeParam()` (the
// `TypeParamBinding::Param` stamp of #6530 / #8213 — "the spelling bound to
// a type-parameter marker of the scope it was resolved in").  The built-in's
// own TypeRefs carry `NotParam` (the resolver's `resolveNamed` default) or
// `Unknown` (a spelling the resolver never resolved), so the conjunct
// cannot lose a rejection of the REAL `FrozenArray<T>`.
//
// THE ROWS.
//
//   R1  the issue's repro — the constrained type parameter's write is
//       ADMITTED (the program compiles, runs and exits 0) and the §4.19 /
//       §30.14 diagnostic is gone.  RED on the base (the base REJECTS the
//       program).
//   R2  the UNCONSTRAINED variant — the same misleading rejection is gone.
//       The row asserts ONLY that the §4.19 / §30.14 rule does not fire: the
//       §23.4 verdict on the SUBSTITUTED spelling is a per-instantiation
//       question this compiler does not decide here (MEASURED: a CONCRETE
//       `int` receiver gives "type `int` does not declare an indexer —
//       `a[i]` requires an indexer (§23.4)", while the generic body over an
//       unconstrained parameter is admitted under §3.6 rule 2's weakest
//       assumption), so the row does not over-commit to it.
//   R3  the BOUNDARY CONTROL — the REAL built-in `FrozenArray<T>`'s write is
//       STILL rejected, with the §4.19 / §30.14 diagnostic byte-identical.
//       Green on both arms; RED under a plausible wrong fix (one that drops
//       the built-in's rejection — e.g. keying the rule on the receiver's
//       name alone, which the type parameter also matches).
//
// Cite: §2.3, §2.7 rule 1, stdlib §4.19, §30.14, §23.4, §23.3, v0.361.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

namespace {

// The §4.19 / §30.14 FrozenArray read-only-indexer rejection, by its own
// words — the message the base produced for a TYPE-PARAMETER receiver.
//
// The severity filter makes the oracle REJECT-ONLY: the rule this file pins
// is an ERROR, and a Warning or Note carrying the same words is not the rule
// firing. (A program that COMPILES carries no error diagnostic at all, so
// the row's real oracle is the exit code and stdout below; this predicate is
// the belt-and-braces "the rule did not fire" claim on top of it.)
bool mentionsFrozenReadonly(const bezel::test::JitResult& r) {
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.severity == bezel::Severity::Error &&
            d.message.find("deeply immutable") != std::string::npos &&
            d.message.find("FrozenArray<T>") != std::string::npos)
            return true;
    return false;
}

// The issue's repro: a type parameter named `FrozenArray`, constrained to an
// interface that HAS an indexer.
const char* kConstrained =
    "module M9282; "
    "public interface IBox "
    "  property [i: int]: int; "
    "end IBox; "
    "public class Holder: IBox "
    "  private _v: int := 10; "
    "  public constructor() end constructor; "
    "  public property [i: int]: int "
    "    get => _v + i; "
    "    set => do _v := value; end; "
    "  end; "
    "end Holder; "
    "public class Box<FrozenArray> where FrozenArray: IBox "
    "  public constructor(v: FrozenArray) this.V := v; end constructor; "
    "  public V: FrozenArray; "
    "  public method Write(): int "
    "    this.V[0] := 5; "
    "    return 0; "
    "  end Write; "
    "end Box; "
    "public class Program "
    "  public static method Main(): int "
    "    var b := new Box<Holder>(new Holder()); "
    "    _ := b.Write(); "
    "    return 0; "
    "  end Main; "
    "end Program; ";

// The same receiver shape with NO constraint at all.
const char* kUnconstrained =
    "module M9282U; "
    "public class Box<FrozenArray> "
    "  public constructor(v: FrozenArray) this.V := v; end constructor; "
    "  public V: FrozenArray; "
    "  public method Write(): int "
    "    this.V[0] := 5; "
    "    return 0; "
    "  end Write; "
    "end Box; "
    "public class Program "
    "  public static method Main(): int "
    "    var b := new Box<int>(3); "
    "    _ := b.Write(); "
    "    return 0; "
    "  end Main; "
    "end Program; ";

}  // namespace

// R1 — the issue's repro: the write through a TYPE-PARAMETER receiver is a
// legal assignment target (§2.3 / §2.7 rule 1 — the type parameter wins the
// name), so the program compiles, runs and exits 0.
BEZEL_TEST(sema_frozen_array_type_param_receiver_9282,
           constrained_type_param_receiver_write_is_admitted) {
    auto r = runAot(std::string(kConstrained));
    BEZEL_EXPECT_FALSE(mentionsFrozenReadonly(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
}

// R2 — the UNCONSTRAINED variant of the same receiver shape: the §4.19 /
// §30.14 rule must not answer there either.  The row asserts only that the
// rule does not fire (see the header): the §23.4 verdict on the SUBSTITUTED
// spelling is a per-instantiation question this compiler does not decide.
BEZEL_TEST(sema_frozen_array_type_param_receiver_9282,
           unconstrained_type_param_receiver_is_not_the_builtin) {
    auto r = runAot(std::string(kUnconstrained));
    BEZEL_EXPECT_FALSE(mentionsFrozenReadonly(r));
}

// R3 — the BOUNDARY CONTROL: the REAL built-in `FrozenArray<T>`'s write is
// still rejected, with the §4.19 / §30.14 diagnostic unchanged.  A wrong fix
// that keyed the rule on the receiver's NAME alone (what the type parameter
// matches) would let this through, so the row is RED under that fix.
BEZEL_TEST(sema_frozen_array_type_param_receiver_9282,
           builtin_frozen_array_write_is_still_rejected) {
    auto r = runAot(
        "module M9282B; "
        "public class Program "
        "  public static method Main(): int "
        "    var f := FrozenArray<int>.From([10, 20, 30]); "
        "    f[0] := 5; "
        "    return f[0]; "
        "  end Main; "
        "end Program; ");
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(mentionsFrozenReadonly(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "§4.19 / §30.14"));
}
