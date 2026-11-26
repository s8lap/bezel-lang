// fix #9369 (spec §2.7 *Enclosing-type members* / §8.1 / §8.5, v0.359): the
// root `Object`'s INHERITED members are unreachable by BARE name in a class
// body — the AOT RUN row for the call.
//
// The sema rows (tests/sema/object_inherited_bare_name_9369_test.cpp) pin the
// RESOLUTION; this row pins the RUNTIME: the bare `ToString()` must produce
// the very string the qualified `k.ToString()` produces (§8.5's default for a
// class is the runtime type's qualified name), and the 200-iteration loop
// must not leak.
//
// ⚠ WHY THE LOOP IS 200× AND NOT ONE: a leak repro that runs ONCE can hide
// under the sanitizer's noise — the leak-checking rule ("loop 50–500×") — so
// the loop is what makes `assertNoLeak` a fact about this call rather than
// about one lucky allocation.
//
// ORACLE. `runAotChecked` — the AOT path WITH the generated-code sanitizer
// (the ownership/disposal work must run under it, lane contract §5), so
// `assertNoLeak` sees the program's own allocations. The row fails loudly if
// the sanitizer leg was SKIPPED (a toolchain skip must never read as a pass).

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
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

// The program ran to completion: it compiled, the sanitizer leg really ran
// (a toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the exact expected output,
// and neither AddressSanitizer nor LeakSanitizer fired. `runAotChecked`
// reports an abort and any sanitizer report as `ran == false`.
void expectClean(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    assertNoLeak(r);
}

}  // namespace

// ===========================================================================
// THE ISSUE'S OWN REPRO, looped 200×: the bare `ToString()` in a class body
// is `this.ToString()`, and §8.5's default for a class is the runtime type's
// qualified name — "M.K". The loop accumulates the LENGTH of the 200 answers,
// so every call's string is consumed (and discharged) rather than dropped.
//
// FAILS-WITHOUT: the program is REJECTED — "unresolved identifier
//   `ToString`" — so the sanitizer leg never runs and the row fails on
//   `r.ran`.
// PASSES-WITH: "600" (200 × the 3 characters of "M.K"), exit 0, no leak.
// ===========================================================================
BEZEL_TEST(object_inherited_bare_name_9369_codegen,
           spec_8_5_bare_ToString_answers_the_qualified_type_name_200x) {
    const std::string src =
        "module M; "
        "import System; "
        "public class K "
        "  public method S(): string => ToString(); "
        "end K; "
        "public class Program "
        "  public static method Main(): int "
        "    var k := new K(); "
        "    var n := 0; "
        "    for var j in 0..<200 do "
        "      n := n + k.S().Length; "
        "    end; "
        "    Console.WriteLine(n); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAotChecked(src);
    expectClean(r, 0, "600\n");
}
