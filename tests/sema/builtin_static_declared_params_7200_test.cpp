// fix #7200 (stdlib §2.12 / §6.7, §5.1, v0.376) — the §5.1 argument gate
// for the built-in STATIC heads whose DECLARED parameter types no other gate
// owned.
//
// THE DEFECT. A built-in has no `MethodSymbol`, so §22.5's per-argument
// assignability (`checkArgsAgainstParams`) never runs for it, and the §5.1
// question at its argument positions is asked by the HEAD-SPECIFIC gates:
// `checkBuiltinStringDeclaredParams` owns the §9.6 `string` head,
// `checkBuiltinMathConvertCallArgs` owns §2.2's `Math` and §2.3's `Convert`,
// `checkBuiltinCallAdmission` owns the value built-ins, and
// `checkBuiltinByteSpanArgAdmission` owns §3.2's `Encoding.GetBytes`.
//
// stdlib §2.12's `BitConverter` and stdlib §6.7's `Task.Delay` were in NONE
// of those sets, and neither carried a row in the ONE built-in parameter
// table (`common::kBuiltinParams`) — so no gate could read a declared type at
// their argument positions at all.
//
// MEASURED on this lane's base (`d74ba724b`, spec v0.376), `build/bezelc`
// rebuilt at that tip:
//
//   var v: long  := 200L;   Task.Delay(v);   -> COMPILED, exit 0
//   var v: uint  := 200U;   Task.Delay(v);   -> COMPILED, exit 0
//   var b: bool  := true;   Task.Delay(b);   -> COMPILED, exit 0
//   var s: string := "x";   Task.Delay(s);   -> COMPILER ABORT:
//        "codegen error: IR verification failed (malformed IR emitted)"
//   const K: long := 5000000000L;  Task.Delay(K);  -> COMPILED
//   var v: long  := 200L;   BitConverter.Int32BitsToFloat(v); -> COMPILED
//   var v: double := 2.0;   BitConverter.FloatToInt32Bits(v);  -> COMPILED
//   var b: bool  := true;   BitConverter.Int32BitsToFloat(b);  -> COMPILER ABORT
//
// EVERY ONE OF THOSE IS A PROGRAM THE DOCUMENT DOES NOT DEFINE, and §5.1
// decides each of them:
//
//   * `long` / `ulong` -> `int` and `uint` -> `int`: the conversion table has
//     no row into `int` from either, and the never-implicit bullet names
//     `uint` -> `int` outright;
//   * `bool` -> `int`: "Between integers and `bool`" is never implicit;
//   * `double` -> `float` (stdlib §2.12's `FloatToInt32Bits`): the table has
//     no row, and only `float` -> `double` is listed;
//   * a `string` at any of these positions: nothing converts a string to an
//     integer;
//   * an out-of-range CONSTANT: §5.1's constant narrowing is VALUE-based —
//     "a constant whose value does not fit the target's range is a compile
//     error at the conversion site — never a silent truncation".
//
// THE FIX. The DECLARED type of each position is transcribed into the ONE
// built-in parameter table (the `kinds` column), and the shared admission
// test `builtinArgAdmitsKind` answers the §5.1 question at that position —
// identity, the conversion table's widening, and §5.1's value-based constant
// narrowing.
//
// THE VERDICT IS THE DIAGNOSTIC. A row that only checked "the program did
// not compile" would be satisfied by a fix that refused for the WRONG
// reason, so every refusal row names the head, the declared type and §5.1,
// and excludes the crash / IR-failure shapes the pre-fix behaviour took.

#include <string>
#include <string_view>

#include "support/aot_result_asserts.hpp"   // diagnosticMessageContains
#include "support/aot_support.hpp"          // runAot / runAotChecked
#include "test_harness.hpp"

using bezel::test::diagnosticMessageContains;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

constexpr std::string_view kSec51 = "\xC2\xA7" "5.1";

std::string prog7200(std::string_view body) {
    return std::string("module M; class C public static method Main(): int ") +
           std::string(body) + " end Main; end C;";
}

