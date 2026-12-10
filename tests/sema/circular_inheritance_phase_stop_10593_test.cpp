// fix #10593 (spec §12.10 / §5.1, v0.361): the EXPRESSION phase must not
// run on a program the RESOLUTION phase has already refused with the §12.10
// circular-inheritance refusal.
//
// SPEC BASIS (QUOTED, v0.361 — spec §12.10 "Inheritance cycles"): "An
// inheritance cycle is a compile error. A type may not, directly or
// transitively, list itself among its base types — neither as the base class
// of a class, nor as an extended interface of an interface. … The compiler
// detects the cycle and reports an error naming the participating types; the
// cycle is never silently broken or otherwise tolerated."
//
// THE DEFECT. The driver's phase ordering did not stop at that refusal:
// `Driver::compileExecutableObject` called `sema::resolveTypes` and then
// `sema::typecheckExpressions` with NO check of the diagnostics in between
// (src/driver/Driver.cpp — the same shape at the `bezelc -c` path,
// `Driver::compileObject`, and in the off-by-default scoped-await
// prototype's scratch run). Two consequences, both MEASURED on this lane's
// base (r30-c1 = d37675ed7) with the issue's two repros verbatim:
//
//   1. THE SECOND, UNRELATED DIAGNOSTIC. The issue's first repro — the two
//      mutually-inheriting interfaces plus one bad argument — was reported as
//      THREE diagnostics on the base:
//
//        q10593_exprphase.bzl:2:8:  circular inheritance detected at `IA` — …
//        q10593_exprphase.bzl:5:8:  circular inheritance detected at `IB` — …
//        q10593_exprphase.bzl:21:29: the argument `v` to call to `Get` has a
//                                   type that is not implicitly convertible to
//                                   the target type (§5.1)
//
//      The §5.1 argument error is a SECOND cause of the same program; the
//      program is ill-formed for the §12.10 reason ALONE, so the extra
//      diagnostic is noise the §12.10 refusal makes unnecessary. §12.10 says
//      the cycle is "never silently broken or otherwise tolerated" — it says
//      nothing about the other phases' findings, and the front-end now stops
//      at the refusal, so the program is reported with the §12.10 diagnostic
//      and NOTHING else.
//
//   2. THE HANG. The expression phase's base-type-chain walks meet a graph
//      the resolver has already declared ill-formed. The issue's second repro
//      (the same two declarations reached through an `extension` block) never
//      returned on the base: the compile grew without bound and was killed
//      (MEASURED: gdb shows `ExprTC::lookupMember`'s BFS frontier growing
//      inside `std::vector<TypeSymbol*>::push_back`, under
//      `sema::typecheckExpressions`; the process was OOM-killed / died with
//      `std::bad_alloc`).
//
// THE FIX. The §12.10 refusal is FATAL: the driver stops the front-end at it
// (src/driver/Driver.cpp), so no phase walks the ill-formed graph and no
// later phase's findings are reported for a program already refused.
//
// THE ORACLE. Both rows below are RED on the base and GREEN with the fix:
//
//   * R1 fails on the base because the §5.1 diagnostic IS reported there
//     (the row asserts its ABSENCE);
//   * R2 fails on the base because the compile TIMES OUT there — the
//     harness's compile deadline bounds the base's hang, so the hang is
//     reported per row ("did not finish within …") instead of wedging the
//     shard, and the row's "not a timeout" assertion fails.
//
// There is deliberately NO leak/ASan leg here: both programs are REFUSED at
// compile time, so no code is generated and there is nothing for the
// sanitizer to observe — a leak assertion over a program that never ran
// would be a vacuous oracle (CLAUDE.md's vacuous-oracle rule). The
// memory-safety net for this issue is the COMPILER-under-ASan leg on the
// same repros (`scripts/agent_check.sh --probe --asan`), which is where the
// base's unbounded growth actually lived; the lane's handback quotes it.
//
// The ADMITTING TWIN — the same shape with an ACYCLIC interface hierarchy,
// where the §5.1 argument diagnostic must STILL be reported (a fix that
// stopped the expression phase on ANY rejection, not on the §12.10 refusal,
// would silence it) — is in the lane's corpus-candidates directory, because
// a row that is green on the base pins nothing.

#include <string>

#include "support/aot_result_asserts.hpp"  // diagnosticMessageContains,
                                            // failedAtCompileTimeWithRealLocation
#include "support/aot_support.hpp"         // runAot
#include "test_harness.hpp"

using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

