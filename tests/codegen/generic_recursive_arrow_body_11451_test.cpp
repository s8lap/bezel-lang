// fix #11451 / §14.1 / §22.2 / §19.3 (v0.377): a GENERIC method that calls
// ITSELF from inside a `case` arm KILLED THE COMPILER (SIGSEGV, core
// dumped) — the crash is in the compiler's own instantiation walk, before any
// code is emitted, with no diagnostic at all.
//
// THE FAULT. A generic method with an EXPRESSION body (`=> expr`) is lowered
// by INLINING its body into the CALLER's function (codegen's
// `emitInlineGenericMethod` inline route): the body is lowered at the call
// site, with the parameters bound into the caller's stack slots. That route
// is fine for a body that does not call back into the method — but a
// self-call makes the inline expand FOREVER: lowering the body reaches the
// self-call, which inlines the body again, which reaches the self-call …
// The compiler's recursion, not the program's, and it ends in a stack
// overflow.
//
// MEASURED. The issue's repro (`Rr<T>` calling itself from a `case` arm over
// `G<int>.A(n)`) died with exit 139 and no "bezelc:" message. The trigger is
// the EXPRESSION body, not the `case`: the same self-call in an `if`
// expression crashes identically, and the same method with a BLOCK body
// compiles and runs (the block body's route is the MONOMORPHISATION route —
// `emitGenericSpecialization` -> `buildSpecializedMethodFn` — which mints a
// REAL per-instantiation function, so the self-call inside it is an ordinary
// recursive call in the generated program).
//
// THE FIX. The inline route now records the method it is inlining (the inline
// route's frames, `codegen/InlineGenericFrames.hpp`), and a call that reaches a
// method ALREADY being inlined takes the MONOMORPHISATION route instead of
// inlining again. The specialised function is cached (`specializedMethods_`),
// so the call inside it hits the cache and becomes an ordinary recursive call
// in the GENERATED program. §22.2: "`=> expression` replaces the block" — so
// the arrow body and its block twin now agree, and a recursive generic method
// is lowered the same way whichever spelling it uses.
//
// The rows below are the shapes: the issue's repro verbatim, the `if`-
// expression twin, the INSTANCE-method form, and the MUTUAL-recursion form
// (two generic methods calling each other). The BLOCK-bodied twin and the
// NON-GENERIC twin are the CONTROLS: they worked before the fix and must
// keep working.

#include "support/aot_support.hpp"  // runAot / runAotOut — AOT test harness
#include "test_harness.hpp"

using bezel::test::runAot;
using bezel::test::runAotOut;

