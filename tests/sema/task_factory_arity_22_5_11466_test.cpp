// fix #11466 (stdlib §6.7, §22.5, §22.6, v0.377) — the ARITY and the §22.5
// NAME surface of the `Task` static factories.
//
// THE DEFECT (measured on this lane's base, `51cdea943`, `build/bezelc`):
//
//   var t := Task.FromCancelled<int>(5);
//     -> COMPILED, exit 0, printed "ok"
//
// stdlib §6.7 (v0.377) declares `public static method FromCancelled<T>():
// Task<T>;` — a factory with NO parameter — and the same section's note
// spells the intended spelling out: "`Task<int>` is wanted write
// `FromException<int>(ex)` or `FromCancelled<int>()`". The surplus argument
// was taken and DISCARDED, and the program ran.
//
// WHY NOTHING REFUSED IT. A built-in member has no MethodSymbol, so
// `checkCallArity` — the §22.5 binder every user call goes through — never
// ran for it, and the ONE built-in parameter table
// (`common::kBuiltinParams`) carried NO row for `FromCancelled` at all: its
// `Task` rows were `Delay` alone, with NO parameter NAMES. So the arity
// question had no answer to read, and the §22.5 NAME surface was absent —
// `Task.Delay(milliseconds := 5)` was accepted by ACCIDENT (the name was
// ignored and the argument bound positionally), `Task.Delay(bogus := 5)` was
// accepted too, and `Task.Delay(token := t, milliseconds := 5)` was FALSELY
// refused (the token bound to `milliseconds` and the §5.1 gate rejected it).
//
// THE FIX transcribes stdlib §6.7's declared forms into that ONE table, so
// the arity question has an answer, and the shared §22.5 binder draws it.
//
// §22.6 (v0.377), *Overloading*, the resolution road-map's first stage: "1.
// Arity filtering and named-argument-to-parameter binding — §22.5", and its
// last: "7. Failing a unique winner: the ambiguity error (or, with no
// applicable candidate at all, the no-candidate error)". §22.5 (v0.377):
// "Each supplied argument binds exactly one parameter and each parameter is
// bound by at most one supplied argument".
//
// THE REJECTION ORACLE is the diagnostic text plus a real location
// (`failedAtCompileTimeWithRealLocation`), never the absence of a diagnostic.
// The ACCEPTING rows assert the program's OUTPUT, so a row that would go
// green on a program that prints the wrong thing cannot.
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotOut;
using bezel::test::failedAtCompileTimeWithRealLocation;

namespace {

// The rejection oracle: the named diagnostic, at a real location, and the
// compiler did not merely abort.
void expectRefused(const JitResult& r, const std::string& needle) {
    bool found = false;
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.severity == bezel::Severity::Error &&
            d.message.find(needle) != std::string::npos)
            found = true;
    BEZEL_EXPECT_TRUE(found);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
}

// The program the row runs. `body` is the statement(s); `pre` the locals.
std::string prog(const std::string& pre, const std::string& body) {
    return R"(
module M;
import System;
import System.Threading;
public class Program
  public static method Main(): int
)" + pre + R"(
)" + body + R"(
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
)";
}

// The §22.5 binder's OWN sentence for an over-supplied argument list — the
// one a USER method call draws for the same mistake (the issue's control
// row: "call to `M` supplies 1 argument(s) but the parameter list has 0
// (§22.5)").
const char* kTooMany = "supplies 1 argument(s) but the parameter list has 0";

// The §22.5 binder's OWN sentence for an under-supplied argument list.
const char* kMissingRequired = "required parameter `value` is not supplied";

}  // namespace

// ---------------------------------------------------------------------------
// THE REPRO: the issue's own program, with the surplus argument.
// ---------------------------------------------------------------------------

// stdlib §6.7 declares `FromCancelled<T>(): Task<T>` — NO parameter. The
// supplied `5` binds no parameter, so no candidate applies (§22.6) and the
// call is a compile error.
BEZEL_TEST(task_factory_arity_22_5_11466,
           spec_22_6_from_cancelled_with_a_surplus_argument_is_refused) {
    auto r = runAot(prog("", "    using var t := Task.FromCancelled<int>(5);"));
    expectRefused(r, kTooMany);
}

