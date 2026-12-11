// fix #10655 (§22.6 *The argument's static type* / §7.4 *Null narrowing* /
// §2.8.3 rule 4, v0.361): an IMPORTED OVERLOADED constructor set called with a
// §7.4-NARROWED nullable VALUE argument (`n: int?` after `if n <> null`)
// selects the non-nullable candidate, and the call then passed the narrowed
// read's `{i8 hasValue; i32}` carrier, un-extracted, to that candidate's `i32`
// parameter. The LLVM verifier refused the module and the compiler aborted on
// a LEGAL program:
//
//   Call parameter type does not match function signature!
//     %5 = load { i8, i32 }, ptr %2, align 4
//    i32  call void @"bz$Lib.Box$ctor.2"(ptr %4, { i8, i32 } %5)
//   bezelc: codegen error: IR verification failed (malformed IR emitted; ...)
//
// THE SPEC. §22.6 (v0.361): "a read of a binding §7.4 has narrowed non-null is
// of its non-nullable type". The narrowed `n` is an `int` at the call, exact
// at `constructor(x: int)`, so the call runs that constructor with the
// payload. §2.8.3 rule 4: the program types and runs the same way whichever
// artifact declared the class — the SAME class declared in the calling module
// runs (it prints the expected value on the base).
//
// THE ROOT CAUSE. Sema keeps a narrowed read's exprType at its declared `T?`
// and PUBLISHES the read (`SemaContext::markNarrowedValueRead`) wherever the
// read reaches a non-nullable value position, so `Emitter::lowerExpr`
// extracts the payload of the carrier it still loads. `checkAssignable`
// publishes it (#6674), and the single-constructor arm of
// `ExprTC::checkImportedNewExprArgs` runs `checkAssignable` per argument. The
// OVERLOADED arm (#5206 / #5213) ranks the candidates with `resolveOverload`
// and publishes the winner (`setResolvedNewCtor`), but never judged the
// arguments against the winner's formals — so a narrowed argument at the
// winner's non-nullable formal was never published.
//
// Two shapes reach it: a `(int?)` / `(int)` pair, which selects `(int)` since
// the §22.6 static-type grading (#6593 (a)); and a `(string)` / `(int)` pair,
// which aborted on the base before #6593 (a) too.
//
// ⚠ Every row is RED on the base (the verifier abort). The same-module twin of
// each program, and the reference-typed shapes (`Dog?`, `string?`, which have
// no carrier), are green on the base and go to the conformance corpus, not
// here (lane contract §7).

#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "support/aot_support.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::runAotModules;

namespace {

// `Box` is the issue's `(int?)` / `(int)` pair; `Pick` is its `(string)` /
// `(int)` pair (the shape that aborted on the base before #6593 (a)); `Two`
// takes a narrowed argument in its SECOND position, beside a plain one.
const char* kLib =
    "module Lib; "
    "public class Box "
    "  public K: int; "
    "  public constructor(x: int?) K := 1; end constructor; "
    "  public constructor(x: int) K := x * 10; end constructor; "
    "end Box; "
    "public class Pick "
    "  public K: int; "
    "  public constructor(x: string) K := 1; end constructor; "
    "  public constructor(x: int) K := x; end constructor; "
    "end Pick; "
    "public class Two "
    "  public K: int; "
    "  public constructor(a: string, b: int) K := 1; end constructor; "
    "  public constructor(a: int, b: int) K := a * 100 + b; end constructor; "
    "end Two;";

std::string appSource(const std::string& members) {
    return "module App; import System; import Lib; "
           "public class Program " + members +
           "  public static method Main(): int "
           "    Run(5); "
           "    return 0; "
           "  end Main; "
           "end Program;";
}

JitResult runImported(const std::string& members) {
    return runAotModules({ModuleSource{"Lib", kLib},
                          ModuleSource{"App", appSource(members)}},
                         "App");
}

// The program compiled (no verifier abort), ran to completion and printed
// EXACTLY the expected output.
void expectRan(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

}  // namespace

// The issue's repro (`Lib.bzl` / `M3.bzl`): inside the narrowing the read is
// an `int`, exact at `Box(int)`, whose body stores `x * 10` = 50. Outside it
// the read is the declared `int?`, exact at `Box(int?)` = 1.
//
// RED on the base: IR verification failed (`{ i8, i32 }` passed to `i32`).
BEZEL_TEST(xmod_imported_overloaded_ctor_narrowed_arg_10655,
           nullable_pair_narrowed_param_selects_int_and_runs_spec_22_6) {
    JitResult r = runImported(
        "  public static method Run(n: int?) "
        "    if n <> null then "
        "      Console.WriteLine(new Box(n).K); "
        "    end if; "
        "    Console.WriteLine(new Box(n).K); "
        "  end Run; ");
    expectRan(r, "50\n1\n");
}

// The issue's pre-existing shape (`Lib5.bzl` / `M5.bzl`): `(string)` /
// `(int)`, the narrowed `int` read is exact at `Pick(int)` = 5.
//
// RED on the base: the same verifier abort.
BEZEL_TEST(xmod_imported_overloaded_ctor_narrowed_arg_10655,
           string_int_pair_narrowed_param_selects_int_and_runs_spec_22_6) {
    JitResult r = runImported(
        "  public static method Run(n: int?) "
        "    if n <> null then "
        "      Console.WriteLine(new Pick(n).K); "
        "    end if; "
        "  end Run; ");
    expectRan(r, "5\n");
}

// §7.4: a declaration's initializer narrows a declared-nullable local, so the
// local `m` is an `int` at the call; and a narrowed read in the SECOND
// argument position, beside a plain `int` one: `Two(int, int)` stores
// 5 * 100 + 7 = 507.
//
// RED on the base: the same verifier abort (the `int?` carrier at `Pick(int)`
// and the second `int?` carrier at `Two`'s second `int`).
BEZEL_TEST(xmod_imported_overloaded_ctor_narrowed_arg_10655,
           initializer_narrowed_local_and_second_position_spec_7_4) {
    JitResult r = runImported(
        "  public static method Run(n: int) "
        "    var m: int? := n; "
        "    Console.WriteLine(new Pick(m).K); "
        "    var w: int? := null; "
        "    if n > 0 then w := 7; end if; "
        "    if w <> null then "
        "      Console.WriteLine(new Two(n, w).K); "
        "    end if; "
        "  end Run; ");
    expectRan(r, "5\n507\n");
}
