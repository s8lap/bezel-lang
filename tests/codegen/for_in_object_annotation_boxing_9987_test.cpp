// fix #9987 — a `for` loop variable annotated `Object` over a source whose
// ELEMENT is a VALUE type was not boxed: the slot kept the element's own
// LLVM value (an i32) while the body read it as an `Object` pointer, so every
// element printed "System.Object" (the value's own bytes read as a vtable
// pointer).
//
// spec §21.4 (v0.361): "An optional type annotation must match or be
// implicitly convertible from the source's element type", and the loop
// variable then HAS the annotated type. spec §5.1 *Reference conversions*
// (v0.361): "any type to `Object`: reference types (classes including the
// heap arrays, interfaces, `string`, function types) directly; value types
// (primitives, records, enums, choices, non-owning inline arrays, the unit
// type) by boxing (§8.6)". spec §8.6 (v0.361): "When a value type is used
// where `Object` (or an interface implemented by the value type) is expected,
// the value is boxed: a heap-allocated wrapper holds the value."
//
// The ORACLE is the RUN with exact stdout (AOT harness, LeakSanitizer).

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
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

JitResult run(const std::string& body) {
    return runAotChecked(std::string("module P9987;\nimport System;\n"
        "import System.Collections;\npublic class Program\n"
        "  public static method Main(): int\n") + body +
        "    return 0;\n  end Main;\nend Program;\n");
}

}  // namespace

// ── THE ISSUE'S OWN REPRO ────────────────────────────────────────────────────
// #9987: `for var x: Object in Array<int>` — the loop variable's type is
// `Object`, so each element (an `int`, a value type) reaches it through
// §5.1's boxing reference conversion: the body sees a boxed value, and the
// box renders the VALUE (§8.5), not the class-default "System.Object".
BEZEL_TEST(for_in_object_annotation_boxing_9987, object_annotation_boxes_the_element) {
    expectClean(run(R"BZL(
    var ints := new Array<int>(); ints.Add(5); ints.Add(1234567);
    for var x: Object in ints do Console.WriteLine(x); end for;
)BZL"), 0, "5\n1234567\n");
}

// The same conversion over a RANGE source (the issue names `in 1..2` as well):
// the range's element is an `int` too, so it boxes the same way.
BEZEL_TEST(for_in_object_annotation_boxing_9987, range_source_is_boxed) {
    expectClean(run(R"BZL(
    for var x: Object in 1..2 do Console.WriteLine(x); end for;
)BZL"), 0, "1\n2\n");
}

// 200 iterations of the boxing conversion, under the sanitizer: every
// iteration mints one §8.6 box (a fresh +1, §28.9) and the iteration's end
// releases it, so nothing leaks.
BEZEL_TEST(for_in_object_annotation_boxing_9987, repeated_loop_leaks_nothing) {
    expectClean(run(R"BZL(
    var ints := new Array<int>(); ints.Add(5); ints.Add(1234567);
    var n := 0;
    for var k in 0..<200 do
      for var x: Object in ints do
        n := n + 1;
        if k = 199 then Console.WriteLine(x); end if;
      end for;
    end for;
    Console.WriteLine(n);
)BZL"), 0, "5\n1234567\n400\n");
}
