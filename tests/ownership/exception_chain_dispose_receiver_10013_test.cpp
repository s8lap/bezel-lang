// Regression tests for issue #10013 — a `Dispose()` through the §31.4 BUILT-IN
// exception surface's CHAIN property (`CauseChain` / `SupersededChain`) was
// ACCEPTED, and the disposal freed the exception's OWN snapshot; the
// exception's terminal reclaim then read it freed.
//
// ── THE DEFECT ─────────────────────────────────────────────────────────────
//
// language spec §31.4 "Standard exception types" (v0.363) declares the two
// chain properties as `readonly` PROPERTIES of the built-in `Exception`:
//
//   public readonly property CauseChain: Array<ExceptionInfo>;
//   public readonly property SupersededChain: Array<ExceptionInfo>;
//
// §28.3 "Producers" (v0.363) makes a property read a BORROW whose source is
// the receiver ("Property access `obj.P` (instance getter) | Borrowed (source:
// `obj`)"), and §28.6 "Who may call Dispose()" (v0.363) rejects a disposal
// through a borrow receiver — the borrow-receiver list names "a getter or
// other non-`owned` call result". The compiler honours that for a USER
// property: `h.GetD.Dispose()` is refused with
//
//   cannot call `Dispose()` on a getter result (§28.6 "Who may call
//   Dispose()", §28.3 *Producers*) — a property or indexer getter is a
//   borrow-producing position, so its result is a borrow of the receiver and
//   the caller does not own it; the object that owns the value disposes it
//
// (the pin: tests/ownership/getter_result_dispose_receiver_7142_test.cpp).
//
// The BUILT-IN surface's chain properties carry NO `PropertySymbol` — sema
// types them (`ExprTC::excCauseChainTypeRef`) and stops — so the shared
// borrow predicate (`MethodOwnership::propertyReadIsRecognizedBorrow`) never
// saw them, and the SAME disposal was ACCEPTED. MEASURED on the base
// (r30-c1 @ 5307db98c, `bezelc --sanitize=address`), the issue's own repro
// compiled clean, printed `disposed`, and then died:
//
//   disposed
//   AddressSanitizer:DEADLYSIGNAL
//   ==971165==ERROR: AddressSanitizer: SEGV on unknown address //000000000022
//       #0 ... in bz_string_release src/runtime/bezel_runtime_refcounting.cpp:148
//       #1 ... in bz_exc_reclaim_causechain src/runtime/bezel_runtime_itable.cpp:528
//       #2 ... in main
//
// The chain read hands out the exception's OWN array with NO retain
// (`bz_exc_causechain_borrow` / `bz_exc_superseded_borrow`), and the terminal
// reclaim (`bz_exc_reclaim_causechain`) is what frees it — so the disposal
// freed a snapshot the exception still had to release, and the reclaim read
// the freed header (`arr->count`, `arr->data`).
//
// ── THE FIX ────────────────────────────────────────────────────────────────
//
// The §31.4 built-in surface's chain properties are now recognized as the
// borrow-producing property reads they are, by the ONE predicate §28.6's
// dispose-receiver rule and §28.10's `using var` borrow-pin already share
// (`propertyReadIsRecognizedBorrow`). The disposal is therefore refused with
// the SAME §28.6 sentence the user-property twin draws — the two rows below.
//
// The runtime leg of the same defect — the `using var` ADOPTION spelling,
// which released the borrowed chain at scope end — is pinned by
// tests/codegen/exception_chain_borrow_10013_test.cpp.
//
// ── THE ROWS ───────────────────────────────────────────────────────────────
//
// Row 1: the issue's literal repro (`e.CauseChain.Dispose()`) is rejected.
// Row 2: the sibling (`e.SupersededChain.Dispose()`) is rejected too — the
//         empty chain has nothing to free today, so the shape is the SAME
//         missing rejection the issue names.
//
// Both rows are RED on the base: the base accepts both spellings with no
// diagnostic at all.

#include <string>
#include <string_view>

#include "support/ownership_support.hpp"
#include "test_harness.hpp"

using bezel::test::hasErrorMessage;
using bezel::test::parseAndCheckOwnership;

