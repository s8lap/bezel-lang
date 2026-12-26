// Spec-derived regression test for issue #11505 — a NAMED ARGUMENT at a
// NULL-CONDITIONAL call of a function value (`g?(x := 1)`) must be refused
// with the rule and the text the PLAIN call (`g(x := 1)`) already has.
//
// §27.1 (v0.377), verbatim:
//
//   "A call through a function-typed value admits no named argument
//    (#4085). The named form (`Identifier :=`, §22.5) at an invocation whose
//    callee is a function-typed value — a parameter, local, field, or property
//    of function type, or any expression of one — is a compile error naming
//    this rule, at the plain invocation form and at the null-conditional form
//    `e?(…)` over a nullable function type (§27.2, §27.7) alike: the
//    treatment §23.5 gives an index position, for the same reason — the names
//    a function type may declare are documentation, not caller-bindable
//    surface, and a function type declares no defaults, so §22.5's
//    optional-parameter and named-binding machinery is never reached. The
//    form is rejected, not bound by position: a name accepted and then ignored
//    could spell one binding and perform another (`caller(b := 2, a := 100)`
//    against `(a: int, b: int) -> int` read as a swap and ran as
//    `caller(2, 100)`)."
//
// §27.7 (v0.377), verbatim: "Both forms are positional: the named-argument
// form is not admitted at a call through a function-typed value (§27.1)."
//
// MEASURED ON THE BASE (the parent of this fix), `bezelc <file>.bzl -o <out>`:
//
//   module M;
//   class Program
//     public static method Main(): int
//       var g: ((int) -> int)? := null;
//       var r := g?(x := 1);
//       Console.WriteLine("ok");
//       return 0;
//     end Main;
//   end Program;
//
//   compiled CLEAN (no error, no warning) and the program ran and exited 0
//   printing `ok`. The name was DROPPED and the argument bound by its
//   textual POSITION — the same silent wrong-value the plain form had
//   (#4085), because the codegen layer discards a call argument's name and
//   binds by position.
//
// WHY THE PLAIN FORM WAS ALREADY REFUSED AND THIS ONE WAS NOT. The two call
// forms are DIFFERENT AST NODES: the plain form is an `ast::CallExpr`, the
// null-conditional form is an `ast::NullCondCallExpr` (§7.6's `?(...)`
// spelling). The §27.1 check lived in the `ast::CallExpr` path only, so the
// null-conditional form never reached it.
//
// THE FIX: ONE check for BOTH forms — `sema::rejectNamedArgsAtFunctionValueCall`
// (src/sema/FunctionValueNamedArg.hpp), which also builds the diagnostic
// TEXT, so the two forms cannot drift apart.
//
// ── WHAT THIS PINS ────────────────────────────────────────────────────────
//
// (1) The REJECT shape, on every callee family §27.1 names ("a parameter,
//     local, field, or property of function type, or any expression of
//     one") and on the §27.7 spelling: a local, a field, a property, an
//     indexed element, a call result, an IMPORTED member, and a
//     parenthesised callee. The §27.1 diagnostic TEXT is the discriminator
//     (NOT `hasErrors()` alone — pre-fix the same source compiled clean and
//     ran, so the base arm is green and the fix's arm is the first refusal).
// (2) The ACCEPT surface, as this suite's TWO named boundary controls: a
//     POSITIONAL null-conditional call still works (the admitting twin of
//     the raise row), and a METHOD called through `?.` (`h?.M(a := 1, b := 2)`)
//     still honours §22.5's named form — §27.1's rule is about the call
//     THROUGH A FUNCTION-TYPED VALUE, not about the `?.` MEMBER call.
//
// The other accept shapes (the plain method call with named arguments, the
// `?.` member call, the positional null-conditional call over a field, a
// property, an indexed element, a call result and an imported member) are
// conformance-corpus CANDIDATES, not gtest rows: they are green on the base
// and pin nothing about this fix. They are in the lane's
// `corpus-candidates/` directory.

#include <string>
#include <vector>

#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::ModuleSource;
using bezel::test::runAot;

