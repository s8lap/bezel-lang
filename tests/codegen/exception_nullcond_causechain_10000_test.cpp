// Regression tests for issue #10000 — the `?.` spelling of a §31.4 exception
// CHAIN property read the chain's INTERNAL empty representation (a null
// `bz_array_t*`) as an ABSENT value, so a non-null receiver's chain read as
// null.
//
// ── THE DEFECT ─────────────────────────────────────────────────────────────
//
// language spec §31.4 "Standard exception types" (v0.361) declares the two
// chain properties as NON-NULLABLE:
//
//   public readonly property CauseChain: Array<ExceptionInfo>;   // empty when no cause
//   public readonly property SupersededChain: Array<ExceptionInfo>;   // empty when nothing superseded
//
// and says of the empty chain: "it starts empty and shares the empty-array
// representation, so an exception that supersedes nothing allocates nothing".
// So the empty chain is the EMPTY ARRAY — a shared, zero-element array — and
// NOT an absent value.
//
// language spec §7.5 "Null-conditional access (`?.`)" (v0.361): "`x?.M`
// returns null if `x` is null; otherwise it performs the access. The result
// type is always nullable." A non-null receiver therefore PERFORMS the
// access, and the value it performs is the member's value — the empty array.
//
// The implementation kept the chain's SLOT null for the empty chain (§31.4's
// "allocates nothing") and handed that raw null to user code, so the `?.`
// spelling — whose whole job is to tell "the receiver is null" from "the
// member's value" — could not tell them apart:
//
//   var c: Exception := new Exception("boom");
//   c.CauseChain.Count              // 0  (the array ops read a null array as empty)
//   c?.CauseChain?.Count ?? -1      // -1 (the `?.` chain read the null as ABSENT)
//
// MEASURED on the base (r30-c1): the first line prints 0 and the second -1.
// The same defect made `c?.SupersededChain?.Count ?? -1` print -1, and made
// the `.` spelling's own value leak: `c.CauseChain is null` printed True for
// a property whose declared type is not nullable.
//
// ── THE FIX ────────────────────────────────────────────────────────────────
//
// The chain READERS now hand out the CANONICAL EMPTY ARRAY (one
// process-wide, immortal, zero-element array — `bz_array_empty`) for the
// empty chain, and the codegen's three chain READS (the qualified `.` form,
// the `?.` form and the bare identifier inside a subclass) go through those
// readers instead of loading the slot themselves. The chain SLOT stays null
// (§31.4: an exception that supersedes nothing allocates nothing), so the
// empty chain still allocates nothing — it merely shares the empty-array
// representation the spec names.
//
// The two spellings now agree (§7.5: `x?.M` resolves `M` as `x.M` does): a
// null receiver still yields null (the `?.` short-circuit is untouched), and
// a non-null receiver yields the empty array.
//
// Row 1 is the issue's own repro. Row 2 is the sibling the issue names
// ("and likely SupersededChain"). Both are RED on the base: the `?.` chain
// read the null as absent and printed -1.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "support/aot_support.hpp"   // runAot / runAotChecked — AOT test harness
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

// The issue's own repro: a NON-NULL, cause-less exception. The read is
// looped 200× so a leak in the `?.` path cannot hide under the sanitizer's
// noise (lane contract §8: "a leak repro that runs once can hide under the
// sanitizer's noise"). The `.` spelling is read in the same program: the two
// spellings must AGREE (§7.5), and the `.` spelling is the one that already
// answered 0.
const char* kCauseChainProgram =
    "module M; "
    "public class Program "
    "  public static method Main() "
    "    var dot: int := 0; "
    "    var cond: int := 0; "
    "    for var i in 0..<200 do "
    "      using var c := new Exception(\"boom\"); "
    "      dot := c.CauseChain.Count; "
    "      cond := c?.CauseChain?.Count ?? -1; "
    "    end; "
    "    Console.WriteLine(dot); "
    "    Console.WriteLine(cond); "
    "  end Main; "
    "end Program;";

// The sibling: `SupersededChain` is the other §31.4 chain property, and it
// read the same way — the empty chain's null as an absent value.
const char* kSupersededChainProgram =
    "module M; "
    "public class Program "
    "  public static method Main() "
    "    var cond: int := 0; "
    "    for var i in 0..<200 do "
    "      using var c := new Exception(\"boom\"); "
    "      cond := c?.SupersededChain?.Count ?? -1; "
    "    end; "
    "    Console.WriteLine(cond); "
    "  end Main; "
    "end Program;";

// The program's own diagnostics, as one string (the ASan / leak leg's output
// arrives as diagnostics).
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
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary = bezel::test::aot_detail::parseLeakSummary(
        text, leakedBytes, leakedAllocs);
    const unsigned long long leakedAllocations =
        sawSummary ? leakedAllocs : 0ull;
    const unsigned long long leakedByteCount = sawSummary ? leakedBytes : 0ull;
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocations
                  << " allocation(s) / " << leakedByteCount
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(leakedAllocations, 0ull);
    BEZEL_EXPECT_EQ(leakedByteCount, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

}  // namespace

// ── #10000 repro: `c?.CauseChain?.Count ?? -1` on a NON-NULL cause-less
// exception must be 0 — the `?.` performs the access (§7.5), and the access's
// value is the EMPTY ARRAY (§31.4).
//
// Before the fix: the program printed "0" and "-1" (the `?.` chain read the
// chain's null as an absent value); with the fix it prints "0" and "0".
BEZEL_TEST(codegen_exception_nullcond_causechain_10000,
           nullcond_causechain_on_causeless_exception_reads_the_empty_chain_spec_7_5) {
    const JitResult r = runAotChecked(kCauseChainProgram);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "0\n0\n");
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
    assertNoLeak(r);
}

// ── #10000 sibling: `c?.SupersededChain?.Count ?? -1` on the same exception
// must be 0 — the same §31.4 chain read, the same empty-array value.
//
// Before the fix: the program printed "-1"; with the fix it prints "0".
BEZEL_TEST(codegen_exception_nullcond_causechain_10000,
           nullcond_supersededchain_on_causeless_exception_reads_the_empty_chain_spec_7_5) {
    const JitResult r = runAotChecked(kSupersededChainProgram);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "0\n");
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
    assertNoLeak(r);
}
