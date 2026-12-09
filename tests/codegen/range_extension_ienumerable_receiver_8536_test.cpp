// Regression test for issue #8536 — a USER `extension IEnumerable<T>` block
// must be APPLICABLE to a `Range<T>` receiver.
//
// THE DEFECT. stdlib §9.8 (v0.357) declares
// `public record Range<T>: IEnumerable<T>`, and language spec §26.5 rule 2
// (v0.355) searches "extension blocks on `x`'s type, base types, or
// implemented interfaces" — so `extension IEnumerable<T>` is a CANDIDATE for
// a `Range<T>` receiver. The §26.5 builtin-conformance table carries that
// row (#8393), but #8393 GATED the walk for a builtin `Range` receiver: the
// §16.3 / #7029 `Range<T>` → `IEnumerable<T>` conversion is admitted only
// where codegen's owning enumerator frame has a disposal edge (a local
// declaration's initializer, a method or constructor ARGUMENT, or a returned
// value), and an extension RECEIVER was none of those — so a matched block
// would reach codegen and lower to NOTHING.
//
// MEASURED on the base (the issue's own repro):
//
//   `R42Tag` on built-in type `Range` produced no value, and no dispatch arm
//   emitted any code for this call. `Range` has no user declaration, so its
//   member surface is exactly what the standard library documents for it:
//   either `R42Tag` is not on that surface (a misspelling), or it is
//   documented but not implemented by this compiler (#2457)
//
// (and, with the gate lifted but nothing converting the receiver: the program
// COMPILED, printed nothing, and emitted only an internal "the argument of
// this `Console.WriteLine` failed to lower to a value" warning (#3079) — a
// silent wrong answer where the base gave a clean refusal.)
//
// THE REPAIR. The extension RECEIVER position now MATERIALIZES the range
// into a snapshot and OWNS it — the disposal edge §16.3 / #7029 asks for at
// a conversion position. The value produced is the same shape an `Array<T>`
// / `FrozenArray<T>` receiver already passes (the raw `bz_array_t*` the
// extension body's `for var x in this` scans with the array protocol), so the
// body's own use of `this` works. §26.7 keeps the receiver a BORROW: the
// callee may not store it, return it, or dispose it, so the CALLER releases
// the snapshot at the end of the enclosing scope.
//
// ORACLE. Exact stdout + exit code on every row. The leak row LOOPS (200
// iterations inside the program) so a per-call leak cannot hide under the
// sanitizer's noise, and asserts that LeakSanitizer counted nothing (the
// `runAotChecked` row — the ASan leg over the GENERATED code).
//
// ROWS (all RED on the base, GREEN with the fix).
//   Row 1 — the ISSUE'S OWN REPRO: `(1..10).R42Tag()` over a USER
//           `extension IEnumerable<T>` block.
//   Row 2 — the BODY USES `this`: the block sums the receiver's elements
//           (`for var x in this`), so the receiver position must produce a
//           real enumerable value, not a placeholder.
//   Row 3 — the `Range<T>` LOCAL receiver (`var r: Range<int> := 1..10;`),
//           the same shape as the expression receiver.
//   Row 4 — the LEAK row: 200 iterations, stdout + exit code.
//   Row 5 — the LEAK row's ASan leg: the same program under
//           `runAotChecked`, asserting LeakSanitizer counted nothing.
//
// The POSITIVE CONTROL (the same block over an `Array<int>` receiver) is
// green on BOTH arms, so it is a corpus candidate, not a gtest row (lane
// contract §7) — see the note at the end of this file.
//
// per §26.5 rule 2, §26.7, §16.3, §5.1, stdlib §9.8 (issue #8536)

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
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

