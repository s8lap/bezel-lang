// Spec-derived regression test for issue #10122 — a CONSTRUCTED
// `new DrainedEntry<K, V>(key, value)` is NEVER DISPOSED when (1) the
// variable holding it is overwritten, (2) it is an unbound temporary, or
// (3) it is discarded with `_ :=` (§28.7, §28.3.11, §17.13, stdlib §4.9,
// v0.361).
//
// THE DECLARATION (stdlib §4.9, v0.361), VERBATIM:
//
//     public class DrainedEntry<K, V>: IDisposable where V: class
//       public constructor(key: K, owned value: V);  // ownership of value transfers in
//       public readonly property Key: K;             // borrow / value copy of the key
//       public owned Value: V;                        // owned — DrainedEntry is a class,
//                                                     //   so it may own its Value field
//     end DrainedEntry;
//
// ⇒ The CONSTRUCTED entry OWNS its `V` (stdlib §4.9's `public owned Value: V;`
// — §28.5's owned-field cascade), and — at K = string — a +1 on the key
// (§28.9's owner model: the entry holds a reference of its OWN on the key).
// So an entry that is never discharged leaks BOTH.
//
// THE THREE DEFECTS (issue #10122; MEASURED on r30-c1 + #10007 under
// ASan/LSan, the destructor's own `disp N` line making the miss visible):
//
//   1. THE OVERWRITE. `var e := new DrainedEntry<string, R>(…); e := new
//      DrainedEntry<string, R>(…);` — §28.7: "Assignment to an owned field or
//      owned local disposes the displaced value" — "if the previous value is
//      live (non-null and not moved-from …), it is disposed". MEASURED: the
//      displaced entry's `V` was never disposed (no `disp 1`), and 51 byte(s)
//      leaked in 3 allocation(s).
//   2. THE UNBOUND TEMPORARY. `Console.WriteLine(new DrainedEntry<string, R>(…).
//      Key);` — §28.3.11: an unbound owned temporary "is disposed at the end
//      of the full expression in which it is produced, after every use of it
//      within that expression has completed". MEASURED: no `disp 1`, and 16
//      byte(s) leaked in 1 allocation(s).
//   3. THE DISCARD. `_ := new DrainedEntry<string, R>(…);` — §17.13: the
//      discard form `_ := expr;` "disposes the value at the end of the discard
//      statement". MEASURED: no `disp 1`, and 51 byte(s) leaked in 3
//      allocation(s).
//
// THE COMMON HEADER (the destructor makes a missed disposal visible):
//
//     module M;
//     public class R
//       public V: int;
//       public constructor(v: int) V := v; end constructor;
//       destructor Console.WriteLine($"disp {V}"); end destructor;
//     end R;
//
// THE ORACLES. Each row pins BOTH:
//
//   * the CRASH oracle (`runAot`) — the program must run to completion, exit
//     0, and print EXACTLY the expected lines. A leak assertion alone cannot
//     prove the absence of a use-after-free or a double free (a UAF aborts
//     the process BEFORE LeakSanitizer prints its summary, so it reads as
//     "0 leaked");
//   * the LEAK oracle (`runAotChecked`, which hardcodes `detect_leaks = true`)
//     — the same program under ASan/LSan, with the same exact stdout and no
//     leak report.
//
// ⚠ THE ORACLE TRAP. `runAot` fills `JitResult::diagnostics` only on a
// REJECT, so "this program draws no diagnostic X" is VACUOUS on a program that
// COMPILES. The leak is therefore observed through the RUN's own diagnostics
// (the LSan summary is carried as an Error diagnostic), exactly as the
// neighbouring #10007 rows do.
//
// ⚠ THE LOOP. Every row runs the shape 200 times: a ONE-SHOT leak repro can
// hide under the sanitizer's noise floor, and the loop also pins the
// per-iteration reference balance (a leak of one entry per iteration is
// 200 entries' worth).

#include <string>

#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "support/aot_support.hpp"
#include "support/ownership_support.hpp"
#include "test_harness.hpp"

using bezel::test::checkedToolchainSkipped;
using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// The iterations every row runs. 200 is the middle of the 100–200 band the
// lane contract asks for, and 200 iterations of the shape is what turns a
// 16-byte leak into 3 200 bytes — far above the sanitizer's noise floor.
constexpr int kIterations = 200;

// The issue's common header: the class whose destructor makes a missed
// disposal VISIBLE.
std::string header() {
    return
        "module M;\n"
        "public class R\n"
        "  public V: int;\n"
        "  public constructor(v: int) V := v; end constructor;\n"
        "  destructor Console.WriteLine($\"disp {V}\"); end destructor;\n"
        "end R;\n";
}

