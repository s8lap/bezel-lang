// Regression tests for issue #9538 — the §17.13 discard `_ := f;` of a
// FUNCTION-TYPED LOCAL leaked that local's 64 B closure cell.
//
// §17.13 (v0.360): a discard needs "no disposal ... so the discard does
// nothing beyond the warning suppression" — it removes the `Dispose()`, not
// the runtime's own release. §28.9 (v0.360): "Runtime management governs the
// *function value itself* — the heap-allocated closure object that backs it",
// so the local still gives its cell back exactly once, at its scope end.
//
// ROOT CAUSE. ClosureEscapeWalker read the bare identifier operand of a
// discard as an ESCAPE, so the local's scope-end release was never armed and
// nothing at the discard released the cell either.
//
// Oracle: `runAotChecked` (ASan + LSan over the generated module), loops of
// 200 iterations.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    const unsigned long long a = sawSummary ? leakedAllocs : 0ull;
    const unsigned long long b = sawSummary ? leakedBytes : 0ull;
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << a << " allocation(s) / " << b
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(a, 0ull);
    BEZEL_EXPECT_EQ(b, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

void expectClean(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    assertNoLeak(r);
}

std::string program(const std::string& members, const std::string& mainBody) {
    return R"BZL(
module M;
public class Program
)BZL" + members + R"BZL(
  public static method Main(): int
)BZL" + mainBody + R"BZL(
  end Main;
end Program;
)BZL";
}

const char* kMk =
    "  static method Mk(): (int) -> int => lambda(x: int) => x * 3;\n";

}  // namespace

// ROW 1 — the issue's literal repro (§17.13, §28.9, v0.360). RED on the base:
// 12800 B leaked in 200 allocations.
BEZEL_TEST(discard_function_local_release_9538,
           issue_repro_discard_of_method_closure_local_spec_17_13) {
    expectClean(runAotChecked(program(kMk,
        "    var t := 0;\n"
        "    for var i in 0 ..< 200 do\n"
        "      var f := Mk();\n"
        "      _ := f;\n"
        "      t := t + 1;\n"
        "    end for;\n"
        "    Console.WriteLine(t);\n"
        "    return 0;\n")), "200\n");
}

// ROW 2 — the local is USED AFTER the discard: the discard must not release
// it early (no use-after-free), and the single scope-end release still runs.
BEZEL_TEST(discard_function_local_release_9538,
           discarded_closure_local_still_usable_after_spec_17_13) {
    expectClean(runAotChecked(program(kMk,
        "    var t := 0;\n"
        "    for var i in 0 ..< 200 do\n"
        "      var f := Mk();\n"
        "      _ := f;\n"
        "      t := t + f(i);\n"
        "    end for;\n"
        "    Console.WriteLine(t);\n"
        "    return 0;\n")), "59700\n");
}

// ROW 3 — a CAPTURING lambda-literal local (a cell plus a captured-int cell).
BEZEL_TEST(discard_function_local_release_9538,
           discard_of_capturing_lambda_local_spec_17_13) {
    expectClean(runAotChecked(program("",
        "    var t := 0;\n"
        "    for var i in 0 ..< 200 do\n"
        "      var k := i;\n"
        "      var f := lambda(x: int) => x + k;\n"
        "      _ := f;\n"
        "      t := t + f(1);\n"
        "    end for;\n"
        "    Console.WriteLine(t);\n"
        "    return 0;\n")), "20100\n");
}

// ROW 4 — the STRING twin: `_ := s;` over a string local. The same walker
// shape disarmed the string local's scope-end release (§17.13, §28.9).
// The local is read after the discard (no early release / double free).
BEZEL_TEST(discard_function_local_release_9538,
           discard_of_string_local_spec_17_13) {
    expectClean(runAotChecked(program("",
        "    var t := 0;\n"
        "    for var i in 0 ..< 200 do\n"
        "      var s := \"ab\" + i.ToString();\n"
        "      _ := s;\n"
        "      t := t + s.Length;\n"
        "    end for;\n"
        "    Console.WriteLine(t);\n"
        "    return 0;\n")), "890\n");
}
