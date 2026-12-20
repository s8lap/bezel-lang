// Regression tests for issue #10488 — "[codegen] the '.' spelling of
// ToString() over a bare type parameter bound to a RECORD ignores the user's
// override ToString() (§14.1 / §8.5 / §7.5 rule 2, v0.363)".
//
// THE DEFECT. A generic method's `e.ToString()` — `e` a bare type parameter,
// the method's body monomorphized per instantiation (§14.1) — rendered the
// RECORD's §8.5 DEFAULT (the synthesized field listing) instead of the
// record's own DECLARED `ToString()`. The issue's literal repro:
//
//     record Pt(X: int): IFormattable
//       public method ToString(format: string): string return "Pt " + format; end ToString;
//       public override method ToString(): string return "Pt"; end ToString;
//     end Pt;
//     static method D<T>(e: T): string where T: IFormattable
//       return e.ToString();
//     end D;
//     var p := new Pt(3);
//     Console.WriteLine(p.ToString());   // "Pt"        — the user's override
//     Console.WriteLine(D<Pt>(p));        // "Pt(X: 3)"  — WRONG: the default
//
// MEASURED on r30-c1 (the base): "Pt" then "Pt(X: 3)". §8.5's first sentence
// makes the explicit `.ToString()` call and the §18.5 hole ONE rule — "a
// record's DECLARED member wins over the synthesized field-listing default" —
// and §14.1 makes the type parameter STAND FOR the concrete type the
// instantiation binds it to, whose own declaration carries that override. So
// the two spellings of ONE member disagreed over the SAME value.
//
// THE ROOT CAUSE. The generic-substituted receiver reached
// `lowerValueSemMethodOn`'s record arm, which rendered the default
// unconditionally. Every SIBLING spelling already honoured the declared
// member: the direct `.ToString()` call (the callee resolves to the user's
// own member, so the value-semantics interception declines and the ordinary
// dispatch calls it), the §18.5 interpolation hole (`emitValueToString`'s
// record arm, #3496) and the BOXED spelling (`boxToStringThunk`'s
// user-override arm, #3900). The generic-substituted arm was the ONE that
// did not.
//
// §7.5 rule 2 ("`x?.M` resolves `M` as `x.M` does") is a TWO-WAY obligation:
// the `?.` spelling must answer as the `.` spelling does, and the `.` spelling
// must answer as the member's own declaration does. The `?.` spelling lowers
// through the same dispatch, so it moves with it.
//
// THE ORACLE. `runAotChecked` — the AOT path with the GENERATED code under
// AddressSanitizer/LeakSanitizer (`detect_leaks=1`), so a leak FAILS the row.
// Each program loops 200 times, so the leak of one minted string per call is
// visible to LeakSanitizer, and each row asserts the program's EXACT stdout
// and its exit code as well: a wrong rendering's oracle is the TEXT, never
// the exit code. The rows also assert that the native toolchain was NOT
// skipped, so a box that cannot build an ASan executable fails LOUDLY
// instead of passing silently.
//
// THE ROWS.
//
//   PRIMARY — the issue's literal repro, over a 200-iteration loop: the
//   `.`-over-a-type-parameter spelling must answer the record's DECLARED
//   `ToString()` ("Pt"), exactly as the direct spelling over the SAME value
//   does ("Pt"). On the base it answered "Pt(X: 3)".
//
//   OWNERSHIP — the same dispatch where the record's declared `ToString()`
//   MINTS a fresh string (a concatenation): the member's +1 must be
//   discharged exactly once (§28.9) — no leak, no double free. On the base
//   the member never ran at all (the default rendering answered instead),
//   so this shape was never exercised.
//
// The base-green CONTROLS (the `?.`-over-a-nullable-`T?` spelling, and a
// record that declares NO `ToString` — whose §8.5 default must stay the
// field listing) are NOT gtest rows: a row that is green on the base pins
// nothing (CLAUDE.md, *Test and oracle rules*). They live with the
// conformance-corpus harvest under
// `/var/tmp/bezel-scratch/r48-m17-10488/probes/corpus-candidates/`.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::checkedToolchainSkipped;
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
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(diagnosticText(r),
                                                   leakedBytes, leakedAllocs);
    BEZEL_EXPECT_FALSE(sawSummary);
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("ERROR: LeakSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("ERROR: AddressSanitizer") ==
                      std::string::npos);
}

// The issue's literal repro, with the two spellings' answers collected over
// a 200-iteration loop (so a leak of one minted string per call is visible
// to LeakSanitizer). `toStringBody` is the record's DECLARED
// `ToString(): string` body — the member §8.5 makes win over the default.
std::string issueProgram(const std::string& toStringBody) {
    return
        "module M;\n"
        "public record Pt(X: int): IFormattable\n"
        "  public method ToString(format: string): string\n"
        "    return \"Pt \" + format;\n"
        "  end ToString;\n"
        "  public override method ToString(): string\n"
        "    " + toStringBody + "\n"
        "  end ToString;\n"
        "end Pt;\n"
        "public class Program\n"
        "  static method D<T>(e: T): string where T: IFormattable\n"
        "    return e.ToString();\n"
        "  end D;\n"
        "  public static method Main(): int\n"
        "    var p := new Pt(3);\n"
        "    var direct: string := \"\";\n"
        "    var viaT: string := \"\";\n"
        "    for var i in 0..<200 do\n"
        "      direct := p.ToString();\n"
        "      viaT := D<Pt>(p);\n"
        "    end for;\n"
        "    Console.WriteLine(direct);\n"
        "    Console.WriteLine(viaT);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
}

}  // namespace

// PRIMARY — the issue's literal repro. The `.`-over-a-type-parameter
// spelling must answer the record's DECLARED `ToString()` ("Pt"), exactly as
// the direct spelling over the SAME value does. §8.5 (the declared member
// wins over the synthesized field-listing default) and §14.1 (the type
// parameter stands for the concrete type the instantiation binds it to).
//
// On the base the second line printed "Pt(X: 3)" — the DEFAULT rendering —
// while the first printed "Pt".
BEZEL_TEST(tostring_typeparam_record_override_10488,
           dot_spelling_over_a_type_parameter_answers_the_records_declared_tostring) {
    const JitResult r =
        runAotChecked(issueProgram("return \"Pt\";"));
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    didNotCrash(r, 0, "Pt\nPt\n");
    assertNoLeak(r);
}

// OWNERSHIP — the same dispatch where the record's declared `ToString()`
// MINTS a fresh string (the concatenation "PT!" + X.ToString()). The
// member's +1 must be discharged exactly once (§28.9): no leak, no double
// free. On the base the member never ran at all (the default rendering
// answered instead), so this shape was never exercised.
//
// The direct spelling's answer is the member's own ("PT!3"); the
// type-parameter spelling must be the SAME.
BEZEL_TEST(tostring_typeparam_record_override_10488,
           the_dispatched_member_mints_and_its_reference_is_discharged_once) {
    const JitResult r =
        runAotChecked(issueProgram("return \"PT!\" + X.ToString();"));
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    didNotCrash(r, 0, "PT!3\nPT!3\n");
    assertNoLeak(r);
}
