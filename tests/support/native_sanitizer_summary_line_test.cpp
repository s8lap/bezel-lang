// fix #10395: the per-process summary line must not read as a REFUSAL when
// the leg ran, and a GENUINE unavailability must still be reported.
//
// WHAT THIS PINS. tests/test_main.cpp prints, at the end of every run:
//
//     NATIVE SANITIZER: <N> check(s) skipped (<parenthetical>)
//
// where <N> is the harness's own chokepoint counter
// (tests/native_test_harness.hpp's nativeSanitizerUnavailableSkips(), #3626)
// and <parenthetical> used to be the UNCONDITIONAL literal
// "(ASan/TSan runtime unavailable — see ...)" — a string literal, printed
// whatever the counter was. So the line said two contradictory things at once:
//
//     NATIVE SANITIZER: 0 check(s) skipped (ASan/TSan runtime unavailable ...)
//
// "0 check(s) skipped" means NOTHING WAS SKIPPED — the sanitizer leg RAN —
// while the parenthetical said the runtime was unavailable. CLAUDE.md tells a
// lane to CONFIRM that very string ("confirm it prints `NATIVE SANITIZER: 0
// check(s) skipped`"), so the confirmation string was also the string that
// read like a refusal. At least a dozen R44 handbacks read the parenthetical
// instead of the counter and declared the ASan leg unrunnable (#10395; the
// same shape was already recorded against this line in #7122).
//
// THE TWO ENDS (the discriminating pair). The line must
//   (a) NOT be readable as "the leg did not run" when the counter says nothing
//       was skipped, and
//   (b) STILL report the unavailability when it is real.
// A fix that only does (a) — e.g. by deleting the parenthetical — would fail
// (b): the reader would no longer be able to tell that the runtime is
// missing. Both ends are pinned below.
//
// HOW IT IS MEASURED (and why the child process is necessary). The line is
// printed by test_main.cpp at the END of a run, so the only way to read it is
// to RUN a binary and capture its output. This test therefore spawns THIS
// binary twice as a child (the same shape as
// tests/support/native_sanitizer_unavailable_loud_test.cpp's
// `force_sanitize_address_makes_unavailable_leg_fail_loudly_3682` and
// tests/support/results_cache_test.cpp's `loud_pass_is_not_stored`).
//
// The child's counter is FORCED to a known value (0 in one child, 3 in the
// other) rather than being left to whatever this box's toolchain does. That
// is what makes the test deterministic on EVERY box: the alternative — wait
// for a genuine outage — would make the (b) half of the pair untestable
// (there is no outage to wait for), and the (a) half would depend on the
// machine's clang. Forcing the counter is not faking the observation: the
// line under test is the REAL printed line, and the counter is the REAL
// counter the harness reads at print time.
//
// The forcing happens ONLY in the spawned child (guarded by an env var), so
// this file's own run never poisons the process-wide tally that
// test_main.cpp prints for THIS run — the same reason
// native_sanitizer_unavailable_loud_test.cpp restores the counter.
//
// A THIRD PROPERTY is pinned because it is what makes the fix safe under the
// suite's own aggregation: scripts/agent_check.sh's merged summary SUMS the
// counter across shards but keeps ONE shard's parenthetical verbatim
// (scripts/agent_check.sh:443-457). A parenthetical that varied with the
// count could therefore be paired with a DIFFERENT count and read backwards.
// The pinned parenthetical is COUNT-INDEPENDENT — the same text at 0 and at 3
// — so the merged line stays true.

#include "native_test_harness.hpp"
#include "support/aot_harness.hpp"
#include "support/aot_support.hpp"  // bezel::test::aot_detail::spawnCaptured
#include "test_harness.hpp"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <iterator>
#include <sstream>
#include <string>
#include <unistd.h>
#include <vector>

namespace aot = bezel::test::aot_detail;