// ---------------------------------------------------------------------------
// THE FIRST BOUNDARY CONTROL.
//
// The suite keeps at most two rows that are green on the BASE arm (the
// owner's ruling of 2026-11-12: a row green on the base pins nothing, and a
// control a spec sentence decides belongs to the CONFORMANCE CORPUS, not to
// the gtest suite). This is one of the two exceptions; it is RED under a
// wrong fix that reworks the shared section 22.5 binder's sentences -- the
// issue's whole claim is that the built-in factories draw the USER path's
// sentence, and this row is that claim's other half.
// ---------------------------------------------------------------------------

// The CONTROL the issue names: a USER method with no parameter, called with
// one argument, is refused with the SAME sentence. It is the row that shows
// the arity check exists and works over user code, so the acceptance above
// was specific to the standard library's declaration.
BEZEL_TEST(task_factory_arity_22_5_11466,
           spec_22_5_control_a_user_method_with_no_parameter_is_refused) {
    auto r = runAot(R"(
module M;
import System;
public class Program
  public static method Main(): int
    M2(1);
    Console.WriteLine("ok");
    return 0;
  end Main;
  private static method M2()
  end M2;
end Program;
)");
    expectRefused(r, kTooMany);
}

// ---------------------------------------------------------------------------
// THE ARITY GATE over the whole declared surface.
// ---------------------------------------------------------------------------

// stdlib §6.7: `FromResult<T>(value: T): Task<T>` — ONE parameter.
BEZEL_TEST(task_factory_arity_22_5_11466,
           spec_22_6_from_result_with_a_surplus_argument_is_refused) {
    auto r = runAot(prog("", "    using var t := Task.FromResult<int>(5, 6);"));
    expectRefused(r, "supplies 2 argument(s) but the parameter list has 1");
}

// stdlib §6.7: `FromException<T>(owned exception: Exception): Task<T>` — ONE
// parameter.
BEZEL_TEST(task_factory_arity_22_5_11466,
           spec_22_6_from_exception_with_a_surplus_argument_is_refused) {
    auto r = runAot(
        prog("", "    using var t := Task.FromException<int>(new Exception(\"x\"), 7);"));
    expectRefused(r, "supplies 2 argument(s) but the parameter list has 1");
}

// stdlib §6.7: `WhenAll(tasks: Array<Task>): Task` — ONE parameter.
BEZEL_TEST(task_factory_arity_22_5_11466,
           spec_22_6_when_all_with_a_surplus_argument_is_refused) {
    auto r = runAot(prog("", "    using var t := Task.WhenAll(new Array<Task>(), 1);"));
    expectRefused(r, "supplies 2 argument(s) but the parameter list has 1");
}

// stdlib §6.7: `Delay(milliseconds: int, token: <the §6.1 token> := ...)` —
// TWO parameters, one of them DEFAULTED, so the declared minimum is ONE.
BEZEL_TEST(task_factory_arity_22_5_11466,
           spec_22_6_delay_with_a_surplus_argument_is_refused) {
    auto r = runAot(prog("", "    using var t := Task.Delay(5, 6, 7);"));
    expectRefused(r, "supplies 3 argument(s) but the parameter list has 2");
}

// The under-supply half: the declared parameter is REQUIRED, so the call
// binds no parameter and no candidate applies.
BEZEL_TEST(task_factory_arity_22_5_11466,
           spec_22_6_from_result_without_its_parameter_is_refused) {
    auto r = runAot(prog("", "    using var t := Task.FromResult<int>();"));
    expectRefused(r, kMissingRequired);
}

// stdlib §6.7's `Delay` declares `milliseconds` REQUIRED.
BEZEL_TEST(task_factory_arity_22_5_11466,
           spec_22_6_delay_without_its_parameter_is_refused) {
    auto r = runAot(prog("", "    using var t := Task.Delay();"));
    expectRefused(r, "required parameter `milliseconds` is not supplied");
}

// The module-qualified spelling (`System.Threading.Task`) is the SAME head
// (§2.7 rule 2: a qualified name denotes the same entity), so the same
// arity question is asked of it.
BEZEL_TEST(task_factory_arity_22_5_11466,
           spec_2_7_qualified_task_head_has_the_same_arity_rule) {
    auto r = runAot(
        prog("", "    using var t := System.Threading.Task.FromCancelled<int>(5);"));
    expectRefused(r, kTooMany);
}