namespace {

// The §28.6 getter-result receiver diagnostic — a stable, rule-specific
// fragment (the same shape the other §28.6 receiver rules use).
constexpr char kGetterResultDispose[] =
    "cannot call `Dispose()` on a getter result";

// The program under test: a cause-carrying exception (the defect is only
// visible where the chain is NON-empty — §31.4: the chain is "empty when no
// cause") and the disposal through the chain property.
std::string program(const std::string& member) {
    return std::string("module M; "
        "public class Program "
        "  public static method Main(): int "
        "    using var root := new Exception(\"root\"); "
        "    using var wrap := new Exception(\"wrap\", root); "
        "    wrap.") + member + ".Dispose(); "
        "    return 0; "
        "  end Main; "
        "end Program;";
}

// The same disposal, read from INSIDE a user subclass of the built-in
// exception — the two spellings §31.4's surface has there: the explicit
// `this.CauseChain` and the BARE `CauseChain` (the implicit-`this` form, which
// sema resolves as the inherited surface member, #625/#2971).
std::string subclassProgram(const std::string& read) {
    return std::string("module M; "
        "public class MyEx: Exception "
        "  public constructor(m: string) base(m); end constructor; "
        "  public method Release(): int "
        "    ") + read + ".Dispose(); "
        "    return 0; "
        "  end Release; "
        "end MyEx; "
        "public class Program "
        "  public static method Main(): int "
        "    using var e := new MyEx(\"y\"); "
        "    return e.Release(); "
        "  end Main; "
        "end Program;";
}

}  // namespace

// The issue's literal repro: `wrap.CauseChain.Dispose();` is a disposal
// through a §28.3 borrow-producing property read, so §28.6 refuses it.
//
// On the base: ACCEPTED with no diagnostic (the program compiled clean,
// printed `disposed`, and then died in the exception's terminal reclaim).
BEZEL_TEST(exception_chain_dispose_receiver_10013,
           causechain_dispose_through_the_builtin_surface_is_rejected_28_6) {
    auto r = parseAndCheckOwnership(program("CauseChain"));
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorMessage(r, kGetterResultDispose));
    // §28.6's own §-citation is in the message, so the rule that fired is
    // the receiver rule and not an unrelated diagnostic.
    BEZEL_EXPECT_TRUE(hasErrorMessage(r, "§28.6"));
}

// The sibling: `SupersededChain` is the other §31.4 chain property
// (#3261), declared on `Exception` itself and read through the same runtime
// reader (`bz_exc_superseded_borrow`). The empty chain has nothing to free
// today, so the shape is the SAME missing §28.6 rejection the issue names.
//
// On the base: ACCEPTED with no diagnostic.
BEZEL_TEST(exception_chain_dispose_receiver_10013,
           supersededchain_dispose_through_the_builtin_surface_is_rejected_28_6) {
    auto r = parseAndCheckOwnership(program("SupersededChain"));
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorMessage(r, kGetterResultDispose));
    BEZEL_EXPECT_TRUE(hasErrorMessage(r, "§28.6"));
}

// The SAME surface member, read from INSIDE a user subclass of the built-in
// exception through the explicit `this.` spelling — the receiver is the
// object, and the chain is the object's own snapshot, exactly as the
// out-of-class spelling reads it.
//
// On the base: ACCEPTED with no diagnostic.
BEZEL_TEST(exception_chain_dispose_receiver_10013,
           this_qualified_causechain_dispose_is_rejected_28_6) {
    auto r = parseAndCheckOwnership(subclassProgram("this.CauseChain"));
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorMessage(r, kGetterResultDispose));
    BEZEL_EXPECT_TRUE(hasErrorMessage(r, "§28.6"));
}

// The BARE spelling — `CauseChain` inside a subclass body, which sema
// resolves as the inherited §31.4 surface member (#625/#2971). The same
// borrow, the same rejection.
//
// On the base: ACCEPTED with no diagnostic.
BEZEL_TEST(exception_chain_dispose_receiver_10013,
           bare_causechain_dispose_is_rejected_28_6) {
    auto r = parseAndCheckOwnership(subclassProgram("CauseChain"));
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorMessage(r, kGetterResultDispose));
    BEZEL_EXPECT_TRUE(hasErrorMessage(r, "§28.6"));
}