namespace {

// The discriminator: at least one §27.1 "calls are positional" diagnostic
// naming `not admitted at a function-value call site` plus the §-citation.
// NOT `hasErrors()` alone — pre-fix, the same source compiled clean and ran
// (a silent wrong-value), so the base arm is green on every shape below.
bool rejectsAsNamedFnArg(const std::string& program) {
    auto r = runAot(program);
    for (const auto& d : r.diagnostics.diagnostics()) {
        if (d.severity == bezel::Severity::Error &&
            d.message.find("not admitted at a function-value call site") !=
                std::string::npos &&
            d.message.find("\xC2\xA7""27.1") != std::string::npos)
            return true;
    }
    return false;
}

// The same, for a multi-module program (the IMPORTED member shape).
bool rejectsAsNamedFnArgModules(const std::string& lib,
                                const std::string& app) {
    auto r = bezel::test::runAotModules(
        {ModuleSource{"Lib", lib}, ModuleSource{"App", app}}, "App");
    for (const auto& d : r.diagnostics.diagnostics()) {
        if (d.severity == bezel::Severity::Error &&
            d.message.find("not admitted at a function-value call site") !=
                std::string::npos &&
            d.message.find("\xC2\xA7""27.1") != std::string::npos)
            return true;
    }
    return false;
}

// A class holding the function-typed members the field / property / call-
// result shapes read.
const char* kHolder =
    "module M; "
    "import System; "
    "public class H "
    "  public F: ((int) -> int)? := null; "
    "  public property P: ((int) -> int)? "
    "    get => null; "
    "  end P; "
    "  public static method Mk(): ((int) -> int)? => null; "
    "  public method M(a: int, b: int): int => a * 100 + b; "
    "end H; ";

std::string prog(const std::string& body) {
    return std::string(kHolder) +
           "public class Program "
           "  public static method Main(): int " +
           body + "  end Main; "
           "end Program; ";
}

}  // namespace

// ── REJECT: the named form at a null-conditional call (§27.1 / §27.7) ─────

// The issue's exact repro: a LOCAL of nullable function type.
BEZEL_TEST(function_value_named_arg_null_cond_11505,
           named_arg_at_a_null_conditional_call_of_a_local_is_rejected_spec_27_1) {
    BEZEL_EXPECT_TRUE(rejectsAsNamedFnArg(prog(
        "var g: ((int) -> int)? := null; "
        "var r := g?(x := 1); "
        "Console.WriteLine(\"ok\"); "
        "return 0; ")));
}

// A FIELD of function type (§27.1 names it beside the local).
BEZEL_TEST(function_value_named_arg_null_cond_11505,
           named_arg_at_a_null_conditional_call_of_a_field_is_rejected_spec_27_1) {
    BEZEL_EXPECT_TRUE(rejectsAsNamedFnArg(prog(
        "var h := new H(); "
        "var r := h.F?(x := 1); "
        "Console.WriteLine(\"ok\"); "
        "return 0; ")));
}

// A PROPERTY of function type (§27.1 names it beside the local).
BEZEL_TEST(function_value_named_arg_null_cond_11505,
           named_arg_at_a_null_conditional_call_of_a_property_is_rejected_spec_27_1) {
    BEZEL_EXPECT_TRUE(rejectsAsNamedFnArg(prog(
        "var h := new H(); "
        "var r := h.P?(x := 1); "
        "Console.WriteLine(\"ok\"); "
        "return 0; ")));
}

// An INDEXED ELEMENT of function type (§27.1's "or any expression of one").
BEZEL_TEST(function_value_named_arg_null_cond_11505,
           named_arg_at_a_null_conditional_call_of_an_indexer_element_is_rejected_spec_27_1) {
    BEZEL_EXPECT_TRUE(rejectsAsNamedFnArg(
        "module M; "
        "import System; "
        "public class H "
        "  public F: [2]((int) -> int)? := [null, null]; "
        "end H; "
        "public class Program "
        "  public static method Main(): int "
        "    var h := new H(); "
        "    var r := h.F[0]?(x := 1); "
        "    Console.WriteLine(\"ok\"); "
        "    return 0; "
        "  end Main; "
        "end Program; "));
}