// The generic-instantiation spelling (`Task<int>.FromResult`) is the same
// head too.
BEZEL_TEST(task_factory_arity_22_5_11466,
           spec_2_7_generic_task_head_has_the_same_arity_rule) {
    auto r = runAot(prog("", "    using var t := Task<int>.FromResult(5, 6);"));
    expectRefused(r, "supplies 2 argument(s) but the parameter list has 1");
}

// ---------------------------------------------------------------------------
// THE §22.5 NAME SURFACE.
// ---------------------------------------------------------------------------

// §22.5: "a named argument binds the parameter it names". A name that names
// no declared parameter binds nothing, so the call is a compile error — the
// binder's own sentence.
BEZEL_TEST(task_factory_arity_22_5_11466,
           spec_22_5_an_unknown_name_on_a_task_factory_is_refused) {
    auto r = runAot(prog("", "    using var t := Task.Delay(bogus := 5);"));
    expectRefused(r, "the named arguments match none of the declared overloads");
}

// The same for a factory with ONE declared parameter.
BEZEL_TEST(task_factory_arity_22_5_11466,
           spec_22_5_an_unknown_name_on_from_result_is_refused) {
    auto r = runAot(prog("", "    using var t := Task.FromResult<int>(bogus := 5);"));
    expectRefused(r, "has no parameter named `bogus`");
}

// THE SECOND BOUNDARY CONTROL -- the `duration` NAME of stdlib section 6.7's
// `TimeSpan` overload. It is RED under a wrong fix that transcribes the
// `TimeSpan` form under the `int` form's name (or drops the form), which
// would refuse the declared spelling.
//
// The other base-green rows of this lane's matrix -- the declared spellings
// of `FromCancelled` / `FromResult` / `Delay`, the named `value` argument,
// and the USER class named `Task` -- are in the lane's `corpus-candidates/`
// directory for the harvest lane.

// stdlib §6.7's `Delay(duration: <the §2.5 duration>, ...)` overload — the
// declared name of the TimeSpan form.
BEZEL_TEST(task_factory_arity_22_5_11466,
           spec_6_7_delay_with_a_timespan_duration_still_compiles) {
    BEZEL_EXPECT_EQ(
        runAotOut(prog("    var sp := TimeSpan.FromMilliseconds(5);",
                       "    using var t := Task.Delay(duration := sp);")),
        "ok");
}

// THE SEMANTIC ROW: a REORDERED named argument must reach the parameter it
// names. `Task.Delay(token := t, milliseconds := 5)` binds the `token`
// parameter to the token and the `milliseconds` parameter to the 5 — so the
// delay is cancelled at once, and the task reports `IsCancelled`.
//
// Before the fix this call was REFUSED (the token bound to `milliseconds`
// positionally and the §5.1 gate rejected it), so the row is RED without
// the fix.
BEZEL_TEST(task_factory_arity_22_5_11466,
           spec_22_5_a_reordered_named_argument_reaches_its_parameter) {
    BEZEL_EXPECT_EQ(
        runAotOut(prog("    using var src := new CancellationTokenSource();\n"
                       "    src.Cancel();",
                       "    using var t := Task.Delay(token := src.Token, milliseconds := 5000);\n"
                       "    Console.WriteLine(t.IsCancelled);")),
        "True\nok");
}

// §22.5 (v0.377): the arguments of a call are evaluated in textual order,
// whatever parameters they bind. The token's argument is written first, so
// its trace line comes first.
BEZEL_TEST(task_factory_arity_22_5_11466,
           spec_22_5_reordered_named_arguments_are_evaluated_in_textual_order) {
    BEZEL_EXPECT_EQ(runAotOut(R"BZ(module M;
import System;
import System.Threading;
import System.Threading.Tasks;
public class P
  static method T(s: string, n: int): int
    Console.WriteLine(s); return n;
  end T;
  static method K(s: string, c: CancellationTokenSource): CancellationToken
    Console.WriteLine(s); return c.Token;
  end K;
  public static async method Main(): Task<int>
    using var c := new CancellationTokenSource(); await Task.Delay(token := P.K("tok", c), milliseconds := P.T("ms", 1)); Console.WriteLine("ok");
    return 0;
  end Main;
end P;
)BZ"),
        "tok\nms\nok");
}
