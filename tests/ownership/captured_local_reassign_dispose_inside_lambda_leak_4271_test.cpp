// Ownership / codegen — a local DECLARED OUTSIDE a lambda and reassigned
// + `.Dispose()`d INSIDE the lambda body leaks the freshly-reassigned
// owned value. Issue #4271.
//
// SPEC — settled, not underspecified. §27 "Closures" / §28.3 "Local
// variables, ownership, and borrows" / §28.6 "Who may call `Dispose()`"
// (v0.298). §28.6 requires the explicit `.Dispose()` to RECLAIM the
// heap block whose ownership the receiver holds at that program point
// — §28.3's K1 row declares a `var y := x;` over an Owned-tracked
// outer `x` as Borrowed (the local's static ownership classification),
// but the per-call reclaim-eligibility lives in the OWNERSHIP CHECKER'S
// OWN dataflow, which correctly re-classifies `y` Owned at
// `y := new Res(9);` and therefore demands `.Dispose()` be accepted,
// and §28.6's reclaim object at that call is the heap block `y` holds
// — a freshly-owned `new Res(9)`.
//
// WHY IT WAS MISSED. The lambda-body pre-pass
// `applyUsingVarBorrowPinInLambdas` (Ownership.cpp ~9888) wipes
// `states_` to a fresh empty map before each lambda-body walk — so
// the bookkeeping arms reading it find no entry for the captured
// local `y`. (1) `applyUsingVarBorrowPinInLambdaStmt`'s
// `AssignmentStmt` arm's `for (auto& [sym, st] : states_) if
// (sym->name != tid->name) continue;` finds no entry to update (no
// producer-state adoption, no `disposeAliasSource` clear). (2)
// `markExplicitDisposeReclaimIfReassignedBorrow`'s `lookupState(name)`
// finds no entry, so it does NOT stamp
// `disposeReclaimsReassignedBorrow` on the `.Dispose()` receiver.
// Codegen's `unwindOwnedLocalClass(ld)` (LlvmBackend_Calls2.cpp)
// classifies PURELY from `ld`'s DECLARATION initializer form —
// `var y := x;` is a bare-identifier borrow, none of the
// new/call/move/bind/conditional-meet forms it checks — so it
// returns null FOREVER for `y`, even at the explicit `.Dispose()`
// where the ownership checker's own dataflow classifies `y` Owned.
// The explicit dispose therefore only DISPATCHES the destructor
// (LlvmBackend_Disposal.cpp's `emitDynamicDispose`) and never
// RECLAIMS the heap block — a leak, not a crash, exactly per the
// issue's report.
//
// MEASURED PRE-FIX (this lane, base 96828993, bezelc built clean,
// both repros run under `--sanitize=address`,
// `ASAN_OPTIONS=detect_leaks=1`):
//
//   var x := new Res(5); var y := x;
//   var f := lambda(): int => do
//     y := new Res(9); y.Dispose(); return 0;
//   end;
//   f(); x.Dispose();
//     -> exit=0, "Direct leak of 16 byte(s) in 1 object(s)" (1x `Res(9)`,
//        the reassigned-then-disposed value)
//     -> exit=0, same leak at the inner `y.Dispose()` site
//        (the outer `x.Dispose()` correctly reclaims `x`'s `Res(5)`)
//
// THE FIX — `seedCapturedOuterLocals` (Ownership.cpp ~9757) walks
// every identifier reachable from the lambda body, identifies
// captured LocalSymbols (decl outside the body Stmts set), and
// derives the captured local's declaration-time `LocalOwnership`
// directly from its `LocalDecl` AST via `seedCapturedLocalFromDecl`
// (Ownership.cpp ~9866), inserting it into `states_` BEFORE the
// body walk. This seeds the `Borrowed + disposeAliasSource = x`
// row `handleLocalDecl` (Ownership.cpp ~5683-5985) would have
// produced for `var y := x;` at method scope. The AssignmentStmt
// arm then finds the entry and adopts the Owned producer state from
// `y := new Res(9);`; `markExplicitDisposeReclaimIfReassignedBorrow`
// finds the entry and stamps `disposeReclaimsReassignedBorrow` on
// the receiver; codegen reclaims. Mirrors the same pre-pass-walk
// shape `handleLocalDecl` performs at method scope.
//
// per §27, §28.3, §28.6, v0.298, #4271.
//
// SINCE v0.365 (#10753, §28.3 *Captured owned bindings*) a closure may not
// store an owned value in any captured local, so every program of this file is
// REJECTED at `y := new Res(9)` and each row asserts that diagnostic. The
// notes above describe the accepted form these programs had before.