// The program RAN (it compiled, linked and started) and exited with the
// expected code, and printed exactly the expected text.
void expectRan(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    const unsigned long long leakedAllocations = sawSummary ? leakedAllocs : 0ull;
    const unsigned long long leakedByteCount = sawSummary ? leakedBytes : 0ull;
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocations
                  << " allocation(s) / " << leakedByteCount
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(leakedAllocations, 0ull);
    BEZEL_EXPECT_EQ(leakedByteCount, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

// The issue's block: ONE user `extension IEnumerable<T>` with two members —
// one that ignores the receiver and one that SCANS it.
const char* kExt =
    "module M;\n"
    "extension IEnumerable<T>\n"
    "  public method R42Tag(): int => 7;\n"
    "  public method TagSum(): int\n"
    "    var s := 0;\n"
    "    for var x in this do s := s + x; end;\n"
    "    return s;\n"
    "  end TagSum;\n"
    "end;\n"
    "class C\n"
    "  public static method Main(): int\n";

// 200 iterations of the issue's receiver shape, so a per-call leak cannot
// hide under the sanitizer's noise.
const char* kLoop200 =
    "    var total := 0;\n"
    "    var i := 0;\n"
    "    while i < 200 do\n"
    "      total := total + (1..10).TagSum();\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    Console.WriteLine(total);\n";

}  // namespace

// ---- the issue's own repro ----------------------------------------------------

// Row 1.  The issue's literal repro: `(1..10).R42Tag()` over a USER
// `extension IEnumerable<T>` block.  On the base this was REFUSED with the
// #2457 "produced no value, and no dispatch arm emitted any code" error.
BEZEL_TEST(range_extension_ienumerable_receiver_8536, issue_repro_reaches_ienumerable_extension) {
    const JitResult r = runAot(
        std::string(kExt) +
        "    Console.WriteLine((1..10).R42Tag());\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n");
    expectRan(r, 0, "7\n");
}

// Row 2.  The block's BODY uses the receiver (`for var x in this`), so the
// receiver position must produce a real enumerable value: 1 + … + 10 = 55.
BEZEL_TEST(range_extension_ienumerable_receiver_8536, body_scans_the_range_receiver) {
    const JitResult r = runAot(
        std::string(kExt) +
        "    Console.WriteLine((1..10).TagSum());\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n");
    expectRan(r, 0, "55\n");
}

// Row 3.  The `Range<T>` LOCAL receiver — the same block over a bound range.
BEZEL_TEST(range_extension_ienumerable_receiver_8536, local_range_binding_reaches_extension) {
    const JitResult r = runAot(
        std::string(kExt) +
        "    var r: Range<int> := 1..10;\n"
        "    Console.WriteLine(r.R42Tag());\n"
        "    Console.WriteLine(r.TagSum());\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n");
    expectRan(r, 0, "7\n55\n");
}

// Row 4.  The LEAK row: 200 iterations of the receiver shape.  200 × 55 =
// 11000.  The snapshot the receiver position materializes is the CALLER's
// (§26.7: the extension receiver is a borrow), so it must be released at the
// end of the enclosing scope — once per iteration.
BEZEL_TEST(range_extension_ienumerable_receiver_8536, receiver_snapshot_is_released_over_200_iterations) {
    const JitResult r = runAot(
        std::string(kExt) + kLoop200 +
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n");
    expectRan(r, 0, "11000\n");
}

// Row 5.  The same program under the ASan leg (the generated code is
// instrumented and run under AddressSanitizer / LeakSanitizer): the snapshot
// must not leak, and nothing may read freed memory.
BEZEL_TEST(range_extension_ienumerable_receiver_8536, receiver_snapshot_leaks_nothing_under_asan) {
    const JitResult r = runAotChecked(
        std::string(kExt) + kLoop200 +
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n");
    expectRan(r, 0, "11000\n");
    assertNoLeak(r);
}

// The POSITIVE CONTROL — the same block over an `Array<int>` receiver — is
// green on BOTH arms (it is admitted before the fix and after it), so it is
// NOT a gtest row (lane contract §7: "a program that is green on both arms is
// not a gtest row"). It rides with §26.5 rule 2 as a corpus candidate in the
// lane's probe directory:
// `/var/tmp/bezel-scratch/r45-m38-ext-ienum-range/probes/corpus-candidates/
//  array_receiver_ienumerable_extension_control.bzl`
