// Regression tests for issue #10683 — a `CompareTo` on a NULLABLE `decimal`
// receiver compared against a non-nullable argument answers the WRONG ORDERING,
// because the tagged §7.2 carrier's bytes are compared instead of the value's.
//
// THE ISSUE'S OWN REPRO (v0.361, §4.4 / stdlib §9.3):
//
//     var d: decimal? := 1.5m;
//     var x: decimal  := 2.5m;
//     if d <> null then
//       Console.WriteLine(d.CompareTo(x));     // 1  (must be -1)
//     end;
//
// MEASURED on the base (`r30-c1`, a58e4fade):
//
//   * the NULLABLE RECEIVER answered `1` where §4.4's order says `-1`
//     (1.5 m < 2.5 m);
//   * the NULLABLE ARGUMENT answered `-1` where the order says `1`
//     (2.5 m > 1.5 m) — the same root cause, on the other side;
//   * `d.Round(0)` over a nullable decimal receiver answered `665720004609`
//     where §9.3's `Round` says `2`;
//   * and under ASan the same program is a STACK-BUFFER-OVERFLOW:
//     `AddressSanitizer: stack-buffer-overflow ... in main` — the 20-byte
//     `{i8 hasValue; %bz.decimal}` carrier was stored into the 16-byte
//     `%bz.decimal` slot the runtime's by-pointer ABI takes.
//
// THE DEFECT. §7.2: "A value type wrapped in `?` is an optional" — `decimal?`
// lowers to the tagged `{i8 hasValue; %bz.decimal}` carrier, and §22.6's "a
// read of a binding §7.4 has narrowed non-null is of its non-nullable type"
// retypes the READ, not the STORAGE: the narrowed read still loads the
// carrier. The Decimal instance-method block
// (`tryLowerBuiltinClassCall`, src/codegen/LlvmBackend_Calls.cpp) stored that
// carrier's BYTES into the `%bz.decimal`-typed slot and handed it to
// `bz_decimal_cmp`, which then read the carrier's TAG byte as part of the
// 96-bit mantissa — so the comparison was the ordering of "384.1" (1.5 m read
// through its carrier) against the other operand, not of "1.5".
//
// THE FIX. Take the carrier's PAYLOAD out before the store — exactly as the
// `Guid` arm of the same file does (fix #7342, stdlib §2.6). The extraction
// is sound because §7.4's member-access gate (ExprTC::resolveMemberAccess)
// refuses an UN-narrowed nullable receiver for every member, so a `decimal?`
// receiver that reaches this arm holds a value.
//
// ORACLE. `runAot` — the AOT oracle (never the deprecated in-process JIT
// harness). The defect is a wrong NUMBER, not a memory error, so the plain
// AOT path decides it DETERMINISTICALLY: the base compares the carrier's
// bytes on every run. One row runs the issue's repro under `runAotChecked`
// (generated-code ASan) so the stack-buffer-overflow half of the defect is
// pinned too, and every row asserts the program's own stdout AND its exit
// code.
//
// Cite: spec §4.4 (`decimal` — its exact representation and order), §7.2
// (nullable value types — the tagged carrier), §7.4 (member access on a
// nullable value), §22.6 (the narrowed read is of its non-nullable type),
// stdlib §9.3 (`Decimal.CompareTo` / `Decimal.Round`), v0.361. Related:
// #7342 (the `Guid` twin — the same carrier, already extracted).

#include <string>

#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "support/aot_support.hpp"          // runAot / runAotChecked
#include "support/codegen_support.hpp"      // JitResult
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::checkedToolchainSkipped;
using bezel::test::runAot;
using bezel::test::runAotChecked;
using bezel::test::aot_detail::hasSanitizerReport;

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

// The program ran to completion: it compiled, the sanitizer leg really ran
// (a toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code, it printed EXACTLY the expected
// output, and neither AddressSanitizer nor LeakSanitizer fired.
void ranAndPrinted(const JitResult& r, const std::string& expected) {
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, expected);
    BEZEL_EXPECT_FALSE(hasSanitizerReport(diagnosticText(r)));
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    BEZEL_EXPECT_TRUE(sawSummary == false);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

}  // namespace

