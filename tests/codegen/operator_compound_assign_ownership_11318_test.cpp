// fix #11318 (§25.1, §6.6, §4.6, §37.8, v0.377): the COMPOUND ASSIGNMENT
// `s += v` over a USER-DEFINED OPERATOR leaks the value it displaces.
//
// THE DEFECT. §25.1: "the compound forms desugar mechanically to
// read-modify-write using the underlying binary operator's overload" — so
// `s += v` is `s := s + v` (§6.6), and the store back DISPLACES the target's
// old value. The plain `:=` path discharges that displacement through the
// #429 pair (`lowerStringFieldStore` for a class string FIELD,
// `lowerStringLocalReassign` for a string LOCAL): retain-new-or-transfer /
// store / release-old. The compound path used NEITHER, so the DISPLACED
// string's +1 was stranded — one leaked string per compound assignment.
//
// §25: "Operators are declared as `public static` methods using the `operator`
// keyword." So `s + v` over a type that declares `operator +` CALLS a method,
// and the compound store's NEW VALUE is that method's result — a +1 producer
// (the operator's body produces it, and the runtime reclaims it: §4.6). The
// compound path holds the operator's OPERAND, not its result, so the producer
// fact cannot be read off the expression the way the plain path reads it; it
// is read from the callee instead, through the ONE resolver
// (`sema::calleeMethodSymbol`).
//
// MEASURED on the base (dfeb43c72), generated-code ASan/LSan, 200
// evaluations per row:
//
//   row 1 (a LOCAL target)   7290 B in 400 allocations  (the plain `:=` twin clean)
//   row 2 (a FIELD target)   7290 B in 400 allocations  (the plain `:=` twin clean)
//
// ORACLE. The AOT family (`runAotChecked` — the shipping AOT path under the
// ASan/LSan net, never the deprecated in-process JIT harness). Every row
// asserts the program's own stdout and exit code, so a silent zero-fill
// cannot pass, and the leak rows assert the LEAK count (0 allocations, 0
// bytes) over the issue's own 200 iterations.
//
// FAIL-WITHOUT. Rows 1 and 2 are RED on the base: the program leaks (above),
// so the ASan/LSan leg fails them (`ran == false`).

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "support/aot_support.hpp"
#include "test_harness.hpp"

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
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0. The
// count is read with the harness's own parser
// (`bezel::test::aot_detail::parseLeakSummary`), the way the neighbouring
// leak rows read it.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary = bezel::test::aot_detail::parseLeakSummary(
        text, leakedBytes, leakedAllocs);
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

// The program ran to completion: it compiled, the sanitizer leg really ran
// (a toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the exact expected output,
// and neither AddressSanitizer nor the runtime's §37.8 over-release check
// fired. `runAotChecked` reports an abort and any sanitizer report as
// `ran == false`.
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

// ROW 1 — a LOCAL target (§25.1 / §6.6 / §4.6 / §37.8, v0.377).
//
// `s += new V(i);` over `operator +(a: string, b: V): string` — the operator
// appends the record's number to the string. The compound store displaces
// `s`'s old value, and the displaced value's +1 was the leak.
//
// The output is data-dependent on the operands' string lengths (3 for
// i < 10, 5 for i < 100, 7 above), so the row cannot pass on a program whose
// compound store was misread.
//
// RED on the base (dfeb43c72): 7290 B in 400 allocations over the 200
// evaluations. The plain-assignment twin (`s := s + new V(i);`) is clean.
BEZEL_TEST(operator_compound_assign_ownership_11318,
           compound_assign_local_released_spec_25_1) {
    auto r = runAotChecked(
        "module M; import System; "
        "public record V(N: int) "
        "  public static pure method operator +(a: string, b: V): string "
        "    => a + b.N.ToString(); "
        "end V; "
        "public class Program "
        "  static method Run(i: int): int "
        "    var s := \"a\" + i.ToString(); "
        "    s += new V(i); "
        "    return s.Length; "
        "  end Run; "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var i in 0..<200 do t := t + Run(i); end for; "
        "    Console.WriteLine($\"{t}\"); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    didNotCrash(r, 0, "1180\n");
    assertNoLeak(r);
}

// ROW 2 — a FIELD target (§25.1 / §6.6 / §4.6 / §37.8, v0.377).
//
// The same compound store, but into a CLASS string field. §37.8: the field
// holds an INDEPENDENT +1 for its current value, released on the owner's
// disposal — so the compound store must release the value it displaces, or
// that reference is stranded.
//
// RED on the base (dfeb43c72): 7290 B in 400 allocations over the 200
// evaluations. The plain-assignment twin (`h.Slot := V.Cat(h.Slot, new V(i));`)
// is clean.
BEZEL_TEST(operator_compound_assign_ownership_11318,
           compound_assign_field_released_spec_25_1) {
    auto r = runAotChecked(
        "module M; import System; "
        "public record V(N: int) "
        "  public static pure method operator +(a: string, b: V): string "
        "    => a + b.N.ToString(); "
        "end V; "
        "public class Holder "
        "  public Slot: string := \"\"; "
        "end Holder; "
        "public class Program "
        "  static method Run(i: int): int "
        "    using var h := new Holder(); "
        "    h.Slot := \"a\" + i.ToString(); "
        "    h.Slot += new V(i); "
        "    return h.Slot.Length; "
        "  end Run; "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var i in 0..<200 do t := t + Run(i); end for; "
        "    Console.WriteLine($\"{t}\"); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    didNotCrash(r, 0, "1180\n");
    assertNoLeak(r);
}

}  // namespace
