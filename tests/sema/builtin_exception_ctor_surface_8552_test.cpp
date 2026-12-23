// Regression test for issue #8552 — the built-in EXCEPTION types' constructor
// SURFACE was unchecked.
//
// SPEC (docs/Bezel_Language_Spec.md, v0.361).
//
// §31.4 "Standard exception types", the "Constructor surface, for every type
// in the taxonomy" paragraph, verbatim:
//
//   "An exception type this specification or the standard library declares
//    whose declaration shows no constructor carries exactly `Exception`'s
//    three — `()`, `(message: string)`, and `(message: string, cause:
//    Exception)` — with the purity classification and the snapshot chaining
//    stated above; a type whose declaration does show constructors carries
//    exactly the ones it shows, under §17.7's closed-constructor-surface
//    rule, which is why `new ArgumentException()` is a compile error."
//
// §17.7 "The `new` operator": "For a standard-library builtin type — any type
// the standard-library document declares — the constructor surface is exactly
// what that document declares — `new T(...)` resolves only against a declared
// constructor, never against a compiler-supplied fallback."
//
// §5.1 "Implicit conversions": the reference conversions are a closed list —
// "class to base class, transitively, up to `Object`" — so a `string` (or an
// `int`) is NOT convertible to the `cause: Exception` position.
//
// So the surface is PER TYPE, and both halves of it were unchecked:
//
//   (1) the SECOND argument's TYPE — `cause: Exception` (spec §31.4) and
//       `inner: Exception` (stdlib §6.1's `TimeoutException`) — was not
//       checked at all, so `new Exception("a", "b")` compiled, and
//       `new Exception("a", 42)` reached CODEGEN, which read the `cause`
//       slot as an exception object from an `int` slot and aborted the LLVM
//       verifier ("Load operand must be a pointer") — a miscompile, not a
//       diagnostic;
//
//   (2) the PARAMETERLESS form was admitted for the types whose declaration
//       shows constructors — §31.4's own worked example, `new
//       ArgumentException()`, compiled.
//
// EVERY ROW HERE IS A POSITIVE OBSERVABLE: each row asserts the EXACT
// diagnostic the compiler now reports for a program the spec rejects, and
// each of those programs COMPILED on the base (the base either admitted them
// outright or took them into CODEGEN). Nothing here asserts the absence of a
// diagnostic, so no row is vacuous.
//
// The ADMITTING TWINS — the same shapes with a legal value (`new
// Exception("a", cause)` with an `Exception` cause, `new
// ArgumentException("m", "p")` with a `string` paramName, `new Exception()`,
// `new Exception("m")`) — are green on the BASE as well, so they are not rows
// here; they are the corpus candidates in this lane's probe directory
// (`corpus-candidates/`), where the harvest lane turns them into conformance
// cases.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// A one-method program whose body is `body`, followed by `return 0;`.
std::string program(const char* body) {
    return std::string("module M; class C public static method Main(): int ") +
           body + " return 0; end Main; end C;";
}

// §5.1: the `cause` position is declared as an `Exception` — a CLASS, or a
// class deriving from it. A `string` there is not convertible to it.
//
// The diagnostic names the ARGUMENT'S OWN type, so the two rejected
// argument types (`string` and `int`) are two different spellings of the
// same refusal.
const char* kCauseTypeMismatch =
    "the `cause` argument of the `Exception` constructor has a type that is "
    "not implicitly convertible to the target type (\xC2\xA7""5.1): the "
    "declared type is `Exception` (or a class deriving from it), and the "
    "argument's type is `string`";

const char* kCauseTypeMismatchInt =
    "the `cause` argument of the `Exception` constructor has a type that is "
    "not implicitly convertible to the target type (\xC2\xA7""5.1): the "
    "declared type is `Exception` (or a class deriving from it), and the "
    "argument's type is `int`";

