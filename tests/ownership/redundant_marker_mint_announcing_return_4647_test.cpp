// #4647 — K3.13's return-position redundant-move check was gated only on the
// explicit `owned` keyword (returnOwned_), missing the mint-announcing half
// of K3.2. Per K3.2, a return under an *unmarked* mint-announcing return
// type is also marker-free: `OwningTask<T>` always announces ownership
// transfer at the return position, and `Task<T>` in a non-async body does
// the same.
//
// Spec Appendix F.1 (the ownership kernel) K3.2, the consume table
// (v0.376): "`return` under an `owned` return type, or under an unmarked
// mint-announcing return type — `Task`-family in a non-`async` body,
// iterable-family in a non-iterator body ... | none — the declared return
// type announces (marker-free) | moved-from | frozen (K5.1) | ...". And
// K3.13's marker economy: the marker is admitted only at the marker-required
// consuming positions; writing it at a marker-free position is the
// redundant-marker error. §38.1 (v0.376) lists the marker-free positions
// and the spelling errors that follow, one of which is "the marker at a
// marker-free position — `return move x;` under an `owned` return"; §36.5
// (v0.376) is the announcement table the mint-announcing type comes from.
//
// Fail-without: with the guard narrowed to returnOwned_ only,
// `return move t;` compiles clean through an OwningTask<T> return in a
// non-async body — the fix fires only when returnOwned_ OR when the
// mint-announcing condition is added to the guard.
//
// EVERY PROGRAM BELOW IS TYPE-VALID, and that is the point of this
// revision. The first version of this file wrote `var x := new Res();
// return x;` under a declared `OwningTask<Res>` return type; in a NON-`async`
// body the declared return type is the type the method returns, and §5.1
// (v0.370) closes the implicit reference conversions — a user class reaches
// a compiler-known built-in class only through its ancestor chain, so
// `Res` is not a base of `OwningTask` — and that program was never a
// program about the rule under test. Since #11193 (v0.376) it is REFUSED,
// so the accept row was red for a reason that has nothing to do with K3.2,
// while the reject row was green with a second, unrelated error beside the
// one it asserts. Here the local IS a task: it is minted by an async call
// (§36.4, v0.376 — every call whose declared return type is in the `Task`
// family mints a caller-owned task), so the return operand's type IS the
// declared return type, and the redundant marker is the ONLY error the
// reject rows can produce.

#include "support/ownership_support.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::OwnershipResult;
using bezel::test::parseAndCheckOwnership;

