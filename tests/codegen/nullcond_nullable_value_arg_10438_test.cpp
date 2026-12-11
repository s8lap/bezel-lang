// fix #10438 (spec §8.1 / §8.3 / §8.6 / §22.6, v0.361): a `?.` call whose
// ARGUMENT is a NULLABLE VALUE handed the callee the `{ i8 hasValue; T }`
// CARRIER where the value was expected, and the compiler ABORTED with
// malformed IR.
//
// THE DEFECT (issue #10438). `d?.Equals(d)` over `d: double?` reached the
// comparison with the carrier still in it:
//
//   FPExt only operates on FP
//     %3 = fpext { i8, double } %2 to double
//   bezelc: codegen error: IR verification failed (malformed IR emitted; see
//   report above)
//
// The `.` spelling of the same program compiles and answers `True`. The same
// abort was reachable with a FOREIGN argument (`d?.Equals(s)` over a
// `string`), and over a TYPE PARAMETER (`QE<T>(e: T?)` at `T = double`, where
// the substitution resolves the `T?` to its non-nullable concrete type and
// the `?` was lost with it).
//
// THE RULE. §8.1 declares exactly ONE `Equals`, and its two faces are chosen
// by the ARGUMENT's own type: `IEquatable<T>.Equals(other: T)` (§9.1) binds
// `T` to the RECEIVER's numeric FAMILY, and anything else — an `Object`, an
// interface, a class, a `string`, a NULLABLE form (the carrier), or the other
// numeric family — reaches the universal `Object.Equals(Object?)`, whose
// value operand boxes per §8.6 and whose answer for a null `other` is false.
// The `.` spelling has asked that question since #4559; the `?.` spelling's
// value-semantics dispatch core (`Emitter::lowerValueSemMethodOn`) did not,
// so the carrier (or a foreign value) reached the scalar comparison.
//
// THE FIX. ONE predicate — `primitiveEqualsArgSameFamily` — answers that
// question for BOTH spellings, so the `?.` spelling routes an argument that
// is not of the receiver's own family to §8.1's universal member exactly as
// the `.` spelling does, and the two spellings of §8.1's one member cannot
// disagree (§7.5).
//
// THE ROWS.
//   1. the issue's own repro, verbatim — the `?.` spelling of a
//      nullable-value argument;
//   2. the two spellings side by side, plus the null argument and the foreign
//      argument — the `?.` spelling must answer what the `.` spelling answers;
//   3. the same shape over a TYPE PARAMETER (`T?` at `T = double`);
//   4. the loop — 200 iterations of the issue's repro, each minting and
//      releasing the universal member's boxes, so a leak cannot hide.
//
// ORACLE. `runAotChecked` — the checked AOT path with the AddressSanitizer
// pass over the GENERATED module and LeakSanitizer at exit. Every row asserts
// the program's own stdout and its exit code, so a silent zero-fill cannot
// pass, and the leak row LOOPS so a per-call leak cannot hide under the
// sanitizer's noise.
//
// FAIL-WITHOUT / PASS-WITH. Every row below is RED on the base (r30-c1 @
// 012af5805): the compiler ABORTS with "IR verification failed (malformed IR
// emitted)", so the program never runs and never prints its answer. GREEN
// with the fix.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::checkedToolchainSkipped;
using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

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

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocs
                  << " allocation(s) / " << leakedBytes
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_TRUE(sawSummary == false);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

// The program ran to completion: it compiled, the sanitizer leg really ran (a
// toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the exact expected output,
// and neither AddressSanitizer nor LeakSanitizer fired.
void expectClean(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    assertNoLeak(r);
}

}  // namespace

// ===========================================================================
// THE ISSUE'S OWN REPRO: a `?.` call whose argument is a NULLABLE VALUE.
// The carrier must not reach the comparison.
//
// FAILS-WITHOUT: the compiler aborts with "IR verification failed (malformed
// IR emitted)" — "FPExt only operates on FP / %3 = fpext { i8, double } %2 to
// double" — so the program never prints its answer.
// PASSES-WITH: "True", exit 0, no leak.
// ===========================================================================
BEZEL_TEST(codegen_nullcond_nullable_value_arg_10438,
           nullcond_nullable_value_argument_answers_the_dot_spelling) {
    const std::string source =
        "module M;\n"
        "public class Program\n"
        "  public static method Main()\n"
        "    var d: double? := 1.5;\n"
        "    Console.WriteLine(d?.Equals(d) ?? false);\n"
        "  end Main;\n"
        "end Program;\n";
    auto r = runAotChecked(source);
    expectClean(r, 0, "True\n");
}