// A driver-level refusal row: the whole `bezelc` pipeline must refuse the
// program, name this diagnostic, and must not crash. The pre-fix shapes were
// a silent acceptance (exit 0) or a COMPILER ABORT ("IR verification
// failed"), so both are excluded.
void expectRefusedBySection51(const std::string& body, const char* head,
                               const char* member, const char* declaredType,
                               const char* gotType) {
    auto r = runAot(prog7200(body));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, (std::string("`") + head + "." + member + "` expects")
               .c_str()));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, declaredType));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, gotType));
    BEZEL_EXPECT_TRUE(
        diagnosticMessageContains(r, std::string(kSec51).c_str()));
    // NOT a compiler crash and NOT an IR failure: the pre-fix shape for the
    // `string` / `bool` arguments.
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "IR verification failed"));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "compiler CRASHED"));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "terminated by signal"));
}

}  // namespace

// ===========================================================================
// T1 — stdlib §6.7's `Task.Delay(milliseconds: int, …)`.
// ===========================================================================
BEZEL_TEST(sema_builtin_static_declared_params_7200,
           t1_task_delay_long_is_refused_spec_5_1) {
    // Pre-fix: COMPILED, exit 0 — the `long` was narrowed silently.
    expectRefusedBySection51(
        " var v: long := 200L; var t := Task.Delay(v); return 0; ",
        "Task", "Delay", "an `int`", "long");
}

BEZEL_TEST(sema_builtin_static_declared_params_7200,
           t1_task_delay_uint_is_refused_spec_5_1) {
    // Pre-fix: COMPILED, exit 0 — §5.1's never-implicit bullet names
    // `uint` -> `int` as its own example.
    expectRefusedBySection51(
        " var v: uint := 200U; var t := Task.Delay(v); return 0; ",
        "Task", "Delay", "an `int`", "uint");
}

BEZEL_TEST(sema_builtin_static_declared_params_7200,
           t1_task_delay_bool_is_refused_spec_5_1) {
    // Pre-fix: COMPILED, exit 0 — §5.1 lists "between integers and `bool`"
    // as never implicit.
    expectRefusedBySection51(
        " var b: bool := true; var t := Task.Delay(b); return 0; ",
        "Task", "Delay", "an `int`", "bool");
}

BEZEL_TEST(sema_builtin_static_declared_params_7200,
           t1_task_delay_string_is_refused_spec_5_1) {
    // Pre-fix: the COMPILER ABORTED — "codegen error: IR verification
    // failed (malformed IR emitted)" (the string pointer was `sext` to i64).
    expectRefusedBySection51(
        " var s: string := \"x\"; var t := Task.Delay(s); return 0; ",
        "Task", "Delay", "an `int`", "string");
}

BEZEL_TEST(sema_builtin_static_declared_params_7200,
           t1_task_delay_out_of_range_constant_is_refused_spec_5_1) {
    // Pre-fix: COMPILED, exit 0. §5.1's constant narrowing is VALUE-based:
    // "a constant whose value does not fit the target's range is a compile
    // error at the conversion site — never a silent truncation".
    expectRefusedBySection51(
        " const K: long := 5000000000L; var t := Task.Delay(K); return 0; ",
        "Task", "Delay", "an `int`", "long");
}

// ===========================================================================
// T2 — stdlib §2.12's `BitConverter` family.
// ===========================================================================
BEZEL_TEST(sema_builtin_static_declared_params_7200,
           t2_bitconverter_int32bits_to_float_long_is_refused_spec_5_1) {
    // Pre-fix: COMPILED, exit 0.
    expectRefusedBySection51(
        " var v: long := 200L; var f := BitConverter.Int32BitsToFloat(v); "
        "return 0; ",
        "BitConverter", "Int32BitsToFloat", "an `int`", "long");
}

BEZEL_TEST(sema_builtin_static_declared_params_7200,
           t2_bitconverter_int32bits_to_float_bool_is_refused_spec_5_1) {
    // Pre-fix: the COMPILER ABORTED (the same malformed IR).
    expectRefusedBySection51(
        " var b: bool := true; var f := BitConverter.Int32BitsToFloat(b); "
        "return 0; ",
        "BitConverter", "Int32BitsToFloat", "an `int`", "bool");
}

