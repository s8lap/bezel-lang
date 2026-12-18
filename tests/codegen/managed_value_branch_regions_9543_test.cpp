// #9543 design note step P0.1 (§28.9, v0.362; §19.4, v0.362): the regions of
// the forward-at-most-once check over a TEST CHAIN nest.
//
// THE RULE. Design note 2.4, invariant 4: a cleanup is forwarded at most once,
// checked at emission time, and `CleanupBranchScope` merges the state over a
// conditionally evaluated region whose arms are exclusive paths. In an
// `if` / `elif` chain and in a `case` the exclusive paths are the BODIES
// only. A condition, or an arm's test (pattern, binding, `when` guard), runs
// on every path into its own body and into every later arm: §19.4 (v0.362),
// "Arms are evaluated in textual order. The first arm whose pattern matches
// *and* whose guard is true is selected", so a declined arm's test has run
// before the next arm is tried. A forward made by a test is therefore still in
// force in its own body and in every later test and body.
//
// THE DEFECT PINNED. P0.1 as first written opened ONE flat region around the
// chain and moved to the next arm at the start of every body (lowerIf,
// lowerCaseStmt, lowerCaseExpr). That made test k a SIBLING of body k and of
// every later arm: a cleanup forwarded by test k was Active again in body k,
// so a second forward there (two consumers of one +1, a double release at run
// time) passed the check silently. `CleanupLedger::TestChain` nests the
// regions instead: `afterTest()` opens a region {body k | the rest},
// `afterBody()` moves to its second arm.
//
// The lowering emits no such double forward today (no program reaches one),
// so the rows drive the ledger directly, in the order lowerIf and
// lowerCaseStmt call it. The three RED rows fail with the flat region
// restored (`afterTest()` and `afterBody()` both a `nextArm()` of one region
// opened with the chain): each second forward is then accepted. The control
// row (bodies stay siblings, and the chain merges) is red under the opposite
// wrong fix, a chain that never resets a forward between arms, and under a
// chain that does not merge at its close.

#include "codegen/LlvmBackend_ManagedValue.hpp"
#include "test_harness.hpp"

using bezel::codegen::CleanupLedger;

// `if c1 then B1 end`: c1 forwards x, then B1 forwards x again.
BEZEL_TEST(codegen_managed_value_branch_regions_9543,
           IfConditionForwardStaysForwardedInItsOwnBody) {
    CleanupLedger l;
    const auto x = l.push();
    CleanupLedger::TestChain chain(l);
    chain.afterBody();                  // top of the chain: nothing open yet
    BEZEL_EXPECT_TRUE(l.forward(x));    // condition 1
    chain.afterTest();
    BEZEL_EXPECT_FALSE(l.forward(x));   // body 1: a second forward
}

// `if c1 then B1 elif c2 then B2 else B3 end`: c2 forwards x, then B2 and the
// else each forward it again; after the chain x stays forwarded.
BEZEL_TEST(codegen_managed_value_branch_regions_9543,
           ElifConditionForwardStaysForwardedInItsBodyAndTheElse) {
    CleanupLedger l;
    const auto x = l.push();
    {
        CleanupLedger::TestChain chain(l);
        chain.afterBody();
        chain.afterTest();              // c1 forwards nothing
        chain.afterBody();              // B1 forwards nothing
        BEZEL_EXPECT_TRUE(l.forward(x));    // c2
        chain.afterTest();
        BEZEL_EXPECT_FALSE(l.forward(x));   // B2
        chain.afterBody();
        BEZEL_EXPECT_FALSE(l.forward(x));   // else
        chain.close();
    }
    BEZEL_EXPECT_FALSE(l.active(x));
}

// `case v of P1 when g1 => A1 | P2 => A2 end`: the declined arm 1's guard
// forwards x, then arm 2's body forwards it again.
BEZEL_TEST(codegen_managed_value_branch_regions_9543,
           DeclinedArmGuardForwardStaysForwardedInEveryLaterArm) {
    CleanupLedger l;
    const auto x = l.push();
    CleanupLedger::TestChain chain(l);
    chain.afterBody();
    BEZEL_EXPECT_TRUE(l.forward(x));    // arm 1's guard
    chain.afterTest();                  // arm 1's body forwards nothing
    chain.afterBody();                  // arm 2's test forwards nothing
    chain.afterTest();
    BEZEL_EXPECT_FALSE(l.forward(x));   // arm 2's body
}

// Control: two bodies are exclusive, so B1's forward does not reach c2; after
// the chain a forward on any path is a forward.
BEZEL_TEST(codegen_managed_value_branch_regions_9543,
           BodiesStaySiblingsAndTheChainMergesAtItsClose) {
    CleanupLedger l;
    const auto x = l.push();
    {
        CleanupLedger::TestChain chain(l);
        chain.afterBody();
        chain.afterTest();              // c1 forwards nothing
        BEZEL_EXPECT_TRUE(l.forward(x));    // B1
        chain.afterBody();
        BEZEL_EXPECT_TRUE(l.forward(x));    // c2: B1 did not run on this path
        chain.afterTest();
        chain.afterBody();              // B2 and the else forward nothing
        chain.close();
    }
    BEZEL_EXPECT_FALSE(l.active(x));
    BEZEL_EXPECT_FALSE(l.forward(x));
}
