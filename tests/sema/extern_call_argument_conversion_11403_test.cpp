// fix #11403 (§32.10 / §32.5 / §5.1, v0.377) — an `extern` call site checked
// NO argument at all except the FFI-boundary-buffer ones, so a wrong type
// crossed the boundary: a `string` at an `int` parameter became the string's
// pointer bits, a `long` at an `int` parameter became a truncated value, and a
// `double` at a `float` parameter made the compiler ABORT inside the LLVM
// verifier.
//
// THE RULE. §32.10 (v0.377): "The Bezel compiler guarantees: … Arguments passed
// to an `extern` method are of the declared types." §32.5 declares which types
// may appear in an `extern` signature, and §5.1 declares the conversions
// between them. An argument at an `extern` parameter is therefore an ordinary
// call argument: the §5.1 conversion rules decide it, exactly as they decide
// an argument at a user method's parameter.
//
// THE DEFECT, MEASURED on this lane's base (`73022ecbf`, spec v0.377),
// `build/bezelc` rebuilt at that tip, one compile + one run per row:
//
//   abs(j: int) with j := "hello"   -> COMPILED; printed 2476048 (the
//                                       string's pointer bits)
//   labs(x: long) with x: int := -7  -> COMPILED; printed 4294967289 (the
//                                       int ZERO-extended — #8068's case)
//   abs(j: int) with j: sbyte := -7 -> COMPILED; printed 249 (the sbyte
//                                       ZERO-extended)
//   abs(j: int) with j: short := -7 -> COMPILED; printed 65529
//   roundf(x: float) with x: double -> the COMPILER ABORTED ("Call parameter
//                                       type does not match function
//                                       signature! … IR verification
//                                       failed")
//   abs(j: int) with j: long := 7L  -> COMPILED; printed 7 (a truncation,
//                                       not a conversion)
//
// A wrong VALUE at one parameter and a COMPILER ABORT at another, from the
// same missing question.
//
// THE FIX is two halves, and both are needed:
//
//   * SEMA (`src/sema/ExprTypecheck_Calls.cpp`): the extern call site asks
//     §5.1's question of EVERY parameter's argument — not only the
//     FFI-boundary-buffer ones (#8069's arm) — with the ORDINARY call's own
//     conversion check, `checkAssignable`.
//
//   * CODEGEN (`src/codegen/LlvmBackend_Calls2.cpp`): the §5.1 widening is
//     APPLIED at the boundary, by the SOURCE's signedness. A signed source
//     sign-extends (`sbyte`/`short`/`int` -> `int`/`long`), an unsigned one
//     zero-extends (`byte`/`ushort`/`uint` -> `int`/`ulong`), and an integer
//     widens to a binary float by the same rule. The old code zero-extended
//     EVERY narrower source, which is why `labs(-7)` printed 4294967289.
//
// TEST MATRIX:
//
//   T1  the issue's EXACT repro — a `string` at an `int` extern parameter —
//       is REJECTED with §5.1's refusal, and NOT with a compiler abort, a
//       crash, a signal, or an IR-verification failure.
//
//   T2  the SIBLING shapes §5.1 decides: a `bool` at an `int` parameter
//       (never implicit — "between integers and `bool`"), a `double` at a
//       `float` parameter (§5.1 lists only `float` -> `double`), and a `long`
//       at an `int` parameter (no `long` -> `int` row). Each is REJECTED.
//
//   T3  §5.1's CONSTANT NARROWING at the boundary: a constant that does not
//       fit the declared parameter's range is a compile error at the
//       conversion site — never a silent truncation.
//
//   T4  the VALUE rows — the §5.1 widening is APPLIED, not merely checked:
//       an `int` at a `long` parameter crosses as 7 (not 4294967289), a
//       `sbyte` at an `int` parameter as 7 (not 249), and a `short` at an
//       `int` parameter as 7 (not 65529).
//
//   T5  BOUNDARY CONTROLS (at most two): the identity conversion still
//       works, and the FFI-boundary-buffer arm (#8069) still refuses a Bezel
//       `string` at a `CString` parameter — a widened gate that DROPPED the
//       old arm would lose that refusal.

#include <string>
#include <string_view>

#include "support/aot_result_asserts.hpp"  // diagnosticMessageContains
#include "support/aot_support.hpp"         // runAot / runAotChecked / runAotOut
#include "test_harness.hpp"

using bezel::test::diagnosticMessageContains;
using bezel::test::runAot;
using bezel::test::runAotOut;

namespace {

constexpr std::string_view kSec51 = "\xC2\xA7" "5.1";
constexpr std::string_view kSec3210 = "\xC2\xA7" "32.10";

// An extern declaration block plus a Program class, with the body of Main
// spliced in.
std::string progExtern(std::string_view externDecl, std::string_view body) {
    return std::string("module M;\n\n") + std::string(externDecl) +
           "\npublic class Program\n  public static method Main()\n" +
           std::string(body) + "\n  end Main;\nend Program;\n";
}

// A driver-level rejection row: the whole `bezelc` pipeline must refuse the
// program, name §5.1's refusal, and must NOT crash, abort, or fail IR
// verification.
void expectExternArgRejected(const std::string& source,
                              const char* parameterName) {
    auto r = runAot(source);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, (std::string("argument for parameter `") + parameterName +
            "` of the extern call")
               .c_str()));
    BEZEL_EXPECT_TRUE(
        diagnosticMessageContains(r, "not implicitly convertible"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, std::string(kSec51).c_str()));
    // NOT a compiler abort, NOT an IR-verification failure, NOT a crash.
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "IR verification failed"));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "compiler CRASHED"));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "terminated by signal"));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "Assertion"));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "malformed IR"));
}

}  // namespace