// ===========================================================================
// THE TWO SPELLINGS SIDE BY SIDE. §7.5: "`x?.M` resolves `M` as `x.M` does",
// so the `?.` spelling of §8.1's one member answers what the `.` spelling
// answers. The nullable argument and the FOREIGN argument (a `string`, an
// `int`) reach the universal member, whose answer for a null `other` is false
// and for a value of another shape is false as well.
//
// FAILS-WITHOUT: the compiler aborts with malformed IR on the `?.` rows.
// PASSES-WITH: the six lines below, exit 0, no leak.
// ===========================================================================
BEZEL_TEST(codegen_nullcond_nullable_value_arg_10438,
           nullcond_equals_argument_faces_match_the_dot_spelling) {
    const std::string source =
        "module M;\n"
        "public class Program\n"
        "  public static method Main()\n"
        "    var d: double? := 1.5;\n"
        "    var n: double? := null;\n"
        "    var s: string := \"x\";\n"
        "    var i: int := 1;\n"
        "    Console.WriteLine(\"nc=\" + (d?.Equals(d) ?? false).ToString());\n"
        "    Console.WriteLine(\"dot=\" + d.Equals(d).ToString());\n"
        "    Console.WriteLine(\"null=\" + (d?.Equals(n) ?? false).ToString());\n"
        "    Console.WriteLine(\"str=\" + (d?.Equals(s) ?? false).ToString());\n"
        "    Console.WriteLine(\"int=\" + (d?.Equals(i) ?? false).ToString());\n"
        "    Console.WriteLine(\"intnc=\" + (i?.Equals(1) ?? false).ToString());\n"
        "  end Main;\n"
        "end Program;\n";
    auto r = runAotChecked(source);
    expectClean(r, 0,
                "nc=True\n"
                "dot=True\n"
                "null=False\n"
                "str=False\n"
                "int=False\n"
                "intnc=True\n");
}

// ===========================================================================
// THE TYPE-PARAMETER TWIN: `e?.Equals(e)` over a `T?` receiver, at
// `T = double`. The substitution resolves the `T?` to its non-nullable
// concrete type, and the `?` — the very thing that says the argument is the
// CARRIER — must survive it.
//
// FAILS-WITHOUT: the compiler aborts with malformed IR ("FPExt only operates
// on FP" / "Invalid operand types for ICmp instruction").
// PASSES-WITH: "True", exit 0, no leak.
// ===========================================================================
BEZEL_TEST(codegen_nullcond_nullable_value_arg_10438,
           nullcond_typeparam_nullable_value_argument_answers_the_dot_spelling) {
    const std::string source =
        "module M;\n"
        "public class Program\n"
        "  static method QE<T>(e: T?): bool where T: IFormattable\n"
        "    var b := e?.Equals(e) ?? false;\n"
        "    return b;\n"
        "  end QE;\n"
        "  public static method Main()\n"
        "    Console.WriteLine(QE<double>(1.5));\n"
        "  end Main;\n"
        "end Program;\n";
    auto r = runAotChecked(source);
    expectClean(r, 0, "True\n");
}

// ===========================================================================
// THE LOOP. 200 iterations of the issue's repro: each call reaches §8.1's
// universal member, which MINTS A BOX of the receiver and a box of the
// argument and releases both (§28.9). A per-call leak would be 200 boxes.
//
// FAILS-WITHOUT: the compiler aborts with malformed IR, so the program never
// runs.
// PASSES-WITH: "score=200", exit 0, no leak.
// ===========================================================================
BEZEL_TEST(codegen_nullcond_nullable_value_arg_10438,
           nullcond_nullable_value_argument_loops_200x_without_leak) {
    const std::string source =
        "module M;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var d: double? := 1.5;\n"
        "    var score := 0;\n"
        "    for var i in 0..<200 do\n"
        "      if d?.Equals(d) ?? false then score := score + 1; end if;\n"
        "    end for;\n"
        "    Console.WriteLine(\"score=\" + score.ToString());\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
    auto r = runAotChecked(source);
    expectClean(r, 0, "score=200\n");
}
