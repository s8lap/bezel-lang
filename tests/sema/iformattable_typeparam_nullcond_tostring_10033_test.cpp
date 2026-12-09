// Regression tests for issue #10033 — "[sema] `?.ToString(format)` on a type
// parameter bound to IFormattable is refused as the universal `Object.ToString`
// arity, where `.` is admitted (§14.2 rule 6, §7.5 rule 2, v0.361)".
//
// THE TWO HALVES, AND WHY ONE COMMIT CANNOT LAND WITHOUT THE OTHER.
//
//   SEMA. §8.1's universal-surface arity gate read the receiver's type as
//   written. For the `?.` spelling the receiver's type is `T?` — NULLABLE —
//   and the gate's `IFormattable` arm required a NON-nullable receiver, so the
//   flag stayed false and the call was rejected with "the universal
//   `Object.ToString` member takes 0 argument(s) but the call supplies 1
//   (§8.1)" — although stdlib §2.18 / §8.1 give `IFormattable` the member
//   `ToString(format: string): string` and the body's own `where` clause
//   GUARANTEES that conformance (spec §14.2 rule 6).
//
//   CODEGEN. Admitting the call alone makes `?.` DISAGREE with `.` at RUN
//   TIME. MEASURED on the base with the sema half applied alone:
//   `Q<double>(1.5)` (where `Q<T>(e: T?): string where T: IFormattable`
//   returns `e?.ToString("F2") ?? "n"`) raised `System.FormatException`
//   (exit 70) where the `.` spelling prints "1.50"; `Q<int>(7)` with
//   `e?.ToString("D3")` ABORTED the compiler ("SExt only operates on integer
//   / %3 = sext { i8, i32 } %2 to i64" → "IR verification failed (malformed IR
//   emitted)"); and a NULL receiver still performed the call, so the `?? "n"`
//   fallback never ran.
//
// THE ROOT CAUSE of the codegen half. The `?.` spelling builds a `.` TWIN (a
// synthetic `.` call over a placeholder receiver) and lowers it through the
// `.` spelling's OWN dispatch, so the two spellings cannot disagree by
// construction. But the twin's receiver VALUE, its TYPE and its NULL CHECK
// were taken from three DIFFERENT resolutions: the twin's STATIC type came
// from the active monomorphization (`genericSubstSemaTy_` — the `#730` block
// in LlvmBackend_Exprs.cpp), while the VALUE and the NULL CHECK came from
// the SEMANTIC type (`T?`, a bare type parameter, which `isNullableValueTy`
// does not recognise as a value type). So the twin received the
// `{ i8, T }` CARRIER where its static type said `double` / `int`, and no
// `hasValue` test was emitted at all.
//
// THE AUTHORITY.
//
//   * spec §7.5 rule 2 (v0.361) — "`x?.M` resolves `M` as `x.M` does", and
//     "`x?.M` returns null if `x` is null; otherwise it performs the access".
//   * spec §14.2 *Interface conformance* rule 6 — a type parameter whose
//     constraints guarantee conformance to `I` has `I`'s members.
//   * spec §14.1 — a generic body is monomorphized per instantiation, and the
//     type parameter STANDS FOR the concrete type the instantiation binds it
//     to.
//   * spec §28.9 — a +1 producer's reference is discharged exactly once.
//   * stdlib §2.18 / §8.1 — `IFormattable.ToString(format: string): string`.
//   * spec §8.1 — the universal `Object` surface.
//
// THE ROWS.
//
//   PRIMARY — the two spellings of ONE member must answer alike, and the
//   `?.` spelling must short-circuit on a null receiver:
//
//     A. T = double, format "F2" — `.` prints "1.50", `?.` prints "1.50".
//     B. T = int, format "D3" — `.` prints "007", `?.` prints "007".
//     C. a NULL receiver — `?.` prints the `?? "n"` fallback, because §7.5
//        says the access does not occur at all.
//     D. a USER CLASS implementing `IFormattable` — BOTH spellings are
//        refused, with the SAME diagnostic: the user-class leg of the
//        `IFormattable` dispatch is a gap of the `.` spelling too (the
//        builtin `IFormattable` head carries no itable slot — #5953), and
//        §7.5 rule 2 requires the two spellings to agree on that refusal
//        as much as on a value.
//
//   SIBLING — the ZERO-ARGUMENT `e?.ToString()` over the same bound `T`.
//   It is ADMITTED on the base (the arity gate is about the ONE-argument
//   form) and it ABORTED the compiler on the base ("%dbl.r0 = call ptr
//   @bz_double_to_string_r({ i8, double } %2" → "IR verification failed
//   (malformed IR emitted)"). It is the SAME root cause — the carrier where
//   the payload belongs — and it is pinned here so it cannot come back.
//
//   ROW G — the issue's LITERAL repro at T = int and T = long, ZERO-argument
//   spelling, with a NULL receiver: on the base this shape COMPILED and
//   printed the CARRIER's tag byte ("1" for 7, "0" for null — the `{ i8, T }`
//   carrier's first byte, read as a value) where §7.5 rule 2 requires "7" and
//   the `?? "n"` fallback. The base's abort (the shape above) and this
//   shape's silent wrong output are the SAME defect seen from two ends.
//
// THE ORACLE — AND WHY IT IS NOT `runAot`.
//
//   `runAot` runs every sanitized program with
//   `ASAN_OPTIONS=detect_leaks=0` (tests/README.md, "Which helper?"), so a
//   leak oracle that only parses an LSan SUMMARY can NEVER fire there: the
//   oracle is VACUOUS, and a correctly-amplified leak row on `runAot` passes
//   on BOTH sides of its fix. The leak rows therefore run through
//   `runAotChecked` — the SAME AOT path with the GENERATED code under
//   AddressSanitizer/LeakSanitizer (`detect_leaks=1`), where a leak FAILS the
//   row (`ran` flips to false and the report lands in the diagnostics) —
//   over a program that loops 200 times, so the leak of the minted result
//   string (ONE string per call) is visible to LeakSanitizer.
//
//   Every leak row asserts the program's EXACT stdout and its exit code as
//   well: a wrong rendering's oracle is the text, never the exit code. The
//   rows also assert that the native toolchain was NOT skipped, so a box
//   that cannot build an ASan executable fails LOUDLY instead of passing
//   silently.

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