namespace {

// §12.10's own diagnostic, from `Resolver::checkCycleFrom`
// (src/sema/TypeResolution_Checks.cpp) — the refusal this lane's fix makes
// FATAL. The row asserts BOTH participants are named, because §12.10 says the
// compiler "reports an error naming the participating types".
const char* kCycleAtIA = "circular inheritance detected at `IA`";
const char* kCycleAtIB = "circular inheritance detected at `IB`";

// §5.1's argument-conversion diagnostic — the issue's "second, unrelated
// diagnostic". Its ABSENCE is the regression pin for R1: on the base the
// expression phase ran on the refused program and reported it.
const char* kArgumentNotConvertible = "not implicitly convertible";

// The issue's FIRST repro, VERBATIM: the two mutually-inheriting generic
// interfaces, a class that implements `IA<int>`, and ONE bad argument — so
// the program is ill-formed for the §12.10 reason ALONE.
const char* kIssueReproSecondDiagnostic = R"bzl(
module P;
public interface IA<T>: IB<T>
  method Get(v: T): int;
end IA;
public interface IB<T>: IA<T>
  method Put(v: T): int;
end IB;
public class Impl: IA<int>
  public constructor()
  end constructor;
  public method Get(v: int): int
    return v;
  end Get;
  public method Put(v: int): int
    return v;
  end Put;
end Impl;
public class Prog
  public static method Main()
    var a := new Impl();
    Console.WriteLine(a.Get("not an int"));
  end Main;
end Prog;
)bzl";

// The issue's SECOND repro, VERBATIM: the same two declarations, reached
// through a field of type `IA<int>` and an `extension` block — the shape that
// makes the expression phase walk the base chain looking for the extension's
// target (`extensionFindMatchingAncestor`, §26.5) and the member lookup
// (`ExprTC::lookupMember`).
const char* kIssueReproHang = R"bzl(
module P;
public interface IA<T>: IB<T>
  method Get(v: T): int;
end IA;
public interface IB<T>: IA<T>
  method Put(v: T): int;
end IB;
public class Holder
  public f: IA<int>;
end Holder;
extension IB
  public method Extra(x: int): int => 1;
end extension;
public class Prog
  public static method Main()
    var h := new Holder();
    Console.WriteLine(h.f.Extra(1));
  end Main;
end Prog;
)bzl";

}  // namespace

// ---------------------------------------------------------------------------
// R1 — ★ THE ISSUE'S FIRST REPRO. The program is refused for the §12.10
// cycle, and the refusal is reported ALONE: the expression phase does not
// run on the refused program, so the §5.1 argument diagnostic is NOT
// reported alongside it.
//
// Pre-fix (r30-c1): THREE diagnostics — the two §12.10 refusals AND the
// §5.1 argument-conversion error.
// ---------------------------------------------------------------------------
BEZEL_TEST(sema_circular_inheritance_phase_stop_10593,
           second_diagnostic_is_not_reported_after_the_12_10_refusal) {
    auto r = runAot(kIssueReproSecondDiagnostic);
    // The compiler REFUSED the program: it did not run it, and it did not
    // crash or hang.
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.stdoutText.empty());
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "compiler CRASHED"));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "terminated by signal"));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "did not finish within"));
    // §12.10's refusal is the verdict, and it names BOTH participants.
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kCycleAtIA));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kCycleAtIB));
    // ... and the §5.1 argument error — a SECOND cause of the same program —
    // is NOT reported.
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, kArgumentNotConvertible));
}

// ---------------------------------------------------------------------------
// R2 — ★ THE ISSUE'S SECOND REPRO. The same two declarations reached through
// the expression phase's base-chain walks: the compile is REFUSED with the
// §12.10 diagnostic instead of hanging.
//
// Pre-fix (r30-c1): the compile NEVER RETURNS — the base-type-chain walk in
// the expression phase follows the cycle without end (MEASURED: gdb shows
// `ExprTC::lookupMember` growing its BFS frontier without bound; the process
// was OOM-killed). The harness's compile deadline turns that into a
// "did not finish within" diagnostic, so the row fails on it.
// ---------------------------------------------------------------------------
BEZEL_TEST(sema_circular_inheritance_phase_stop_10593,
           expression_phase_does_not_walk_the_cyclic_base_chain) {
    auto r = runAot(kIssueReproHang);
    // The compiler REFUSED the program — it did not hang, and it did not
    // crash.
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.stdoutText.empty());
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "compiler CRASHED"));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "terminated by signal"));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "did not finish within"));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "did not terminate within"));
    // The verdict is §12.10's refusal.
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kCycleAtIA));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kCycleAtIB));
}