namespace {

// The env var the parent sets on the spawned child. Its presence is what
// tells the two helper tests below that they are running AS the child (and
// may therefore move the counter); without it they do nothing, so this
// file's own run leaves the process-wide tally alone.
constexpr const char* kChildEnv = "BEZEL_10395_SUMMARY_CHILD";

std::string selfExe() {
    char buf[4096];
    const ssize_t n = ::readlink("/proc/self/exe", buf, sizeof(buf) - 1);
    if (n <= 0) return {};
    buf[n] = '\0';
    return std::string(buf);
}

std::string readAll(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return {};
    return std::string((std::istreambuf_iterator<char>(in)),
                       std::istreambuf_iterator<char>());
}

// The ONE line this file is about: the per-process "NATIVE SANITIZER: "
// summary line. The sibling "NATIVE SANITIZER INFRA: " line is EXCLUDED —
// it is a different counter (build/link/exec breaks), and matching it here
// would make the extraction ambiguous.
std::string sanitizerSummaryLine(const std::string& out) {
    std::istringstream in(out);
    std::string line;
    while (std::getline(in, line)) {
        if (line.rfind("NATIVE SANITIZER: ", 0) == 0) return line;
    }
    return {};
}

// The parenthetical — the text between the first '(' and the last ')'.
// Empty when the line has none.
std::string parenthetical(const std::string& line) {
    const std::size_t open = line.find('(');
    const std::size_t close = line.rfind(')');
    if (open == std::string::npos || close == std::string::npos || close < open)
        return {};
    return line.substr(open + 1, close - open - 1);
}

// Run THIS binary as a child, filtered to `filter`, and return its combined
// stdout+stderr. `filter` is matched the way BEZEL_TEST_FILTER is matched —
// as a substring of the test's SUITE or NAME (NOT of the dotted
// "suite.name" full name: a dotted filter matches ZERO tests, and a filter
// that matches zero tests is indistinguishable from success).
std::string runChild(const std::string& filter, std::string& errText) {
    const std::string exe = selfExe();
    errText.clear();
    if (exe.empty()) return {};

    char tmpl[] = "/tmp/bezel_10395_child_XXXXXX";
    const int fd = ::mkstemp(tmpl);
    if (fd < 0) return {};
    ::close(fd);
    const std::string outPath = tmpl;

    bool timedOut = false;
    int execErrno = 0;
    const int status = aot::spawnCaptured(
        {exe}, outPath, outPath, /*timeoutSec=*/180, timedOut,
        {{kChildEnv, "1"},
         {"BEZEL_TEST_FILTER", filter},
         {"BEZEL_TEST_LIST", ""},
         {"BEZEL_TEST_ENUMERATE", ""},
         {"BEZEL_SHARD_COUNT", ""},
         {"BEZEL_SHARD_INDEX", ""},
         {"BEZEL_SHARD_SUMMARY", ""}},
        &execErrno);
    const std::string out = readAll(outPath);
    std::remove(outPath.c_str());
    if (timedOut) errText = "child timed out";
    else if (execErrno != 0) errText = "child exec errno " + std::to_string(execErrno);
    else if (status < 0) errText = "child did not run";
    return out;
}

}  // namespace

// ---------------------------------------------------------------------------
// The two helper tests. Each FORCES the harness's counter to a known value
// and does nothing else, so the child's end-of-run summary line carries that
// value. They are inert unless this process is the spawned child.
// ---------------------------------------------------------------------------
BEZEL_TEST(native_sanitizer_summary_line, child_forces_zero_skips) {
    if (!std::getenv(kChildEnv)) return;
    ::bezel::native_test::nativeSanitizerUnavailableSkips().store(0);
}

BEZEL_TEST(native_sanitizer_summary_line, child_forces_three_skips) {
    if (!std::getenv(kChildEnv)) return;
    ::bezel::native_test::nativeSanitizerUnavailableSkips().store(3);
}

