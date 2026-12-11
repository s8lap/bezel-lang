// fix #10424 (stdlib §6.8, spec §30.14, v0.361): a MULTI-ARGUMENT
// `Domain.Spawn` is refused at the call site, and the refusal is the WHOLE
// verdict — the spawn's owned-sink rule covers the ONE `arg` a stdlib §6.8
// row binds, and nothing else.
//
// THE GOVERNING TEXT.
//
//   stdlib §6.8 (v0.361) declares every `Domain.Spawn` row with the entry
//   plus AT MOST ONE `arg`; the "aggregate the values" remark names the
//   user's remedy for more than one argument.
//   spec §30.14 (v0.361): "Data enters the new domain only through the
//   explicit `arg` parameters, which must be of sendable types; class-typed
//   arguments are `owned` and are moved through the spawn into the entry's
//   parameter."
//
// WHAT #10424 CHANGES (the cleanup half of #10241's refusal).
//
//   #10241 refused a spawn that passes more than one `arg` at the call
//   site, which left two things behind that no admitted program can reach
//   any more:
//
//   1. the MULTI-ARGUMENT lowering in codegen — the sender's packing of
//      two or more spawn arguments and the lambda adapter's multi-slot
//      pack/unpack (removed);
//   2. the ownership layer's `argPos >= 1` owned-sink rule for Spawn: the
//      only `arg` a stdlib §6.8 row binds is the one at argPos 1, so the
//      rule narrows to `argPos == 1` and the `argPos >= 2` half is gone.
//
//   This file pins the OBSERVABLE consequence of (2): a refused
//   multi-argument spawn carries the §6.8 refusal and NOTHING else — a
//   borrow at pos 2 is not an owned-sink violation any more.
//
// ORACLE.
//
//   `runAot` for the rejections (the diagnostic's TEXT at an EXACT
//   line:column — the first spawn argument that has no row to bind it) and
//   `runAotChecked` for the admitting control (200 iterations under the
//   ASan/LSan leg: a spawn argument the runtime failed to discharge would
//   show up as leaked allocations).
//
// ROWS.
//   R1 (RED without the fix) — the issue's repro with the SECOND spawn
//      argument turned into a BORROW: the §6.8 refusal is the ONLY
//      diagnostic, and no owned-sink violation is reported for the borrow
//      at pos 2. Without the fix the owned-sink rule still covers
//      `argPos >= 1`, so the base reports a SECOND diagnostic
//      ("a borrow cannot be passed where an `owned` value is required") and
//      the program carries TWO errors instead of one.
//
//      The issue's LITERAL repro —
//          public class Worker
//            public static method Make(a: int, b: int): int
//              return a + b;
//            end Make;
//          end Worker;
//          public class C
//            public static async method Main(): Task<int>
//              using var t := Domain.Spawn(Worker.Make, 1, 2);
//      — cannot carry that second diagnostic: its second argument is the
//      VALUE `2`, and a value is not a borrow, so the base's `argPos >= 1`
//      rule has nothing to reject there. A row on the literal repro would
//      therefore be green on BOTH arms, which the lane contract forbids
//      ("Every new gtest row is red on the base"), so the literal repro is
//      not duplicated here: it is already pinned by
//      tests/sema/spawn_multi_arg_admission_10241_test.cpp (R1) and by the
//      conformance cases l6_8_5601 / l6_8_5602, and its verdict was
//      re-measured by probe for this lane (unchanged: the §6.8 refusal,
//      alone, before and after the fix).
//   R2 (the admitting twin — the BOUNDARY CONTROL) — a ONE-argument
//      LAMBDA entry (the path whose lowering #10424 narrows) still
//      compiles, runs, and prints. This row is RED under the plausible
//      wrong fix "refuse every spawn that passes an argument", and RED
//      under a narrowing that dropped the lambda's single `arg`.
//
// Authority: stdlib §6.8, spec §30.14 (v0.361).

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::checkedToolchainSkipped;
using bezel::test::diagnosticMessageCount;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// R1's program — the issue's repro with the SECOND spawn argument turned
// into a BORROW (a `ChannelSender<int>` parameter), which is what makes
// the ownership layer's pos-2 rule observable: the literal `2` of the
// issue's repro is a VALUE, so the base's `argPos >= 1` owned-sink rule
// has nothing to reject there. The entry keeps TWO parameters and the
// call keeps TWO spawn arguments, so the arity rule (#10210) matches and
// only the §6.8 refusal fires.
const char* kBorrowAtPos2 =
    "module M;\n"
    "import System;\n"
    "public class Worker\n"
    "  public static method Make(a: int, b: owned ChannelSender<int>): int\n"
    "    return a;\n"
    "  end Make;\n"
    "end Worker;\n"
    "public class C\n"
    "  public static async method Main(b2: ChannelSender<int>): Task<int>\n"
    "    using var t := Domain.Spawn(Worker.Make, 1, b2);\n"
    "    var z := await t;\n"
    "    Console.WriteLine(z);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end C;\n";