// ── THE ISSUE'S OWN REPRO ────────────────────────────────────────────────────
//
// §4.4 (v0.361): 1.5 m < 2.5 m, so the ordering is -1. Before the fix the
// program answered 1 — the ordering of the carrier's bytes ("384.1"), not of
// the value.
//
// FAIL-WITHOUT (base `r30-c1`, a58e4fade): 1.
//
// PASS-WITH: -1.
BEZEL_TEST(decimal_nullable_receiver_compare_to_10683,
           issue_repro_nullable_decimal_receiver_compare_to_spec_4_4) {
    const JitResult r = runAot(R"BZ(
module Repro;
public class Program
  public static method Main(): int
    var d: decimal? := 1.5m;
    var x: decimal := 2.5m;
    if d <> null then
      Console.WriteLine(d.CompareTo(x));
    end;
    return 0;
  end Main;
end Program;
)BZ");
    ranAndPrinted(r, "-1\n");
}

// ── The OTHER SIDE of the same comparison ───────────────────────────────────
//
// The same §7.2 carrier, on the ARGUMENT: a narrowed `decimal?` argument was
// compared as its carrier too, so the ordering was the carrier's bytes'.
//
// §4.4 (v0.361): 2.5 m > 1.5 m, so the ordering is 1.
//
// FAIL-WITHOUT (base `r30-c1`, a58e4fade): -1.
//
// PASS-WITH: 1.
BEZEL_TEST(decimal_nullable_receiver_compare_to_10683,
           nullable_decimal_argument_compare_to_spec_4_4) {
    const JitResult r = runAot(R"BZ(
module Repro;
public class Program
  public static method Main(): int
    var d: decimal := 2.5m;
    var x: decimal? := 1.5m;
    if x <> null then
      Console.WriteLine(d.CompareTo(x));
    end;
    return 0;
  end Main;
end Program;
)BZ");
    ranAndPrinted(r, "1\n");
}

// ── The OTHER member of the same block ──────────────────────────────────────
//
// `Decimal.Round(digits: int)` (stdlib §9.3) takes the same by-pointer
// decimal, so the same carrier reached it: the answer was the carrier's
// bytes read as a decimal.
//
// stdlib §9.3 (v0.361): `Round` is banker's rounding (round-half-to-even),
// and §9.3's `Round` records the same. 1.55 m rounds to 2 at zero digits.
//
// FAIL-WITHOUT (base `r30-c1`, a58e4fade): 665720004609.
//
// PASS-WITH: 2.
BEZEL_TEST(decimal_nullable_receiver_compare_to_10683,
           nullable_decimal_receiver_round_spec_9_3) {
    const JitResult r = runAot(R"BZ(
module Repro;
public class Program
  public static method Main(): int
    var d: decimal? := 1.55m;
    if d <> null then
      Console.WriteLine(d.Round(0));
    end;
    return 0;
  end Main;
end Program;
)BZ");
    ranAndPrinted(r, "2\n");
}

// ── The MEMORY-SAFETY half of the same defect ───────────────────────────────
//
// The carrier is 20 bytes and the runtime's slot is 16, so the base stored
// PAST the slot: an AddressSanitizer stack-buffer-overflow. This row runs
// the issue's repro with the generated code ASan-instrumented
// (`runAotChecked`), so the overflow is caught at the store. The comparison
// runs 200 times, so LeakSanitizer has a signal (a one-shot leak can hide
// under the sanitizer's noise) and so a defect that only shows on the second
// iteration cannot hide behind the first.
//
// FAIL-WITHOUT (base `r30-c1`, a58e4fade): `AddressSanitizer:
// stack-buffer-overflow ... in main` — the run does not complete.
//
// PASS-WITH: the program runs, prints -1 and exits 0, and LeakSanitizer
// counts nothing.
BEZEL_TEST(decimal_nullable_receiver_compare_to_10683,
           issue_repro_nullable_decimal_receiver_asan_leg_spec_7_2) {
    const JitResult r = runAotChecked(R"BZ(
module Repro;
public class Program
  public static method Main(): int
    var d: decimal? := 1.5m;
    var x: decimal := 2.5m;
    var last: int := 0;
    for var i in 0..<200 do
      if d <> null then
        last := d.CompareTo(x);
      end;
    end for;
    Console.WriteLine(last);
    return 0;
  end Main;
end Program;
)BZ");
    ranAndPrinted(r, "-1\n");
    assertNoLeak(r);
}