// A program whose `Main` runs `body` 200 times.
std::string program(const std::string& body) {
    return header() +
        "public class C\n"
        "  public static method Main(): int\n"
        "    var i := 0;\n"
        "    while i < " + std::to_string(kIterations) + " do\n"
        "      " + body +
        "      i := i + 1;\n"
        "    end while;\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n";
}

// The expected stdout of `lines` repeated once per iteration.
std::string expected(const std::string& lines) {
    std::string out;
    for (int i = 0; i < kIterations; ++i) out += lines;
    return out;
}

// A row's two oracles: the CRASH one (`runAot`) and the LEAK one
// (`runAotChecked`). Both assert the EXACT stdout and the exit code; the
// second also asserts that no leak was reported.
void expectExactStdoutAndNoLeak(const std::string& prog,
                                const std::string& want) {
    {
        JitResult r = runAot(prog);
        BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
        BEZEL_EXPECT_TRUE(r.ran);
        BEZEL_EXPECT_EQ(r.exitCode, 0);
        BEZEL_EXPECT_EQ(r.stdoutText, want);
    }
    {
        JitResult r = runAotChecked(prog);
        BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
        BEZEL_EXPECT_TRUE(r.ran);
        BEZEL_EXPECT_EQ(r.exitCode, 0);
        BEZEL_EXPECT_EQ(r.stdoutText, want);
        // The LEAK oracle: the LeakSanitizer summary is carried as an Error
        // diagnostic on the run's result.
        for (const auto& d : r.diagnostics.diagnostics())
            BEZEL_EXPECT_TRUE(d.message.find("byte(s) leaked") ==
                              std::string::npos);
    }
}

}  // namespace

// ── 1. THE OVERWRITE (§28.7) ────────────────────────────────────────────────

BEZEL_TEST(drained_entry_ctor_10122,
           the_overwritten_entry_is_disposed_spec_28_7_stdlib_4_9) {
    // §28.7: "Assignment to an owned field or owned local disposes the
    // displaced value" — "if the previous value is live (non-null and not
    // moved-from …), it is disposed". The displaced entry OWNS its `V`
    // (stdlib §4.9's `public owned Value: V;`), so the displaced entry's
    // `V` is disposed: the destructor prints `disp 1`.
    //
    // The ORDER is pinned too: the displaced entry is disposed at the
    // REASSIGNMENT (before the read), the new entry at the explicit
    // `e.Dispose()` (after it) — so the iteration prints
    // `disp 1`, `k2`, `disp 2`.
    expectExactStdoutAndNoLeak(
        program(
            "var e := new DrainedEntry<string, R>($\"k{1}\", new R(1));\n"
            "      e := new DrainedEntry<string, R>($\"k{2}\", new R(2));\n"
            "      Console.WriteLine(e.Key);\n"
            "      e.Dispose();"),
        expected("disp 1\nk2\ndisp 2\n"));
}

// ── 2. THE UNBOUND TEMPORARY (§28.3.11) ─────────────────────────────────────

BEZEL_TEST(drained_entry_ctor_10122,
           the_unbound_temporary_is_disposed_spec_28_3_11_stdlib_4_9) {
    // §28.3.11: an unbound owned temporary "is disposed at the end of the
    // full expression in which it is produced, after every use of it within
    // that expression has completed". The full expression here is the
    // `Console.WriteLine(…)` call, so the entry's `V` is disposed AFTER the
    // key is printed: the iteration prints `k1`, `disp 1`.
    //
    // The key is a RUNTIME-PRODUCED string (an interpolation), not a
    // literal: a literal is an immortal sentinel, so a literal key could not
    // tell a balanced reference count from an unbalanced one.
    expectExactStdoutAndNoLeak(
        program(
            "Console.WriteLine(new DrainedEntry<string, R>($\"k{1}\", new R(1)).Key);"),
        expected("k1\ndisp 1\n"));
}

// ── 3. THE DISCARD (§17.13) ─────────────────────────────────────────────────

BEZEL_TEST(drained_entry_ctor_10122,
           the_discarded_entry_is_disposed_spec_17_13_stdlib_4_9) {
    // §17.13: the discard form `_ := expr;` "disposes the value at the end of
    // the discard statement" — for a CLASS or interface type. The §4.9 entry
    // is such a type: it OWNS its `V`, so a discarded entry is an unbound
    // owned temporary that nothing else discharges. The iteration prints
    // `disp 1` and nothing else.
    expectExactStdoutAndNoLeak(
        program(
            "_ := new DrainedEntry<string, R>($\"k{1}\", new R(1));"),
        expected("disp 1\n"));
}