// §31.4: the `message` position of the one-argument form is declared as a
// `string`; an `int` there is not convertible to it. This position is a
// PRIMITIVE one, so it is refused by §5.1's own assignability check — the
// same gate every other built-in constructor's primitive position uses.
const char* kMessageTypeMismatch =
    "the `message` argument of the `Exception` constructor has a type that is "
    "not implicitly convertible to the target type (\xC2\xA7""5.1)";

// §31.4: `ArgumentException`'s declaration SHOWS constructors, so it carries
// exactly the ones it shows — `(message: string)` and `(message: string,
// paramName: string)` — and the PARAMETERLESS form is a compile error
// (§31.4's own words: "which is why `new ArgumentException()` is a compile
// error").
const char* kArgumentExceptionParameterless =
    "`new ArgumentException(...)` with 0 arguments matches no constructor "
    "\xC2\xA7""31.4 declares for `ArgumentException`: its declaration shows "
    "constructors, so it carries exactly the ones it shows";

// §31.4 / §17.7: `KeyNotFoundException`'s declaration (stdlib §4.8) shows
// TWO constructors — `()` and `(message: string)` — so it carries exactly
// those two, and the two-argument form is not one of them.
const char* kKeyNotFoundTwoArguments =
    "`new KeyNotFoundException(...)` with 2 arguments matches no constructor "
    "\xC2\xA7""31.4 declares for `KeyNotFoundException`: its declaration shows "
    "constructors, so it carries exactly the ones it shows";

// §31.4: `ContractViolationException`'s declaration (spec §31.4) shows ONE
// constructor — `(message: string)` — so it carries exactly that one.
const char* kContractViolationTwoArguments =
    "`new ContractViolationException(...)` with 2 arguments matches no "
    "constructor \xC2\xA7""31.4 declares for `ContractViolationException`: "
    "its declaration shows constructors, so it carries exactly the ones it "
    "shows";

// §31.4: no built-in exception type declares a constructor of three or more
// parameters, so the three-argument form matches nothing.
const char* kThreeArguments =
    "matches no constructor \xC2\xA7""31.4 declares for `Exception`";

// ── (1) the SECOND argument's TYPE is checked ────────────────────────────────

// The issue's literal repro: `new Exception("a", "b")` — a `string` where
// §31.4 declares `cause: Exception`. On the base this COMPILED.
BEZEL_TEST(sema_builtin_exception_ctor_surface_8552,
           exception_cause_argument_type_rejected_s31_4) {
    auto r = runAot(program("using var e := new Exception(\"a\", \"b\");"));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kCauseTypeMismatch));
}

// The issue's third repro: `new Exception("a", 42)` — an `int` at the same
// position. On the base this COMPILED and then reached CODEGEN, which
// aborted the LLVM verifier ("Load operand must be a pointer") — a
// miscompile, not a diagnostic.
BEZEL_TEST(sema_builtin_exception_ctor_surface_8552,
           exception_cause_argument_int_rejected_s31_4) {
    auto r = runAot(program("using var e := new Exception(\"a\", 42);"));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kCauseTypeMismatchInt));
}

// The ONE-argument form's type was unchecked too: the `message` position is
// declared as a `string` (§31.4), and on the base `new Exception(42)`
// COMPILED and reached CODEGEN.
BEZEL_TEST(sema_builtin_exception_ctor_surface_8552,
           exception_message_argument_type_rejected_s31_4) {
    auto r = runAot(program("using var e := new Exception(42);"));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kMessageTypeMismatch));
}

// §31.4: `TimeoutException` spells its second parameter `inner: Exception`
// (stdlib §6.1) — the same rule at the same position.
BEZEL_TEST(sema_builtin_exception_ctor_surface_8552,
           timeout_exception_inner_argument_type_rejected_s31_4) {
    auto r = runAot(program("using var e := new TimeoutException(\"a\", \"b\");"));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(
        diagnosticMessageContains(r,
                                  "the `inner` argument of the "
                                  "`TimeoutException` constructor has a type "
                                  "that is not implicitly convertible to the "
                                  "target type"));
}

