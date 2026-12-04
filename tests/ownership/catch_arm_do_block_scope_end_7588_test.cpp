// Regression pin for issue #7588 — the ownership CONSEQUENCE of the parser
// defect the issue names: a catch arm's `do … end` block was left with
// `span.end == 0`, so the §28.14 freeze was SILENTLY OFF for every `using
// var` declared inside such a block.
//
// THE DEFECT. `src/parser/Parser_Stmts.cpp`'s catch-arm ArmBody dispatch
// builds the arm's `do … end` block inline (`ast::DoEndBlock` — the arm-body
// form has no trailing `;`, so it cannot go through `parseStatement()`), and
// stamped only `span.begin`; `span.end` stayed 0.
//
// THE CONSEQUENCE. §28.14 (v0.273) freezes a captured source until the
// bounding `using var`'s scope exits, and the freeze's upper bound is the
// ENCLOSING BLOCK's `span.end` — pushed by the ownership pre-scan onto
// `scopedBlockEndStack_` (`src/ownership/Ownership_Checks.cpp`). For a catch
// arm's `do … end` block that bound was 0, and the freeze's test is
//
//     loc.offset >= fr.scopeEndLoc.offset
//
// which EVERY offset satisfies — so the freeze never fired and a captured
// source could be moved out from under the callback while the bounding
// `using var` was still in scope. The plain `do … end` STATEMENT has a real
// `span.end` (from `stampSpan` in `parseStatement`), so the SAME shape in a
// plain block IS frozen.
//
// The FIX is in the parser (one line: stamp the inline block's `span.end`);
// this row pins the ownership-side consequence of that span, so a "fix" that
// stamped the span but never reached the consumer would leave this row RED.
//
// Spec citations (v0.361):
//   §28.14 (v0.273) — "Until `L`'s scope exits, the captured local sources
//     are frozen … after `L`'s scope exits the sources are unfrozen"; the
//     freeze's interval is [the admission site, L's block's end).
//   §A.7 / §31.2.2 — a catch arm's body uses the same shape as a `case` arm
//     body; the `do … end` form is one of the three ArmBody forms.
//
// The ADMITTING TWIN of this row — the same shape with the mutation AFTER
// the catch arm's `do … end` block closes (the freeze is lifted at the
// block's end) — is green on the base as well as on the fix, so it is not a
// gtest row: it is in the lane's `corpus-candidates/` directory with the
// spec sentence that decides it.

#include <string>

#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "support/aot_support.hpp"          // runAot — the real AOT path
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::diagnosticMessageContains;
using bezel::test::runAot;

namespace {

// The fixture: `Res` (the captured source), `Runner` (the `scoped`
// parameter that freezes the source), `Prog.Sink` (the freeze ACTION — a
// move). Same shape as `scoped_freeze_3320_test.cpp` /
// `scoped_freeze_3337_test.cpp`.
std::string prog(const std::string& body) {
    return std::string(
        "module M; "
        "class Res "
        "  public method Ping() end Ping; "
        "  destructor end; "
        "end Res; "
        "class Runner "
        "  private scoped _cb: (() -> ())?; "
        "  public constructor(scoped cb: () -> ()) _cb := cb; end; "
        "  destructor end; "
        "end Runner; "
        "class Prog "
        "  public static method Sink(owned x: Res) x.Dispose(); end Sink; "
        "  public static method Main(): int ") + body +
        "  end Main; "
        "end Prog;";
}

}  // namespace

// The freeze must fire for a catch arm's `do … end` block.
//
// PRE-FIX (base `r30-c1`): the program COMPILES — the freeze's upper bound
// is 0, so `loc.offset >= 0` always short-circuits the check — and the row
// fails on `r.ran` / `hasErrors()`.
//
// POST-FIX: the ownership pass rejects the program with the §28.14 freeze
// diagnostic, exactly as the plain `do … end` twin already did.
// // per §28.14 (v0.273)
BEZEL_TEST(ownership_catch_arm_do_block_scope_end_7588,
           captured_source_frozen_inside_catch_arm_do_block) {
    const JitResult r = runAot(prog(
        "    var res := new Res(); "
        "    try "
        "      throw new ArgumentException(\"boom\"); "
        "    catch ArgumentException "
        "      => do "
        "           using var run := new Runner(lambda() => res.Ping()); "
        "           Prog.Sink(move res); "
        "         end "
        "    end try; "
        "    return 0; "));
    // REJECTED by the ownership pass (a front-end reject, so `ran` is false
    // and the diagnostics carry the compiler's own output).
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    // The §28.14 freeze diagnostic, naming the captured source and the
    // bounding local.
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "cannot move from `res`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "frozen"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "§28.14"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "bounded by `run`"));
}