#include <iostream>
#include <string>

using bezel::test::JitResult;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// Every diagnostic the run produced, verbatim.
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// The rejection oracle: the named diagnostic, at a REAL location, and the
// compiler did not merely abort (`runAot`'s `.ran` is false for a crash, a
// runtime signal, a timeout and a forced-ASan report as well as for a
// genuine rejection — issue #3892).
void expectRefused(const JitResult& r, const std::string& needle) {
    bool found = false;
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.severity == bezel::Severity::Error &&
            d.message.find(needle) != std::string::npos)
            found = true;
    BEZEL_EXPECT_TRUE(found);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
}

// The program ran to completion: it compiled, it exited with the program's
// own exit code, and it printed exactly `out`.
void didNotCrash(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0 —
// and this row's harness (`runAotChecked`) runs the program with
// `detect_leaks=1`, so a SUMMARY here is a REAL leak and the row fails.
//
// The toolchain check is the other half of the oracle: a row that cannot
// build its ASan executable must FAIL, never pass silently.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(diagnosticText(r),
                                                   leakedBytes, leakedAllocs);
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocs
                  << " allocation(s) / " << leakedBytes
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_FALSE(sawSummary);
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("ERROR: LeakSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("ERROR: AddressSanitizer") ==
                      std::string::npos);
}

// The two spellings of ONE member over a type parameter bound to
// `IFormattable`, plus a 200-iteration loop so that a leak of the minted
// result string is visible to LeakSanitizer. `format` is the format
// specifier; `arg` the value both spellings format.
//
// The `.` spelling is `D<T>(e: T)` and the `?.` spelling is `Q<T>(e: T?)`,
// exactly as the issue writes them.
std::string agreementProgram(const std::string& format,
                              const std::string& arg,
                              const std::string& typeArgs) {
    return
        "module M;\n"
        "public class Program\n"
        "  static method D<T>(e: T): string where T: IFormattable\n"
        "    return e.ToString(" + format + ");\n"
        "  end D;\n"
        "  static method Q<T>(e: T?): string where T: IFormattable\n"
        "    return e?.ToString(" + format + ") ?? \"n\";\n"
        "  end Q;\n"
        "  public static method Main(): int\n"
        "    var dot: string := \"\";\n"
        "    var cond: string := \"\";\n"
        "    for var i in 0..<200 do\n"
        "      dot := D<" + typeArgs + ">(" + arg + ");\n"
        "      cond := Q<" + typeArgs + ">(" + arg + ");\n"
        "    end for;\n"
        "    Console.WriteLine(dot);\n"
        "    Console.WriteLine(cond);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
}

}  // namespace
// ---------------------------------------------------------------------------
// #10033 — the PRIMARY rows.
// ---------------------------------------------------------------------------