// ── (2) the PARAMETERLESS form is refused for the types that show
//        constructors ────────────────────────────────────────────────────────

// The issue's literal repro: `new ArgumentException()` — §31.4's own worked
// example of a compile error. On the base this COMPILED.
BEZEL_TEST(sema_builtin_exception_ctor_surface_8552,
           argument_exception_parameterless_rejected_s31_4) {
    auto r = runAot(program("using var e := new ArgumentException();"));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kArgumentExceptionParameterless));
}

// The same rule for the other type whose declaration shows constructors and
// which declares no parameterless form (stdlib §2.5).
BEZEL_TEST(sema_builtin_exception_ctor_surface_8552,
           argument_out_of_range_parameterless_rejected_s31_4) {
    auto r = runAot(program("using var e := new ArgumentOutOfRangeException();"));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "`new ArgumentOutOfRangeException(...)` with 0 arguments matches no "
           "constructor \xC2\xA7""31.4 declares for "
           "`ArgumentOutOfRangeException`"));
}

// §31.4: `ContractViolationException`'s declaration shows ONE constructor, so
// the two-argument form is not one of them.
BEZEL_TEST(sema_builtin_exception_ctor_surface_8552,
           contract_violation_two_arguments_rejected_s31_4) {
    auto r = runAot(program("using var e := new ContractViolationException(\"m\", \"p\");"));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kContractViolationTwoArguments));
}

// stdlib §4.8: `KeyNotFoundException`'s declaration shows `()` and
// `(message: string)` — exactly those two.
BEZEL_TEST(sema_builtin_exception_ctor_surface_8552,
           key_not_found_two_arguments_rejected_s31_4) {
    auto r = runAot(program("using var e := new KeyNotFoundException(\"m\", \"p\");"));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kKeyNotFoundTwoArguments));
}

// §31.4: no built-in exception type declares a constructor of three or more
// parameters. On the base this was already refused — by the arm fix #3261
// added, whose wording this fix replaces with the per-type surface — so the
// row pins that the rule still holds (and that the refusal is the §31.4
// one).
BEZEL_TEST(sema_builtin_exception_ctor_surface_8552,
           exception_three_arguments_rejected_s31_4) {
    auto r = runAot(program(
        "using var c := new Exception(\"c\"); "
        "using var e := new Exception(\"m\", c, c);"));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kThreeArguments));
}

// ── fix #8552-ff1: the two shapes the FIRST cut of #8552 over-rejected ─────
//
// The first cut (f3bdd29c2) checked the `cause` / `inner` position with
// `common::isExceptionDerivedClass` alone, which is true only for a NAMED
// class declaration or a built-in exception name. Two programs the spec
// admits were consequently REFUSED — the base (r30-c1) admits and RUNS both.
//
// (1) §14.2 / §3.6 rule 2 / §5.1: a type parameter whose CLASS BOUND reaches
//     an `Exception`-derived class is statically an `Exception`-derived class
//     ("a class bound admits Non-nullable subtypes of `SomeClass`"; "A
//     generic body type-checks under the weakest assumption its constraints
//     establish"), so §5.1's reference conversion ("class to base class,
//     transitively") carries it to the `cause: Exception` position §31.4
//     declares. The `throw` operand rule reads exactly this
//     (`checkThrowableType`'s `exceptionBoundParam`), and §5.1's assignment
//     rule reads it too — the SAME `t` is admitted at `var e: Exception := t`
//     and at `Take(e: Exception)` (the review's `o10_tp_assign` probe), so
//     the first cut's position contradicted both. It refused the program with
//     "the argument's type is `TEx`".
//
// (2) §31.2.1 "Interface arm types": "a binding arm over an interface binds
//     `name` at `Exception` […] The binding therefore reads `Message`, is an
//     argument where an `Exception` is expected, and chains as a cause
//     (§31.4), whatever interface selected it." The first cut's position
//     typed the binding at the INTERFACE (`IFailure`) and refused it.
//
// BOTH ROWS BELOW RUN THE PROGRAM — the AOT oracle under the ASan/LSan leg
// (`runAotChecked`, the checked oracle the exception/disposal families use),
// over 200 iterations — so each asserts the OBSERVABLE (the cause chain's
// length, summed) and not merely that the compiler stayed quiet.