// The call-site diagnostic, BY TEXT.
const char* kMultiArg =
    "Domain.Spawn takes at most one `arg`";

// The ownership layer's owned-sink diagnostic, BY TEXT — the one #10424
// stops producing for a pos-2 argument.
const char* kOwnedSink =
    "a borrow cannot be passed where an `owned` value is required";

// The harness writes the program to a temporary file, so the PATH of a
// diagnostic differs per run; the LINE:COL are the program's own and are
// pinned here — the offending spawn argument, not the call.
bool diagnosticAt(const JitResult& r, const char* needle, int line, int col) {
    const std::string want = ":" + std::to_string(line) + ":" +
                             std::to_string(col) + ": " + needle;
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.message.find(want) != std::string::npos) return true;
    return false;
}

// Every ERROR the harness produced — the §6.8 refusal and nothing else.
// Warnings (the §28.3 auto-drop remark) are not errors and do not count.
int errorDiagnosticCount(const JitResult& r) {
    int n = 0;
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.severity == bezel::Severity::Error) ++n;
    return n;
}

// Every diagnostic the harness produced, concatenated — the sanitizer report
// the checked AOT harness embeds in the diagnostic message when ASan / LSan
// fires.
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
    const unsigned long long leakedAllocations = sawSummary ? leakedAllocs : 0ull;
    const unsigned long long leakedByteCount = sawSummary ? leakedBytes : 0ull;
    BEZEL_EXPECT_EQ(leakedAllocations, 0ull);
    BEZEL_EXPECT_EQ(leakedByteCount, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

}  // namespace

// R1 — RED without the fix: the ownership layer's owned-sink rule covered
// EVERY extra argument (`argPos >= 1`), so a borrow at pos 2 was reported
// as an owned-sink violation ON TOP OF the §6.8 refusal. The rule now
// covers `argPos == 1` — the only `arg` a stdlib §6.8 row binds — so the
// refusal stands alone: ONE error, the §6.8 refusal, at the offending
// argument.
BEZEL_TEST(spawn_multi_arg_lowering_10424,
           borrow_at_pos2_is_not_an_owned_sink_rejected_spec_stdlib_6_8) {
    auto r = runAot(kBorrowAtPos2);
    // The §6.8 refusal, exactly once, at the offending argument.
    BEZEL_EXPECT_EQ(diagnosticMessageCount(r, kMultiArg), 1);
    BEZEL_EXPECT_TRUE(diagnosticAt(r, kMultiArg, 10, 49));
    // …and NOTHING else: pos 2 is not an owned-sink position.
    BEZEL_EXPECT_EQ(diagnosticMessageCount(r, kOwnedSink), 0);
    BEZEL_EXPECT_EQ(errorDiagnosticCount(r), 1);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
}

// R2 — the ADMITTING twin, the boundary control: stdlib §6.8's
// `Spawn<A>(entry: (A) -> (), arg: A)` row binds a ONE-parameter entry
// with ONE spawn argument, so this program must still compile, run, and
// print. The LAMBDA entry is the shape whose lowering #10424 narrows (the
// multi-slot pack/unpack is gone), so this row is what keeps that
// narrowing honest. The loop runs the spawn 200 times under the checked
// AOT path (ASan/LSan): a spawn argument the runtime failed to discharge
// would show up as leaked allocations. RED under the plausible wrong fix
// "refuse every spawn that passes an argument".
BEZEL_TEST(spawn_multi_arg_lowering_10424,
           one_spawn_argument_over_a_lambda_entry_still_runs_spec_stdlib_6_8) {
    auto r = runAotChecked(R"bzl(module M;
import System;
public class C
  public static async method Main(): Task<int>
    var total := 0;
    for var i in 0..<200 do
      using var t := Domain.Spawn(lambda(m: int) => m + 1, i);
      var v := await t;
      total := total + v;
    end for;
    Console.WriteLine(total);
    return 0;
  end Main;
end C;
)bzl");
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("20100\n"));
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    assertNoLeak(r);
}