// ROW A. T = double, format "F2". §2.18's floating row: `F`/`Fn` is
// fixed-point with n decimals. The `.` spelling prints "1.50"; the `?.`
// spelling must print the SAME text (§7.5 rule 2) — on the base it raised
// `System.FormatException` (exit 70) instead.
BEZEL_TEST(iformattable_typeparam_nullcond_tostring_10033,
           nullcond_tostring_format_at_double_answers_as_the_dot_spelling) {
    const JitResult r =
        runAotChecked(agreementProgram("\"F2\"", "1.5", "double"));
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    didNotCrash(r, 0, "1.50\n1.50\n");
    assertNoLeak(r);
}

// ROW B. T = int, format "D3". §2.18's integer row: `D`/`Dn` is decimal with
// n = min digits, zero-padded — so 7 renders "007". On the base the `?.`
// spelling ABORTED the compiler (a `sext` of the `{ i8, i32 }` carrier).
BEZEL_TEST(iformattable_typeparam_nullcond_tostring_10033,
           nullcond_tostring_format_at_int_answers_as_the_dot_spelling) {
    const JitResult r = runAotChecked(agreementProgram("\"D3\"", "7", "int"));
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    didNotCrash(r, 0, "007\n007\n");
    assertNoLeak(r);
}

// ROW C. A NULL receiver. §7.5 (v0.361): "`x?.M` returns null if `x` is
// null; otherwise it performs the access" — so the access does NOT occur and
// the `?? "n"` fallback answers. On the base the call was performed anyway
// (the `hasValue` tag was never tested) and raised `System.FormatException`.
BEZEL_TEST(iformattable_typeparam_nullcond_tostring_10033,
           nullcond_tostring_format_over_a_null_receiver_prints_the_fallback) {
    const JitResult r = runAotChecked(
        "module M;\n"
        "public class Program\n"
        "  static method Q<T>(e: T?): string where T: IFormattable\n"
        "    return e?.ToString(\"F2\") ?? \"n\";\n"
        "  end Q;\n"
        "  public static method Main(): int\n"
        "    var nothing: double? := null;\n"
        "    var last: string := \"\";\n"
        "    for var i in 0..<200 do\n"
        "      last := Q<double>(nothing);\n"
        "    end for;\n"
        "    Console.WriteLine(last);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    didNotCrash(r, 0, "n\n");
    assertNoLeak(r);
}

// ROW D. A USER CLASS implementing `IFormattable` (stdlib §2.18). The
// user-class leg of the `IFormattable` dispatch is a gap of the `.` spelling
// too — the builtin `IFormattable` head carries no itable slot, so the
// compiler refuses with "member `ToString` on `T` is declared via the
// universal Object contract (language spec §8.1) but is not yet implemented by
// this compiler for this receiver (tracked #5953)" (#5953). §7.5 rule 2
// requires the `?.` spelling to be refused EXACTLY as the `.` spelling is —
// the same gap, reported the same way — and NOT with the §8.1 arity
// complaint (which is what the base produced).
//
// A REFUSAL row: nothing runs, so there is no heap to leak-check — it stays
// on `runAot`, whose contract is the program's own behaviour.
BEZEL_TEST(iformattable_typeparam_nullcond_tostring_10033,
           nullcond_tostring_format_over_a_user_class_is_refused_as_the_dot_spelling_is) {
    const std::string userClass =
        "module M;\n"
        "public class Money: IFormattable\n"
        "  public constructor()\n"
        "  end constructor;\n"
        "  public method ToString(format: string): string\n"
        "    return \"EUR \" + format;\n"
        "  end ToString;\n"
        "end Money;\n";
    const std::string dot =
        userClass +
        "public class Program\n"
        "  static method D<T>(e: T): string where T: IFormattable\n"
        "    return e.ToString(\"C2\");\n"
        "  end D;\n"
        "  public static method Main(): int\n"
        "    var m := new Money();\n"
        "    Console.WriteLine(D<Money>(m));\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
    const std::string cond =
        userClass +
        "public class Program\n"
        "  static method Q<T>(e: T?): string where T: IFormattable\n"
        "    return e?.ToString(\"C2\") ?? \"n\";\n"
        "  end Q;\n"
        "  public static method Main(): int\n"
        "    var m := new Money();\n"
        "    Console.WriteLine(Q<Money>(m));\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
    const std::string needle =
        "is declared via the universal Object contract";
    const JitResult dotRun = runAot(dot);
    expectRefused(dotRun, needle);
    const JitResult condRun = runAot(cond);
    expectRefused(condRun, needle);
}

// ---------------------------------------------------------------------------
// #10033 — the ZERO-ARGUMENT sibling (the SAME root cause).
// ---------------------------------------------------------------------------

// `e?.ToString()` over the same bound `T` — the arity-0 universal member.
// It is ADMITTED on the base and ABORTED the compiler there ("%dbl.r0 = call
// ptr @bz_double_to_string_r({ i8, double } %2" → "IR verification failed
// (malformed IR emitted)"): the CARRIER reached the renderer where the
// PAYLOAD belongs. §7.5 rule 2 applies to it as much as to the
// format-carrying form, and §8.5's ordinary `ToString()` is what it must
// render.
BEZEL_TEST(iformattable_typeparam_nullcond_tostring_10033,
           nullcond_tostring_without_a_format_answers_as_the_dot_spelling) {
    const JitResult r = runAotChecked(
        "module M;\n"
        "public class Program\n"
        "  static method D<T>(e: T): string where T: IFormattable\n"
        "    return e.ToString();\n"
        "  end D;\n"
        "  static method Q<T>(e: T?): string where T: IFormattable\n"
        "    return e?.ToString() ?? \"n\";\n"
        "  end Q;\n"
        "  public static method Main(): int\n"
        "    var dot: string := \"\";\n"
        "    var cond: string := \"\";\n"
        "    for var i in 0..<200 do\n"
        "      dot := D<double>(1.5);\n"
        "      cond := Q<double>(1.5);\n"
        "    end for;\n"
        "    Console.WriteLine(dot);\n"
        "    Console.WriteLine(cond);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    didNotCrash(r, 0, "1.5\n1.5\n");
    assertNoLeak(r);
}

// The `?.` spelling's ZERO-argument sibling over a NULL receiver: §7.5 says
// the access does not occur, so the `?? "n"` fallback answers. (On the base
// the call was performed on the carrier and the compiler aborted.)
BEZEL_TEST(iformattable_typeparam_nullcond_tostring_10033,
           nullcond_tostring_without_a_format_over_a_null_receiver_prints_the_fallback) {
    const JitResult r = runAotChecked(
        "module M;\n"
        "public class Program\n"
        "  static method Q<T>(e: T?): string where T: IFormattable\n"
        "    return e?.ToString() ?? \"n\";\n"
        "  end Q;\n"
        "  public static method Main(): int\n"
        "    var nothing: double? := null;\n"
        "    var last: string := \"\";\n"
        "    for var i in 0..<200 do\n"
        "      last := Q<double>(nothing);\n"
        "    end for;\n"
        "    Console.WriteLine(last);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    didNotCrash(r, 0, "n\n");
    assertNoLeak(r);
}

// ---------------------------------------------------------------------------
// #10033 — ROW G: the issue's LITERAL repro, at T = int and T = long.
// ---------------------------------------------------------------------------

// The ZERO-ARGUMENT `?.` spelling over a bound `T` at an INTEGER type, with
// a NULL receiver, over a 200-iteration loop.
//
// THE FLIP THIS ROW PINS. On the base this shape COMPILED and printed the
// CARRIER's tag byte: "1" for 7 and "0" for the null receiver (the `{ i8, T }`
// carrier's FIRST byte read as the value — the `hasValue` tag, not the
// payload). §7.5 rule 2 requires "7" and the `?? "n"` fallback: "x?.M
// returns null if x is null; otherwise it performs the access". The base's
// ABORT (the double-typed sibling) and this shape's SILENT WRONG OUTPUT are
// the same defect seen from two ends.
//
// THE LEAK. On the tip this row's shape compiled and printed the RIGHT text
// but leaked the minted string — one per non-null call, 200 calls = 200
// leaked strings — because the producer recognizer read the receiver's
// SPELLED type (`T`, a bare type parameter) while the lowering dispatched on
// the CONCRETE type the instantiation binds it to (§14.1), so the consumer
// took the minted string for a borrow and stranded the producer's +1
// (§28.9). `runAotChecked`'s memory net is what observes it.
BEZEL_TEST(iformattable_typeparam_nullcond_tostring_10033,
           nullcond_tostring_without_a_format_at_int_and_long_answers_with_the_payload) {
    const JitResult r = runAotChecked(
        "module M;\n"
        "public class Program\n"
        "  static method Q<T>(e: T?): string where T: IFormattable\n"
        "    return e?.ToString() ?? \"n\";\n"
        "  end Q;\n"
        "  public static method Main(): int\n"
        "    var nothing: int? := null;\n"
        "    var atInt: string := \"\";\n"
        "    var atLong: string := \"\";\n"
        "    var atNull: string := \"\";\n"
        "    for var i in 0..<200 do\n"
        "      atInt := Q<int>(7);\n"
        "      atLong := Q<long>(7);\n"
        "      atNull := Q<int>(nothing);\n"
        "    end for;\n"
        "    Console.WriteLine(atInt);\n"
        "    Console.WriteLine(atLong);\n"
        "    Console.WriteLine(atNull);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    didNotCrash(r, 0, "7\n7\nn\n");
    assertNoLeak(r);
}