// Every diagnostic the harness produced, concatenated — the sanitizer report
// the AOT harness embeds in the diagnostic message when ASan / LSan fires.
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// The program ran to completion: it compiled, the sanitizer leg really ran
// (a toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the exact expected output,
// and neither AddressSanitizer nor the runtime's §28.9 over-release check
// fired.
void didNotCrash(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes,
                                                   leakedAllocs);
    const unsigned long long leakedAllocations = sawSummary ? leakedAllocs : 0ull;
    const unsigned long long leakedByteCount = sawSummary ? leakedBytes : 0ull;
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocations
                  << " allocation(s) / " << leakedByteCount
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(leakedAllocations, 0ull);
    BEZEL_EXPECT_EQ(leakedByteCount, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

void expectClean(const JitResult& r, int exitCode, const std::string& out) {
    didNotCrash(r, exitCode, out);
    assertNoLeak(r);
}

// (1) The type parameter's class bound. `Wrap<TEx>(t: TEx): owned Exception where
// TEx: Exception` — inside the generic body `t` is an `Exception`-derived
// class (§14.2), so it is a legal `cause` (§31.4's `cause: Exception`, §5.1's
// reference conversion).
//
// The 200-iteration loop makes the cause-chain snapshot visible 200 times (a
// one-shot construction can hide a wrong disposal), and the SUM is the
// observable: each wrapper's `CauseChain` holds exactly one entry — the
// `ArgumentException` it was given.
BEZEL_TEST(sema_builtin_exception_ctor_surface_8552,
           cause_is_type_param_with_exception_bound_admitted_s31_4) {
    const std::string src =
        "module M;\n"
        "class C\n"
        "  public static method Wrap<TEx>(t: TEx): owned Exception where TEx: Exception\n"
        "    return new Exception(\"wrapped\", t);\n"
        "  end Wrap;\n"
        "  public static method Main(): int\n"
        "    var n: int := 0;\n"
        "    for var i in 0..<200 do\n"
        "      using var a := new ArgumentException(\"a\");\n"
        "      using var w := Wrap<ArgumentException>(a);\n"
        "      n := n + w.CauseChain.Count;\n"
        "    end for;\n"
        "    Console.WriteLine(n);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n";
    const JitResult r = runAotChecked(src);
    expectClean(r, 0, "200\n");
}

// (2) The catch-arm binding over an interface. §31.2.1 types `var f: IFailure`
// at `Exception` and says the binding "is an argument where an `Exception` is
// expected, and chains as a cause (§31.4), whatever interface selected it" —
// so `new Exception("w", f)` is a legal `cause`.
//
// The arm body is a `do … end` block (the §31.2.2 ArmBody form 3), so the
// wrapper exception is BOUND (`using var`) and disposed — the unbound
// temporary of the one-expression spelling is a §28.3.11 unbound owned
// temporary, and this row is about the CAUSE position, not about that.
BEZEL_TEST(sema_builtin_exception_ctor_surface_8552,
           cause_is_interface_catch_arm_binding_admitted_s31_2_1) {
    const std::string src =
        "module M;\n"
        "class C\n"
        "  public static method Main(): int\n"
        "    var n: int := 0;\n"
        "    for var i in 0..<200 do\n"
        "      try\n"
        "        throw new TimeoutException(\"t\");\n"
        "      catch\n"
        "        var f: IFailure =>\n"
        "          do\n"
        "            using var w := new Exception(\"w\", f);\n"
        "            n := n + w.CauseChain.Count;\n"
        "          end\n"
        "      end try;\n"
        "    end for;\n"
        "    Console.WriteLine(n);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n";
    const JitResult r = runAotChecked(src);
    expectClean(r, 0, "200\n");
}

}  // namespace
