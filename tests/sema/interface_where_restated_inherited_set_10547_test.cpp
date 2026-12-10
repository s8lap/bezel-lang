// fix #10547 (spec §14.2 *Constraints on overrides and interface
// implementations*, v0.361): an interface IMPLEMENTATION that RESTATES the
// inherited `where` clause is admitted when the restated clause really DIFFERS
// from the inherited set.
//
// SPEC BASIS (QUOTED, v0.361 — spec §14.2, "Constraints on overrides and
// interface implementations").
//   "An `override` of a generic method, and a method implementing a generic
//   interface method ..., inherits the overridden or implemented declaration's
//   constraints. Omitting the `where` clauses is the recommended spelling and
//   means exactly the inherited set; the clauses may instead be restated in an
//   equivalent form — the same constraint set per type parameter, compared
//   order-insensitively and after type-alias resolution (§27.8) — for
//   readability."
//   "The two declarations' method-level type parameters, equal in number,
//   correspond by position (§11.2's *Generic members*), and the inherited set
//   is read under the implemented interface's or overridden base's
//   substitution, its method type parameters renamed positionally".
//   "A **differing** clause — added, removed, narrowed, or widened relative to
//   the inherited set — is a compile error naming the inherited constraints:
//   dispatch flows through the base or interface signature, so its constraints
//   are the only ones call sites are ever checked against — an *added*
//   constraint on the override would go unenforced at every virtual call
//   (unsound), and a *weakened* one would advertise admissions the dispatch
//   surface never grants."
//
// THE DEFECT. The interface-implementation arm compared the two sets with the
// BLIND `typeRefEqual`, which equates any two declaration-less Named refs — so
// two method type parameters with DIFFERENT names compared equal, and a bound
// that names the WRONG one of the implementation's own method type parameters
// was accepted. The arm also never applied §14.2's POSITIONAL rename of the
// method type parameters (the OVERRIDE arm got it in #10495), so the inherited
// set was read in the interface's own spelling rather than in the
// implementation's.
//
// Every row below FAILS on r30-c1 (the base): the base ACCEPTS each program,
// so the compile succeeds where §14.2 requires a rejection. The rows that must
// STAY ADMITTED (the legal restatements — the admitting twins) are in the
// lane's corpus-candidates directory, not here: a program that is green on the
// base pins nothing.

#include <string>
#include <vector>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// The issue's repro, VERBATIM: `interface I<U>` declares
// `method M<S, R>(a: S, b: R): int where S: IBox<R>` — the bound names the
// method's SECOND type parameter — and `class D: I<Num>` implements it as
// `M<R, S>(a: R, b: S)`, restating `where R: IBox<R>`.
//
// §14.2's positional rename maps the interface's `S` (position 0) to the
// implementation's `R` (position 0) and the interface's `R` (position 1) to
// the implementation's `S` (position 1), so the inherited set read in `D`'s
// scope is `where R: IBox[S]` — the bound names the implementation's SECOND
// method type parameter. `D.M` writes `IBox<R>` — the FIRST one. The sets
// DIFFER, so §14.2 requires a rejection.
const char* kIssueRepro = R"bzl(
module App;
public interface IBox<T>
  static method Make(): owned T;
end IBox;
public class Num: IBox<Num>
  public constructor()
  end constructor;
  public static method Make(): owned Num => new Num();
end Num;
public interface I<U>
  method M<S, R>(a: S, b: R): int where S: IBox<R>;
end I;
public class D: I<Num>
  public constructor()
  end constructor;
  public method M<R, S>(a: R, b: S): int where R: IBox<R> => 2;
end D;
class P
  public static method Main(): int
    var d := new D();
    Console.WriteLine(d.M(new Num(), new Num()));
    return 0;
  end Main;
end P;
)bzl";

// The head of every row below: the generic interface whose member carries the
// `where` clause, plus the concrete type the bound names.
const char* kHead = R"bzl(
module App;
public interface IBox<T>
  static method Make(): owned T;
end IBox;
public class Num: IBox<Num>
  public constructor()
  end constructor;
  public static method Make(): owned Num => new Num();
end Num;
)bzl";

}  // namespace

// ---------------------------------------------------------------------------
// R1 — ★ THE ISSUE'S REPRO (verbatim, one module). The restated clause names
// the WRONG one of the implementation's own method type parameters, so the two
// sets DIFFER and §14.2 requires a compile error.
//
// Pre-fix (r30-c1): ACCEPTED — the blind `typeRefEqual` equated the
// implementation's `R` with the interface's `R`, so the differing set
// compared equal and the program compiled and printed 2.
// ---------------------------------------------------------------------------
BEZEL_TEST(sema_interface_where_restated_inherited_set_10547,
           issue_repro_restating_a_differing_where_clause_is_rejected) {
    JitResult r = runAot(kIssueRepro);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "must restate an equivalent `where` clause"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
}

// ---------------------------------------------------------------------------
// R2 — the SAME method type parameters (no rename), a restatement that names
// the WRONG one of them.
//
// The interface's `M<S, R>` carries `where S: IBox[R>`; the implementation
// spells its two type parameters `S` and `R` and restates `where S: IBox<S>`
// — the bound names the parameter that CARRIES the clause instead of the one
// it names. The inherited set is `where S: IBox[R]`; the two DIFFER.
//
// Pre-fix (r30-c1): ACCEPTED — the blind `typeRefEqual` equated `R` with `S`
// (both declaration-less Named refs), so the differing set compared equal.
// ---------------------------------------------------------------------------
BEZEL_TEST(sema_interface_where_restated_inherited_set_10547,
           restatement_naming_the_wrong_method_type_parameter_is_rejected) {
    JitResult r = runAot(std::string(kHead) +
                          R"bzl(
public interface I<U>
  method M<S, R>(a: S, b: R): int where S: IBox<R>;
end I;
public class D: I<Num>
  public constructor()
  end constructor;
  public method M<S, R>(a: S, b: R): int where S: IBox<S> => 2;
end D;
)bzl");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "must restate an equivalent `where` clause"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
}

// ---------------------------------------------------------------------------
// R3 — the CLASS-level twin: the bound names the interface's own CLASS type
// parameter, and the implementation restates it with the WRONG one of the
// implementing class's type parameters.
//
// `interface I<U>` declares `where T: IBox<U>` and `class D<P, Q>: I<P>`
// inherits it as `where T: IBox<P>` (U := P). The implementation writes
// `where T: IBox<Q>` — the OTHER class type parameter — so the sets DIFFER.
//
// Pre-fix (r30-c1): ACCEPTED — the blind `typeRefEqual` equated the
// implementation's `Q` with the inherited set's `P` (both declaration-less
// Named refs), so the differing set compared equal.
// ---------------------------------------------------------------------------
BEZEL_TEST(sema_interface_where_restated_inherited_set_10547,
           restatement_naming_the_wrong_class_type_parameter_is_rejected) {
    JitResult r = runAot(std::string(kHead) +
                          R"bzl(
public interface I<U>
  method M<T>(a: T): int where T: IBox<U>;
end I;
public class D<P, Q>: I<P>
  public constructor()
  end constructor;
  public method M<T>(a: T): int where T: IBox<Q> => 2;
end D;
)bzl");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "must restate an equivalent `where` clause"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
}