#include <string>

#include "support/aot_support.hpp"  // runAot — the AOT oracle
#include "support/aot_result_asserts.hpp"  // diagnosticMessageContains
#include "support/ownership_support.hpp"
#include "test_harness.hpp"

using bezel::test::hasErrorMessage;
using bezel::test::JitResult;
using bezel::test::OwnershipResult;
using bezel::test::parseAndCheckOwnership;
using bezel::test::runAot;

namespace {

const char* kPrelude =
    "module M; "
    "class Res "
    "  public tag: int; "
    "  public constructor(t: int) this.tag := t; end constructor; "
    "  destructor end destructor; "
    "end Res; "
    "class C "
    "  public static method Main(): int ";

const char* kEpilogue =
    "  end Main; "
    "end C; ";

std::string wrap(const std::string& body) {
    return std::string(kPrelude) + body + kEpilogue;
}

// The same class with a counting destructor.
const char* kCountingPrelude =
    "module M; "
    "class Counter "
    "  public static Dropped: int := 0; "
    "end Counter; "
    "class Res "
    "  public tag: int; "
    "  public constructor(t: int) this.tag := t; end constructor; "
    "  destructor Counter.Dropped := Counter.Dropped + 1; end destructor; "
    "end Res; "
    "class C "
    "  public static method Main(): int ";

std::string wrapCounting(const std::string& body) {
    return std::string(kCountingPrelude) + body + kEpilogue;
}

const char* const kStoreRejected =
    "cannot store an owned value in captured `y` inside a closure";

void expectStoreRejected(const JitResult& r) {
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, kStoreRejected));
}

}  // namespace

// ============================================================================
// A. The issue's outer-scope-capture shape.
// ============================================================================

BEZEL_TEST(captured_local_reassign_dispose_inside_lambda_leak_4271,
           outer_captured_owned_store_then_dispose_is_rejected_spec_28_3) {
    JitResult jr = runAot(wrap(
        "var x := new Res(5); "
        "var y := x; "
        "var f := lambda(): int => do "
        "  y := new Res(9); "
        "  y.Dispose(); "
        "  return 0; "
        "end; "
        "var i := 0; "
        "var acc := 0; "
        "while i < 200 do "
        "  acc := acc + f(); "
        "  i := i + 1; "
        "end; "
        "x.Dispose(); "
        "return acc;"));
    expectStoreRejected(jr);
}

// ============================================================================
// B. The ownership pass itself reports the store.
// ============================================================================

BEZEL_TEST(captured_local_reassign_dispose_inside_lambda_leak_4271,
           ownership_check_rejects_the_store_spec_28_3) {
    OwnershipResult r = parseAndCheckOwnership(wrap(
        "var x := new Res(5); "
        "var y := x; "
        "var f := lambda(): int => do "
        "  y := new Res(9); "
        "  y.Dispose(); "
        "  return 0; "
        "end; "
        "return f();"));
    BEZEL_EXPECT_TRUE(hasErrorMessage(r, kStoreRejected));
}

// ============================================================================
// C. NESTED LAMBDA. `y` is a local of the outer lambda, captured by the inner.
// ============================================================================

BEZEL_TEST(captured_local_reassign_dispose_inside_lambda_leak_4271,
           nested_lambda_captured_owned_store_is_rejected_spec_28_3) {
    JitResult jr = runAot(wrap(
        "var outer := lambda(): int => do "
        "  var x := new Res(5); "
        "  var y := x; "
        "  var inner := lambda(): int => do "
        "    y := new Res(9); "
        "    y.Dispose(); "
        "    return 0; "
        "  end; "
        "  var i := 0; "
        "  while i < 200 do "
        "    i := i + 1; "
        "  end; "
        "  inner(); "
        "  x.Dispose(); "
        "  return 0; "
        "end; "
        "return outer();"));
    expectStoreRejected(jr);
}

// ============================================================================
// D. The one-shot form over a counting destructor.
// ============================================================================

BEZEL_TEST(captured_local_reassign_dispose_inside_lambda_leak_4271,
           one_shot_captured_owned_store_is_rejected_spec_28_3) {
    JitResult jr = runAot(wrapCounting(
        "var x := new Res(5); "
        "var y := x; "
        "var f := lambda(): int => do "
        "  y := new Res(9); "
        "  y.Dispose(); "
        "  return 0; "
        "end; "
        "f(); "
        "x.Dispose(); "
        "return Counter.Dropped;"));
    expectStoreRejected(jr);
}