// ---------------------------------------------------------------------------
// (a) The count is 0 — the leg RAN. The line must NOT read as a refusal:
//     it must not carry the old unconditional "ASan/TSan runtime
//     unavailable" assertion, and it must state the availability positively.
//
// FAIL-WITHOUT: before #10395 the line read
//     "NATIVE SANITIZER: 0 check(s) skipped (ASan/TSan runtime unavailable
//      — see ...)"
// so the "must not contain" assertion below fails on the pre-fix code, and
// the "must contain 'available'" assertion fails too.
// ---------------------------------------------------------------------------
BEZEL_TEST(native_sanitizer_summary_line,
           zero_count_line_is_not_readable_as_a_refusal_10395) {
    std::string err;
    const std::string out =
        runChild("child_forces_zero_skips", err);
    if (!err.empty()) {
        std::cout << "--- child error ---\n" << err << "\n--- end ---\n";
    }
    BEZEL_EXPECT_TRUE(err.empty());

    const std::string line = sanitizerSummaryLine(out);
    if (line.empty()) {
        std::cout << "--- child output ---\n" << out << "\n--- end ---\n";
    }
    BEZEL_EXPECT_FALSE(line.empty());
    if (line.empty()) return;

    // The child must have ACTUALLY RUN the helper: a filter that matches zero
    // tests prints "0 passed, 0 failed", which is indistinguishable from
    // success (CLAUDE.md, "Lanes §2" — a filter matching 0 tests is a
    // failure). The helper's own [ RUN ] line is the drop-detection
    // contract for the child.
    BEZEL_EXPECT_TRUE(
        out.find("[ RUN  ] native_sanitizer_summary_line.child_forces_zero_skips") !=
        std::string::npos);

    // The LEADING text is load-bearing (CLAUDE.md, docs/ops/review-contract.md,
    // scripts/pregate.sh's grep, tests/support/results_cache_test.cpp's
    // needle) — pin it byte-for-byte so a future edit cannot move it.
    BEZEL_EXPECT_TRUE(
        line.rfind("NATIVE SANITIZER: 0 check(s) skipped", 0) == 0);

    const std::string par = parenthetical(line);
    BEZEL_EXPECT_FALSE(par.empty());

    // The pre-fix defect, verbatim: the parenthetical asserted
    // unavailability WHATEVER the counter was.
    BEZEL_EXPECT_TRUE(par.find("ASan/TSan runtime unavailable") ==
                       std::string::npos);
    BEZEL_EXPECT_TRUE(par.find("runtime unavailable") == std::string::npos);

    // ...and it must now state the availability POSITIVELY, so a reader who
    // sees "0 check(s) skipped" learns that the leg RAN.
    BEZEL_EXPECT_TRUE(par.find("available") != std::string::npos);
}

// ---------------------------------------------------------------------------
// (b) The count is non-zero — the runtime WAS unavailable. The fix must not
// have deleted that information: the line must still say so.
//
// FAIL-WITHOUT: before #10395 the parenthetical said "ASan/TSan runtime
// unavailable" unconditionally, so this assertion PASSED pre-fix — this half
// is the guard that a "just delete the parenthetical" fix is rejected.
// ---------------------------------------------------------------------------
BEZEL_TEST(native_sanitizer_summary_line,
           non_zero_count_line_still_reports_unavailability_10395) {
    std::string err;
    const std::string out =
        runChild("child_forces_three_skips", err);
    BEZEL_EXPECT_TRUE(err.empty());

    const std::string line = sanitizerSummaryLine(out);
    if (line.empty()) {
        std::cout << "--- child output ---\n" << out << "\n--- end ---\n";
    }
    BEZEL_EXPECT_FALSE(line.empty());
    if (line.empty()) return;

    // The child must have ACTUALLY RUN the helper (a filter matching zero
    // tests prints "0 passed, 0 failed" — indistinguishable from success).
    BEZEL_EXPECT_TRUE(
        out.find("[ RUN  ] native_sanitizer_summary_line.child_forces_three_skips") !=
        std::string::npos);

    BEZEL_EXPECT_TRUE(
        line.rfind("NATIVE SANITIZER: 3 check(s) skipped", 0) == 0);

    const std::string par = parenthetical(line);
    BEZEL_EXPECT_FALSE(par.empty());

    // The unavailability is still REPORTED — the parenthetical says a
    // non-zero count means the runtime was unavailable.
    BEZEL_EXPECT_TRUE(par.find("non-zero count means it was unavailable") !=
                       std::string::npos);
}

// ---------------------------------------------------------------------------
// The property that makes the fix safe under the suite's own aggregation:
// the parenthetical is COUNT-INDEPENDENT. scripts/agent_check.sh sums the
// counter across shards but keeps ONE shard's parenthetical verbatim
// (scripts/agent_check.sh:443-457), so a parenthetical that varied with the
// count could be paired with a DIFFERENT count and read backwards.
// ---------------------------------------------------------------------------
BEZEL_TEST(native_sanitizer_summary_line,
           parenthetical_is_count_independent_10395) {
    std::string err;
    const std::string zeroOut =
        runChild("child_forces_zero_skips", err);
    BEZEL_EXPECT_TRUE(err.empty());
    const std::string threeOut =
        runChild("child_forces_three_skips", err);
    BEZEL_EXPECT_TRUE(err.empty());

    const std::string zeroLine = sanitizerSummaryLine(zeroOut);
    const std::string threeLine = sanitizerSummaryLine(threeOut);
    BEZEL_EXPECT_FALSE(zeroLine.empty());
    BEZEL_EXPECT_FALSE(threeLine.empty());
    if (zeroLine.empty() || threeLine.empty()) return;

    BEZEL_EXPECT_TRUE(parenthetical(zeroLine) == parenthetical(threeLine));
}