// ===========================================================================
// T1 — the issue's exact repro: a Bezel `string` at an `int` extern
// parameter. Pre-fix: COMPILED, ran, and printed the string's pointer bits.
// ===========================================================================
BEZEL_TEST(sema_extern_call_argument_conversion_11403,
           t1_string_at_int_extern_parameter_rejected_spec_5_1) {
    expectExternArgRejected(
        progExtern("extern \"libc\"\n  public method abs(j: int): int;\nend;\n",
                   "    Console.WriteLine(abs(j := \"hello\"));"),
        "j");
}

// ===========================================================================
// T2 — the sibling shapes §5.1 decides. Pre-fix each COMPILED (a `bool`
// became 1, a `long` became 7) or made the compiler ABORT (a `double` at a
// `float`).
// ===========================================================================
BEZEL_TEST(sema_extern_call_argument_conversion_11403,
           t2_bool_at_int_extern_parameter_rejected_spec_5_1) {
    expectExternArgRejected(
        progExtern("extern \"libc\"\n  public method abs(j: int): int;\nend;\n",
                   "    var b: bool := true;\n    Console.WriteLine(abs(b));"),
        "j");
}

BEZEL_TEST(sema_extern_call_argument_conversion_11403,
           t2_double_at_float_extern_parameter_rejected_spec_5_1) {
    // Pre-fix: the COMPILER ABORTED ("Call parameter type does not match
    // function signature! … IR verification failed").
    expectExternArgRejected(
        progExtern(
            "extern \"libc\"\n  public method roundf(x: float): float;\nend;\n",
            "    var d: double := 2.5;\n    Console.WriteLine(roundf(d));"),
        "x");
}

BEZEL_TEST(sema_extern_call_argument_conversion_11403,
           t2_long_at_int_extern_parameter_rejected_spec_5_1) {
    expectExternArgRejected(
        progExtern("extern \"libc\"\n  public method abs(j: int): int;\nend;\n",
                   "    var l: long := 7L;\n    Console.WriteLine(abs(l));"),
        "j");
}

// ===========================================================================
// T3 — §5.1's constant narrowing at the boundary: a constant that does not
// fit the declared parameter's range is a compile error at the conversion
// site, never a silent truncation. Pre-fix: COMPILED and truncated.
// ===========================================================================
BEZEL_TEST(sema_extern_call_argument_conversion_11403,
           t3_out_of_range_constant_at_byte_extern_parameter_rejected_spec_5_1) {
    expectExternArgRejected(
        progExtern(
            "extern \"libc\"\n  public method srand(seed: byte): ();\nend;\n",
            "    srand(300);\n    Console.WriteLine(\"ok\");"),
        "seed");
}

// ===========================================================================
// T4 — the §5.1 widening is APPLIED at the boundary, by the source's
// signedness. Pre-fix each printed the ZERO-extended source.
// ===========================================================================
BEZEL_TEST(sema_extern_call_argument_conversion_11403,
           t4_int_at_long_extern_parameter_crosses_as_the_long_spec_5_1) {
    // Pre-fix: printed 4294967289 (the int ZERO-extended) — #8068's case.
    BEZEL_EXPECT_EQ(
        runAotOut(progExtern(
            "extern \"libc\"\n  public method labs(x: long): long;\nend;\n",
            "    var x: int := -7;\n    Console.WriteLine(labs(x));")),
        std::string("7"));
}

BEZEL_TEST(sema_extern_call_argument_conversion_11403,
           t4_sbyte_at_int_extern_parameter_crosses_as_the_int_spec_5_1) {
    // Pre-fix: printed 249 (the sbyte ZERO-extended).
    BEZEL_EXPECT_EQ(
        runAotOut(progExtern(
            "extern \"libc\"\n  public method abs(j: int): int;\nend;\n",
            "    var b: sbyte := -7;\n    Console.WriteLine(abs(b));")),
        std::string("7"));
}

BEZEL_TEST(sema_extern_call_argument_conversion_11403,
           t4_short_at_int_extern_parameter_crosses_as_the_int_spec_5_1) {
    // Pre-fix: printed 65529 (the short ZERO-extended).
    BEZEL_EXPECT_EQ(
        runAotOut(progExtern(
            "extern \"libc\"\n  public method abs(j: int): int;\nend;\n",
            "    var s: short := -7;\n    Console.WriteLine(abs(s));")),
        std::string("7"));
}

// ===========================================================================
// T5 — BOUNDARY CONTROLS (two). Each is green on the base and RED under a
// plausible wrong fix:
//
//   (a) the identity conversion still works — a widened gate that REFUSED
//       every argument would break it;
//   (b) the FFI-boundary-buffer arm (#8069) still refuses a Bezel `string` at
//       a `CString` parameter — a widened gate that DROPPED the old arm
//       would lose that refusal.
// ===========================================================================
BEZEL_TEST(sema_extern_call_argument_conversion_11403,
           t5_control_identity_conversion_still_works_spec_5_1) {
    BEZEL_EXPECT_EQ(
        runAotOut(progExtern(
            "extern \"libc\"\n  public method abs(j: int): int;\nend;\n",
            "    var i: int := 7;\n    Console.WriteLine(abs(i));")),
        std::string("7"));
}

BEZEL_TEST(sema_extern_call_argument_conversion_11403,
           t5_control_string_at_cstring_extern_parameter_still_rejected_spec_32_6) {
    expectExternArgRejected(
        progExtern(
            "extern \"libc\"\n  public method strlen(s: CString): ulong;\nend;\n",
            "    Console.WriteLine(strlen(\"hello\"));"),
        "s");
}
