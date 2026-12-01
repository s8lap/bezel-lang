// Module — §22.5 / §14.5 / §2.8.3 / #10060: a REORDERED named argument to an
// IMPORTED generic method infers T from the argument bound to the T-typed
// formal, exactly as the same call to a local method does.
//
// THE RULE. §22.5 (v0.361), *Optional parameters and named arguments*:
// "Named arguments may appear in any order after positional arguments. Each
// supplied argument binds exactly one parameter and each parameter is bound
// by at most one supplied argument." §14.5 (v0.361), *Inputs and phases*:
// "Inference runs after arity filtering and named-argument binding (§22.5)
// fix the argument-to-parameter correspondence; omitted optional parameters
// contribute nothing." The module boundary does not change the rule: an
// imported generic method infers like a local one (#4611).
//
// THE DEFECT (#10060, MEASURED on the base r30-c1 @ c9cff6b68). #9328 made
// `ExprTC::typeCall`'s LOCAL arm (src/sema/ExprTypecheck_Calls.cpp) run the
// §14.5 phase-1 unification against `bindArgsToParams`; the IMPORTED arm
// (the `importedReturnType(ms)` branch, fix #4611's phase-1 loop) still
// unified argument `pi` with formal `pi`. So `H.Id(x := 5, n := true)` over
// an imported `Id<T>(n: bool, x: T): T` bound T from `true`, typed the call
// `bool`, and `d + 1` was rejected — "operator `+` is not defined for `bool`
// operands" — while the in-order spelling printed 6.
//
// THE FIX. The binding `typeCall` computes for the local arm is computed for
// an imported callee too (the symbol's both-sources `FormalsView`), and the
// imported phase-1 loop reads it.
//
// ⚠ Every row is RED on the base. The in-order named and all-positional
// spellings are green on the base and travel as conformance-corpus
// candidates (lane contract §7). Only an `int` T is exercised: an imported
// generic method called at a T whose representation is not the compiled
// `i32` placeholder is a separate, explicit rejection (both spellings alike).

#include <string>
#include <vector>

#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::runAotModules;

namespace {

const char* kLib =
    "module U2; "
    "public class H "
    "  public static method Id<T>(n: bool, x: T): T "
    "    return x; "
    "  end Id; "
    "  public static method Def<T>(n: bool, x: T, k: int := 4): T "
    "    return x; "
    "  end Def; "
    "  public method Inst<T>(n: bool, x: T): T "
    "    return x; "
    "  end Inst; "
    "end H;";

JitResult runMain(const std::string& mainBody) {
    const std::string mainSrc =
        "module M; "
        "import System; "
        "import U2; "
        "public class Program "
        "  public static method Main(): int " + mainBody +
        "    return 0; "
        "  end Main; "
        "end Program;";
    return runAotModules({ModuleSource{"U2", kLib},
                          ModuleSource{"M", mainSrc}},
                         "M");
}

} // namespace

// ROW 1 — the issue's own repro: the T-typed formal declared SECOND, its
// argument written FIRST. Base: rejected ("operator `+` is not defined for
// `bool` operands"). Fixed: "6".
BEZEL_TEST(module_imported_generic_named_arg_inference_10060,
           issue_repro_t_typed_argument_written_first) {
    auto r = runMain(
        "    var d := H.Id(x := 5, n := true); "
        "    Console.WriteLine((d + 1).ToString()); ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "6\n");
}

// ROW 2 — a DEFAULTED trailing formal no argument binds (§14.5: "omitted
// optional parameters contribute nothing"), and an imported INSTANCE generic
// method, each reordered. Base: both rejected as `bool`. Fixed: "6" twice.
BEZEL_TEST(module_imported_generic_named_arg_inference_10060,
           defaulted_formal_and_instance_method_reordered) {
    auto r = runMain(
        "    var d := H.Def(x := 5, n := true); "
        "    Console.WriteLine((d + 1).ToString()); "
        "    var h := new H(); "
        "    var e := h.Inst(x := 5, n := true); "
        "    Console.WriteLine((e + 1).ToString()); ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "6\n6\n");
}