BEZEL_TEST(sema_builtin_static_declared_params_7200,
           t2_bitconverter_float_to_int32bits_double_is_refused_spec_5_1) {
    // Pre-fix: COMPILED, exit 0. §5.1's table has NO `double` -> `float`
    // row; only `float` -> `double` is listed.
    expectRefusedBySection51(
        " var v: double := 2.0; var i := BitConverter.FloatToInt32Bits(v); "
        "return 0; ",
        "BitConverter", "FloatToInt32Bits", "a `float`", "double");
}

// ===========================================================================
// T3 — the CONTROLS. A fix that refuses too much is worse than the bug, so
// the two shapes the gate could plausibly over-refuse are pinned as
// ACCEPTED-and-RUNNING. §5.1's constant narrowing is VALUE-based, so an
// in-range `long` CONSTANT is well-typed where an `int` is declared; and
// §2.3 / §2.7 rule 1 make every always-available name except §3.4's
// reserved row shadowable, so a USER class named `Task` owns its own
// `Delay` and the built-in's declared parameter types are not its own.
//
// The THIRD shape this suite used to pin here — stdlib §6.7's SECOND
// `Delay` overload taking a `TimeSpan`, which is not an integer at all —
// stays in the conformance corpus
// (`corpus-candidates/cc_7200_task_delay_timespan_overload.bzl`); the two
// gtest slots are spent on the two controls a change to this gate would
// break first.
// ===========================================================================
BEZEL_TEST(sema_builtin_static_declared_params_7200,
           t3_task_delay_in_range_long_constant_is_admitted_spec_5_1) {
    auto r = runAotChecked(prog7200(
        " const K: long := 200L; var t := Task.Delay(K); return 0; "));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
}

// fix #7200 (round 2, §2.3 / §2.7 rule 1 / §5.1, v0.377): a USER class named
// `Task`. §2.3: of the always-available names, only §3.4's reserved row
// cannot be shadowed, so the `Task` family — like every other
// always-available name — MAY be shadowed by a local declaration; §2.7 rule
// 1: the current module's declarations come first. The user's OWN
// `Delay(ms: long)` receives the `long` by the identity conversion, and the
// built-in `Task.Delay(int)` is not in the program at all.
//
// Pre-fix: REFUSED — "`Task.Delay` expects an `int` argument (stdlib §6.7);
// got `long` — `long` is never implicitly convertible to int (§5.1)
// (#7200)" — the §5.1 question asked of the WRONG declaration. On the base
// (before #7200's gate existed) the program COMPILED, RAN and printed the
// user's own `7`, so this row is a CONTROL and not a refusal row.
//
// The suite's two named controls are the two shapes a fix of this gate could
// plausibly over-refuse: an in-range `long` CONSTANT where an `int` is
// declared (§5.1's constant narrowing is VALUE-based), and a USER type that
// takes the always-available spelling (§2.3 / §2.7 rule 1). The shape this
// row replaces — stdlib §6.7's SECOND `Delay` overload taking a `TimeSpan` —
// stays in the conformance corpus
// (`corpus-candidates/cc_7200_task_delay_timespan_overload.bzl`).
BEZEL_TEST(sema_builtin_static_declared_params_7200,
           t3_user_class_named_task_is_not_refused_spec_2_3) {
    const std::string src =
        "module M; "
        "public class Task "
        "  public static method Delay(ms: long): int return 7; end Delay; "
        "end Task; "
        "class C "
        "  public static method Main(): int "
        "    var v: long := 200L; "
        "    Console.WriteLine(Task.Delay(v)); "
        "    return 0; "
        "  end Main; "
        "end C;";
    auto r = runAotChecked(src);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    // The USER's own method ran: it printed 7.
    BEZEL_EXPECT_TRUE(r.stdoutText.find("7") != std::string::npos);
    // NOT the built-in gate's refusal — the gate must not claim the head.
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "stdlib \xC2\xA7""6.7"));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "#7200"));
}