// A CALL RESULT of function type (§27.1's "or any expression of one").
BEZEL_TEST(function_value_named_arg_null_cond_11505,
           named_arg_at_a_null_conditional_call_of_a_call_result_is_rejected_spec_27_1) {
    BEZEL_EXPECT_TRUE(rejectsAsNamedFnArg(prog(
        "var r := H.Mk()?(x := 1); "
        "Console.WriteLine(\"ok\"); "
        "return 0; ")));
}

// An IMPORTED member of function type — the callee crosses the module
// boundary (§2.8), and the §27.1 rule is the same there.
BEZEL_TEST(function_value_named_arg_null_cond_11505,
           named_arg_at_a_null_conditional_call_of_an_imported_member_is_rejected_spec_27_1) {
    BEZEL_EXPECT_TRUE(rejectsAsNamedFnArgModules(
        "module Lib; "
        "import System; "
        "public class L "
        "  public F: ((int) -> int)? := null; "
        "end L; ",
        "module App; "
        "import System; "
        "import Lib; "
        "public class Program "
        "  public static method Main(): int "
        "    var l := new L(); "
        "    var r := l.F?(x := 1); "
        "    Console.WriteLine(\"ok\"); "
        "    return 0; "
        "  end Main; "
        "end Program; "));
}

// A PARENTHESISED callee — §27.1's "any expression of one" again.
BEZEL_TEST(function_value_named_arg_null_cond_11505,
           named_arg_at_a_null_conditional_call_of_a_parenthesised_callee_is_rejected_spec_27_1) {
    BEZEL_EXPECT_TRUE(rejectsAsNamedFnArg(prog(
        "var g: ((int) -> int)? := null; "
        "var r := (g)?(x := 1); "
        "Console.WriteLine(\"ok\"); "
        "return 0; ")));
}

// TWO named arguments at one null-conditional call: §27.1 rejects the FORM,
// so every offending argument is reported (one diagnostic per name, each at
// its own line and column).
BEZEL_TEST(function_value_named_arg_null_cond_11505,
           two_named_args_at_a_null_conditional_call_are_rejected_spec_27_1) {
    BEZEL_EXPECT_TRUE(rejectsAsNamedFnArg(prog(
        "var g: ((int, int) -> int)? := null; "
        "var r := g?(x := 1, y := 2); "
        "Console.WriteLine(\"ok\"); "
        "return 0; ")));
}

// ── CONTROL 1: the admitting twin — a POSITIONAL null-conditional call ─────
//
// The twin of the raise row above: the same shape with a legal value. It is
// green on the BASE arm and on the fix's arm, and it is RED under the
// plausible wrong fix that rejects EVERY null-conditional call (a fix that
// closed the hole by refusing the `?(...)` spelling altogether instead of
// refusing the named form).
BEZEL_TEST(function_value_named_arg_null_cond_11505,
           positional_arg_at_a_null_conditional_call_still_works_spec_27_1) {
    auto r = runAot(prog(
        "var g: ((int) -> int)? := lambda(x) => x + 1; "
        "var r := g?(41); "
        "return r ?? 0; "));
    BEZEL_EXPECT_TRUE(r.ran);
    // The callee returns 42; the null-conditional call's result is `42?`.
    BEZEL_EXPECT_EQ(r.exitCode, 42);
}

// ── CONTROL 2: a METHOD through `?.` keeps §22.5's named form ─────────────
//
// §27.1's rule is about the call THROUGH A FUNCTION-TYPED VALUE. The `?.`
// MEMBER call (`h?.M(a := 1, b := 2)`) is a plain call at a method, and
// §22.5's named-argument machinery applies there. This control is RED under
// the plausible wrong fix that widens the §27.1 refusal to every `?.` call.
BEZEL_TEST(function_value_named_arg_null_cond_11505,
           a_method_called_through_a_null_conditional_member_keeps_its_named_args_spec_22_5) {
    auto r = runAot(prog(
        "var h: H? := new H(); "
        "var r := h?.M(a := 1, b := 2); "
        "return r ?? 0; "));
    BEZEL_EXPECT_TRUE(r.ran);
    // M(1, 2) = 1 * 100 + 2 = 102.
    BEZEL_EXPECT_EQ(r.exitCode, 102);
}