namespace {

// True iff some error diagnostic's message contains `needle`.
bool errorSays(const OwnershipResult& r, std::string_view needle) {
    for (const auto& d : r.diagnostics.diagnostics()) {
        if (d.severity != bezel::Severity::Error) continue;
        if (d.message.find(needle) != std::string::npos) return true;
    }
    return false;
}

// The number of ERROR diagnostics. A reject row that asserts BOTH the
// redundant-marker text AND this count proves the program is otherwise
// well-typed: the marker is the only error, not one of two.
int errorCount(const OwnershipResult& r) {
    int n = 0;
    for (const auto& d : r.diagnostics.diagnostics()) {
        if (d.severity == bezel::Severity::Error) ++n;
    }
    return n;
}

// ---------------------------------------------------------------------------
// REJECT: `return move t;` through an OwningTask<T> return in a non-async
// body is the redundant marker — the OwningTask<T> already announces the
// transfer (K3.2 / K3.13).
//
// `t` is a task: `C.Produce()` is an async method whose declared return
// type is `OwningTask<Res>`, so the call mints a caller-owned task
// (§36.4, v0.376) and `t`'s type IS the declared return type. The program
// is therefore type-valid, and the redundant marker is the ONLY error it
// can produce — which the row asserts by count, so it cannot pass on an
// unrelated diagnostic.
// ---------------------------------------------------------------------------
BEZEL_TEST(redundant_marker_mint_announcing_return_4647,
           return_move_through_owning_task_rejected_spec_28_3_K3_2) {
    auto r = parseAndCheckOwnership(
        "module M; class Res end Res; class C "
        "  public static async method Produce(): OwningTask<Res> "
        "    var x := new Res(); "
        "    return x; "
        "  end Produce; "
        "  public static method Make(): OwningTask<Res> "
        "    var t := C.Produce(); "
        "    return move t; "
        "  end Make; "
        "end C;");
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(errorSays(
        r, "the `move` marker is redundant on a `return` operand"));
    BEZEL_EXPECT_EQ(errorCount(r), 1);
}

// ---------------------------------------------------------------------------
// ACCEPT control: `return t;` (unmarked) through an OwningTask<T> return in
// a non-async body compiles clean — the declaration is the announcement.
//
// Same program as the reject row above, one word apart: the local is a
// task (minted by the async call), so the return operand's type is the
// declared return type and the position is K3.2's marker-free consume.
// ---------------------------------------------------------------------------
BEZEL_TEST(redundant_marker_mint_announcing_return_4647,
           return_unmarked_through_owning_task_accepted_spec_28_3_K3_2) {
    auto r = parseAndCheckOwnership(
        "module M; class Res end Res; class C "
        "  public static async method Produce(): OwningTask<Res> "
        "    var x := new Res(); "
        "    return x; "
        "  end Produce; "
        "  public static method Make(): OwningTask<Res> "
        "    var t := C.Produce(); "
        "    return t; "
        "  end Make; "
        "end C;");
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
}

// ---------------------------------------------------------------------------
// ACCEPT: an `async` method returning OwningTask<T> is EXEMPT from the
// redundant-marker check as the compiler stands. In an async body the
// declared `OwningTask<T>` names the RESULT type (§30.5, v0.376), so
// `return move x;` there is the task's result — the frame owns it
// (§30.1, v0.376) and the caller's bare return position is not the
// position K3.2's row speaks of. The `!isAsync_` guard is therefore what
// the compiler does today.
//
// DIVERGENCE, reported as issue material and not settled here: §30.5
// (v0.376) reads "the announcing `return` type may be one that wraps
// `owned T` (such as `OwningTask<T>` — in whose `async` body `return c;`
// of a named owned binding is K3.2's marker-free consume, and `return move
// c;` the redundant marker of §38.1)", and K3.2's row lists the async
// body's result operand among the marker-free positions. On that reading
// this row's program is REFUSED and the row flips. This lane is tests-only
// and does not change the compiler's verdict; the row keeps pinning what
// the compiler does, and the gap is filed for the coordinator.
// ---------------------------------------------------------------------------
BEZEL_TEST(redundant_marker_mint_announcing_return_4647,
           async_return_move_through_owning_task_accepted_spec_28_3_K3_2) {
    auto r = parseAndCheckOwnership(
        "module M; class Res end Res; class C "
        "  public static async method Make(): OwningTask<Res> "
        "    var x := new Res(); "
        "    return move x; "
        "  end Make; "
        "end C;");
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
}

// ---------------------------------------------------------------------------
// REJECT control: `return move x;` through a plain `owned` return (explicit
// keyword) is also the redundant marker — already covered by returnOwned_,
// included here as the spec K3.2 control row. The program is type-valid
// (`Res` to `owned Res`), so the marker is the only error.
// ---------------------------------------------------------------------------
BEZEL_TEST(redundant_marker_mint_announcing_return_4647,
           return_move_through_owned_return_rejected_spec_28_3_K3_2) {
    auto r = parseAndCheckOwnership(
        "module M; class Res end Res; class C "
        "  public static method Make(): owned Res "
        "    var x := new Res(); "
        "    return move x; "
        "  end Make; "
        "end C;");
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(errorSays(
        r, "the `move` marker is redundant on a `return` operand"));
    BEZEL_EXPECT_EQ(errorCount(r), 1);
}

}  // namespace