namespace {
int run(const std::string& prog) {
    auto r = runAot(prog);
    return r.ran ? r.exitCode : -999;
}

// ── (a) THE ISSUE'S REPRO, VERBATIM.
//
// `Rr<T>` — a generic method with an EXPRESSION body — calls ITSELF from
// inside a `case` arm. Pre-fix the compiler died with SIGSEGV (exit 139)
// and no diagnostic; the issue says the program must compile and print `5`.
const char* kIssueRepro =
    "module M; "
    "import System; "
    "public choice G<T> "
    "  A(X: T), "
    "  B(X: T, Y: T), "
    "  None; "
    "end G; "
    "public class F "
    "  static method Rr<T>(z: T, n: int): string "
    "    => (case G<int>.A(n) of A(0) => $\"{z}\", "
    "               A(m) => Rr<T>(z, m - 1), _ => \"x\"); "
    "  public static method Mk<T>(z: T): string "
    "    var c := G<int>.A(1); "
    "    return (case c of A(x) => Rr<T>(z, 3), _ => \"n\"); "
    "  end Mk; "
    "end F; "
    "public class Program "
    "  public static method Main(): int "
    "    Console.WriteLine(F.Mk<long>(5)); "
    "    return 0; "
    "  end Main; "
    "end Program; ";

// ── (b) The `if`-expression twin: the same self-call, NOT in a `case` arm.
//
// This is the row that shows the trigger is the EXPRESSION body, not the
// `case`: the issue's "the same generic method with the recursion in an `if`
// instead of a `case` arm" row, written with the arrow body the issue's own
// repro uses. Pre-fix: SIGSEGV. With the fix: 5.
const char* kIfExpressionTwin =
    "module M; "
    "import System; "
    "public class F "
    "  static method R<T>(n: int): int "
    "    => (if n = 0 then 5 else R<T>(n - 1)); "
    "end F; "
    "public class Program "
    "  public static method Main(): int "
    "    return F.R<int>(3); "
    "  end Main; "
    "end Program; ";

// ── (c) The INSTANCE-method form: the self-call in an instance method with
// an EXPRESSION body.
//
// The base case reads `this` (`N`), so the row also pins that the receiver
// is bound correctly on the MONOMORPHISATION route the fix takes.
// Pre-fix: SIGSEGV. With the fix: 7.
const char* kInstanceForm =
    "module M; "
    "import System; "
    "public class F "
    "  public N: int; "
    "  public constructor(n: int) N := n; end constructor; "
    "  public method Down<T>(z: T, n: int): int "
    "    => (if n = 0 then N else Down<T>(z, n - 1)); "
    "end F; "
    "public class Program "
    "  public static method Main(): int "
    "    var f := new F(7); "
    "    return f.Down<long>(5, 3); "
    "  end Main; "
    "end Program; ";

// ── (d) The MUTUAL-recursion form: two generic methods calling each other.
//
// The inline expansion is unbounded for a CYCLE of generic methods just as
// it is for a direct self-call. Pre-fix: SIGSEGV. With the fix: 1
// (A(3) -> B(2) -> A(1) -> B(0) -> 1).
const char* kMutualRecursion =
    "module M; "
    "import System; "
    "public class F "
    "  static method A<T>(n: int): int "
    "    => (if n = 0 then 0 else B<T>(n - 1)); "
    "  static method B<T>(n: int): int "
    "    => (if n = 0 then 1 else A<T>(n - 1)); "
    "end F; "
    "public class Program "
    "  public static method Main(): int "
    "    return F.A<int>(3); "
    "  end Main; "
    "end Program; ";

// ── (e) The BLOCK-bodied twin — THE CONTROL.
//
// §22.2: "`=> expression` replaces the block". The block body's route was
// already the monomorphisation route, so this row was green BEFORE the fix
// and must stay green: it is the positive control that the fix does not
// change the working shape.
const char* kBlockBodiedTwin =
    "module M; "
    "import System; "
    "public class F "
    "  static method R<T>(n: int): int "
    "    if n = 0 then return 5; end if; "
    "    return R<T>(n - 1); "
    "  end R; "
    "end F; "
    "public class Program "
    "  public static method Main(): int "
    "    return F.R<int>(3); "
    "  end Main; "
    "end Program; ";

// ── (f) The NON-GENERIC twin — THE CONTROL.
//
// The issue's own neighbouring row: "the same method with the type parameter
// removed (`Rr(z: long, n: int)`) | compiles and runs". Green before the
// fix and after it.
const char* kNonGenericTwin =
    "module M; "
    "import System; "
    "public choice G<T> "
    "  A(X: T), "
    "  None; "
    "end G; "
    "public class F "
    "  static method Rr(z: long, n: int): string "
    "    => (case G<int>.A(n) of A(0) => $\"{z}\", "
    "               A(m) => Rr(z, m - 1), _ => \"x\"); "
    "end F; "
    "public class Program "
    "  public static method Main(): int "
    "    Console.WriteLine(F.Rr(5, 3)); "
    "    return 0; "
    "  end Main; "
    "end Program; ";

}  // namespace

// ---------------------------------------------------------------------------
// (a) THE KEYSTONE REPRO — the issue's program, verbatim.
//
// Pre-fix the COMPILER died (SIGSEGV, exit 139), so the program never ran
// and `runAotOut` returned the "<did-not-run>" sentinel. With the fix the
// program compiles and prints `5` — the value the issue names.
// ---------------------------------------------------------------------------

BEZEL_TEST(generic_recursive_arrow_body_11451,
           issue_repro_prints_the_recursed_value_spec_14_1) {
    BEZEL_EXPECT_EQ(runAotOut(std::string(kIssueRepro)), "5");
}

// ---------------------------------------------------------------------------
// (b) The `if`-expression twin — the trigger is the EXPRESSION body, not the
// `case` arm.
// ---------------------------------------------------------------------------

BEZEL_TEST(generic_recursive_arrow_body_11451,
           if_expression_twin_recurses_spec_14_1) {
    BEZEL_EXPECT_EQ(run(std::string(kIfExpressionTwin)), 5);
}

// ---------------------------------------------------------------------------
// (c) The INSTANCE-method form.
// ---------------------------------------------------------------------------

BEZEL_TEST(generic_recursive_arrow_body_11451,
           instance_method_form_recurses_spec_14_1) {
    BEZEL_EXPECT_EQ(run(std::string(kInstanceForm)), 7);
}

// ---------------------------------------------------------------------------
// (d) The MUTUAL-recursion form — a CYCLE of generic methods.
// ---------------------------------------------------------------------------

BEZEL_TEST(generic_recursive_arrow_body_11451,
           mutual_recursion_between_generic_methods_spec_14_1) {
    BEZEL_EXPECT_EQ(run(std::string(kMutualRecursion)), 1);
}

// ---------------------------------------------------------------------------
// (e) The BLOCK-bodied twin — THE CONTROL (green before and after).
// ---------------------------------------------------------------------------

BEZEL_TEST(generic_recursive_arrow_body_11451,
           block_bodied_twin_still_recurses_spec_22_2) {
    BEZEL_EXPECT_EQ(run(std::string(kBlockBodiedTwin)), 5);
}

// ---------------------------------------------------------------------------
// (f) The NON-GENERIC twin — THE CONTROL (green before and after).
// ---------------------------------------------------------------------------

BEZEL_TEST(generic_recursive_arrow_body_11451,
           non_generic_twin_still_recurses_spec_14_1) {
    BEZEL_EXPECT_EQ(runAotOut(std::string(kNonGenericTwin)), "5");
}
