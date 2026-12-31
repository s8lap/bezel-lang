#pragma once

// Ownership-state lattice per §28.3.
//
// Each owned-class-typed local lives in one of these states at every
// program point. The lattice is intentionally NON-COMPLETE — the
// branch-join operation rejects mismatched merges instead of widening
// to the weaker state, because silently demoting Owned → Borrowed at
// a join would leak the resource on the owned-branch path.
//
// Spec authority: §28.3 "Local variables, ownership, and borrows" (the
// "branch joins" subsection that documents the asymmetric merge rule).
//
// Slice O0 introduces the data structures only; later O-slices add the
// dataflow walk, producer table, discharge analysis, branch joins,
// move semantics, and exception-path discharge.

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

#include "ast/Node.hpp"
#include "sema/Symbol.hpp"

namespace bezel::ownership {

enum class OwnershipState {
    Uninitialized,   // var x: T;  not yet assigned
    Owned,           // discharge obligation lives here
    Borrowed,        // borrow source attached
    MovedFrom,       // post-move on an owned slot; must be re-assigned
    Disposed,        // post explicit .Dispose(); the local is dead
    PolyNull,        // §28.3: `var x: T? := null;` until first non-null assign
    Poisoned,        // a prior error referenced this local; suppress cascades
};

// What §36.4's producers table says of an expression's value.
// `MethodOwnership::producerState` answers Borrowed for every form it does not
// know; a rule that acts on a borrow asks `valueOwnership`, which says so.
enum class ValueOwnership {
    Owned,
    Borrowed,
    PartlyBorrowed,  // a join with a borrowed arm and one that is not
    Unknown,         // no row was recognized: no ground to act on
};

// Where a borrowed value's source is, expressed structurally enough to
// answer "is the borrow's lifetime <= the source's lifetime?". For slice
// O0 we just hold the source Symbol*; sema's ScopeId on that symbol is
// the lifetime extent (a borrow with a larger holder-scope than its
// source's scope is illegal).
struct BorrowSource {
    sema::Symbol* sym = nullptr;
};

struct LocalOwnership {
    OwnershipState state = OwnershipState::Uninitialized;
    // The state is PolyNull because `null` was stored into a local in an owned
    // state, or because a test found an owned local `null`. That leaves it
    // "owned-currently-null" (§36.4, the `null` row), not free to adopt.
    bool ownedNull = false;
    // Whether the state match takes the local for an owned-state one (§36.3,
    // items 1 to 3).
    bool isOwnedState() const {
        return state == OwnershipState::Owned ||
               state == OwnershipState::MovedFrom ||
               state == OwnershipState::Disposed ||
               (state == OwnershipState::PolyNull && ownedNull);
    }
    // Populated when state == Borrowed.
    std::optional<BorrowSource> source;
    // The other bindings the value can borrow from (K7.2): the arms of a join
    // that `source` does not name, or the source on another path to here. For a
    // `using var` that pins a borrow, all of them, with `source` empty (§37.4).
    std::vector<sema::Symbol*> otherSources;
    bool borrowsFrom(const sema::Symbol* sym) const {
        return (source && source->sym == sym) ||
               std::find(otherSources.begin(), otherSources.end(), sym) !=
                   otherSources.end();
    }
    void addSource(sema::Symbol* sym) {
        if (sym && !borrowsFrom(sym)) otherSources.push_back(sym);
        std::erase(untilRaised, sym);
    }
    // Those of `otherSources` that the value has only if an assignment between names
    // raised, which K5.5 lets any statement of a `try` do.
    std::vector<sema::Symbol*> untilRaised;
    void addSourceUntilRaised(sema::Symbol* sym) {
        if (!sym || borrowsFrom(sym)) return;
        otherSources.push_back(sym);
        untilRaised.push_back(sym);
    }
    bool borrowsUntilRaised(const sema::Symbol* sym) const {
        return std::find(untilRaised.begin(), untilRaised.end(), sym) != untilRaised.end();
    }
    // The bindings that the elements stored in a collection borrow from (§41.1,
    // *Storing a borrow*). The collection is a transit point and no source, so
    // they bound only where the collection itself goes.
    std::vector<sema::Symbol*> storedSources;
    void addStoredSource(sema::Symbol* sym) {
        if (sym && std::find(storedSources.begin(), storedSources.end(), sym) ==
                       storedSources.end())
            storedSources.push_back(sym);
    }
    void clearSources() {
        source.reset();
        otherSources.clear();
        untilRaised.clear();
    }
    // fix #4236 / §28.3 "Ownership state of locals", §28.6 "Who may call
    // Dispose()" (v0.298): a DEDICATED, narrower sibling of `source` above,
    // consumed ONLY by checkDisposeReceiverOwnership. Populated at THREE
    // sites, all in Ownership.cpp, all applying the same narrow bare-
    // IDENTIFIER-of-a-still-Owned-tracked-local test: `handleLocalDecl` (a
    // plain, non-`using`, non-`owned`-marked local declaration), the
    // LocalConstDecl arm (a `const`, fix #4236 send-back — §21.1/#3687
    // already established a `const` is tracked exactly as a plain unmarked
    // `var` alias for `source`; this is that statement for
    // `disposeAliasSource`), and `handleAssignment`, which RE-DERIVES
    // (set-or-cleared) it on every plain reassignment of the local so a
    // rebind away from an alias (`b := a; b := c;`) does not leave a stale
    // alias-source and a rebind onto one is newly recognized — it is NOT
    // immune to later state changes, it is recomputed alongside `source` at
    // every one of them. `joinInto` (Ownership_Checks.cpp, fix #4236
    // send-back) additionally OR-merges it across a branch join that
    // converges to the same state, so which arm is listed first cannot
    // change whether a post-join alias is recognized.
    //
    // fix #7091 (§28.3 "Ownership state of locals" / §28.6 "Who may call
    // Dispose()", v0.340): the field records the ROOT of the alias chain,
    // not the direct source, when the source is itself an alias. A ONE-hop
    // alias (`var b := a;`) records `a` — unchanged. A TWO-hop chain
    // (`var b := a; var il := b;`) records `a` as well, because `b` is a
    // borrow and does not own the value: the §28.6 diagnostic the field
    // feeds says "it is a borrow (an alias) of `X`, which still owns it",
    // and only the root satisfies "which still owns it". The chain is
    // followed by `disposeAliasChainRoot` (Ownership.cpp), a file-local
    // static over the same `states_` map. Deliberately NOT
    // reused from `source`
    // (borrowSourceForExpr's Shape 1): that field's populate gate
    // (returnedExprMayBorrow -> isBorrowableType) answers FALSE for every
    // compiler-builtin collection (Array/Dictionary/Set/LinkedList/...) — a
    // Named TypeRef with a null `declaration` is the same shape
    // isBorrowableType uses for an unresolved generic parameter, and its
    // null-declaration branch recognizes only the builtin-exception
    // hierarchy positively — so `source` is never set for a collection-typed
    // alias local at all (measured: #4236's repro). Widening `source`
    // itself would also change every OTHER consumer of it (the borrow-
    // escape-on-return/-store checks), an unvalidated, unrelated blast
    // radius this fix does not take on; a separate field keeps the change
    // exactly as narrow as the bug it fixes.
    sema::Symbol* disposeAliasSource = nullptr;
    // fix #9701 (§28.3.7, §28.3 *Indexer access*, §28.8, §28.11, v0.360):
    // true when this local is BORROWED and was bound from an ELEMENT READ
    // (`var b := xs[0];`, `var b := dict[k];`) of a class/interface-typed
    // slot: an element borrow, whose owner is the collection. An element read
    // names no owner SYMBOL the way `disposeAliasSource` does (the collection
    // is a projection, not a bare local), so this is the positive
    // classification the `move`-of-a-borrow rejection reads alongside it
    // (`moveMarkerBorrowOperand`). Kept a dedicated bool rather than widening
    // `disposeAliasSource` so the §28.6 `Dispose()`-through-an-alias
    // diagnostics and every other consumer of that field are unchanged.
    bool elementReadBorrow = false;
    // fix #7092 (§28.3 "Ownership state of locals" / §15.4 / §28.6,
    // v0.340): true when this local's CURRENT value is an OWNED collection
    // LITERAL — §28.3's producers row: "Collection literal (`[1, 2, 3]`)
    // targeting a reference type (`Array<T>`, `OwningArray<T>`, `Set<T>`,
    // `Dictionary<K, V>`, etc.) | Owned".
    //
    // A collection literal is CONTEXT-TYPED (§15.4: "A collection literal has
    // no standalone type. It is well-typed only in a context that provides
    // the target type"), so sema records NO `exprType` for the literal node
    // and `producerState`'s collection-literal arm (fix #4338's) never fires
    // for it. At a DECLARATION the context is the local's declared type,
    // which `isOwnedCollectionLiteralLocal` (Ownership.cpp, fix #7073's)
    // reads; at an ASSIGNMENT the context is the LHS's declared type, and
    // there is no such helper — this field IS that fact.
    //
    // It records an OWNERSHIP fact about the local's VALUE and NOTHING else:
    // the local's ownership STATE is untouched by it, so the §28.3
    // state-match rule and the must-use lint see no change from fix #7092
    // (issue #7092's own note: "Do not change the literal's ownership state
    // without checking the §28.3 state-match rule and the must-use lint").
    // The field is read ONLY by the §28.6 borrow-receiver check's
    // alias-source gate, which needs to know that the local OWNS the value
    // an alias would dispose.
    //
    // Set and CLEARED on every plain reassignment (the same sites that
    // re-derive `disposeAliasSource` above), so a rebind away from the
    // literal (`a := new Array<int>(3);`) does not leave a stale owner
    // fact behind. It is deliberately NOT merged by `joinInto`
    // (Ownership_Checks.cpp): on a branch join the fact is inherited from
    // the front branch, which is the SAFE direction — "this local MAY hold
    // an owned literal" makes the alias-source gate fire, and §28.6 rejects
    // a dispose through a borrow on every path where the local is not the
    // owner anyway.
    // #11478 (F.1 K3.1, v0.377): an owning inline-array literal took the
    // value on every path here. A later read is an error; the scope-end
    // disposal stays registered, and the slot is null where the array took it.
    bool takenByInlineLiteral = false;
    bool ownsCollectionLiteral = false;
    // fix #11056 (§36.3, §36.4, v0.376): true when, on some path to here, the
    // value stored in this local is a borrow for certain
    // (`MethodOwnership::storeLeavesLoan`). The Borrowed state alone does not
    // say so: `producerState` leaves it for every producer it cannot classify,
    // an owned standard-library call among them. A position that refuses a
    // borrow and did not refuse before reads this flag; without it the local
    // is unknown and is treated as before. Set at every store, OR at a join:
    // one path with a loan is a store of a borrow.
    bool holdsLoan = false;
    // #7075 (§36.3, v0.390): true when, on every path to here, the value
    // stored in this local last is the owned result of a standard-library
    // call (`xs.ToArray()`), for which `producerState` leaves the Borrowed
    // state too. Set at every store, AND at a join: such a local holds no
    // loan (`MethodOwnership::holdsBuiltinOwnedCallResult`).
    bool storedBuiltinOwnedCall = false;
    // For Owned: a back-pointer to the AST node where the obligation
    // was created (the `:= EXPR` site), used for diagnostic notes.
    const ast::Node* obligationOrigin = nullptr;
    // True for `using var` — discharge is implicit at scope exit.
    bool implicitDischarge = false;
    // §28.2 v0.131: location of an explicit `.Dispose()` call that put this
    // local into the Disposed state. Populated by markDisposedByName; used
    // to attach a Note pointing at the dispose site on the use-after-dispose
    // warning.  Zero-initialised (invalid) when the local was never explicitly
    // disposed (state transitions from Owned → Disposed only through an
    // explicit call, so the field is always valid when state == Disposed from
    // an explicit call; the only other path to Disposed is markDisposedByName).
    SourceLocation explicitDisposeLoc;
    // True when the Disposed state was set by an explicit x.Dispose() call (as
    // opposed to the using-var implicit scope-end disposal, where we never call
    // markDisposedByName from the checker because the implicit dispose doesn't
    // pass through the ownership-checker code path that reads the state).
    bool explicitlyDisposed = false;

    // fix #4246 (§28.3 / §28.6, v0.298): true once an explicit `.Dispose()`
    // call, for THIS local's CURRENT value-epoch, was classified as
    // reclaim-eligible by `markExplicitDisposeReclaimIfReassignedBorrow`
    // (i.e. `state == Owned` at that call, on a borrow-initialized local
    // that became owned via reassignment — the shape `unwindOwnedLocalClass`
    // cannot see because it only reads the DECLARATION). Sticky ACROSS the
    // Owned -> Disposed transition that same call causes, so a REPEATED
    // `.Dispose()` on the same value-epoch (§28.2 idempotence) is recognised
    // too: codegen must return the same slot on the repeat call as it did on
    // the reclaiming one, or the repeat call's dispatch-only fallback reads
    // through the pointer the reclaim already nulled — a null-deref SIGSEGV
    // (measured: `y := new Res(1); y.Dispose(); y.Dispose();` after a
    // borrow-init `var y := x;`, before this field existed).
    //
    // RESET on every plain `:=` reassignment (`handleAssignment`, alongside
    // `maybeConsumed`/`disposedOnSomePath`/`awaitSpent`) — load-bearing:
    // the slot's CONTENT changes at a reassignment, so a stale `true` would
    // make a LATER, unrelated dispose on a freshly-reassigned genuine borrow
    // also reclaim, double-freeing a value this local never owned. Because
    // the reset always runs before `state` can become Owned again, a
    // following reassignment to another owned producer re-derives this flag
    // from scratch at its own next explicit dispose, and the two owned
    // "epochs" cannot bleed into each other.
    bool explicitDisposeReclaimedSlot = false;

    // Async-readiness 3c: SuspendLocal annotation (§30.5 / §30.9). True when
    // this owned local's live range crosses at least one `await` suspend
    // point in an async method — i.e. it is still live when the method
    // suspends. A suspend-local must be stored in the state-machine frame and
    // disposed on EVERY completion path: normal return, fault/exception,
    // abandonment, and cancellation (§30.5 task lifecycle; §30.9 fault). The
    // model deliberately keeps this as a flag on LocalOwnership rather than a
    // new OwnershipState lattice value: the disposal obligations of a
    // suspend-local are identical to an ordinary owned local's (the lattice is
    // unchanged), and the "disposed on every completion path" property is
    // modelled by the synthetic completion edges (CFGBlock::completionSuccs)
    // that give the abandonment/cancellation exits the same frame-disposal
    // treatment as the §28.3 exception-path discharge. This flag is the
    // recorded classification the future async-codegen milestone consumes to
    // decide which locals live in the heap-allocated frame vs the activation
    // record; for the ownership pass it is informational (the diagnostics flow
    // from the unchanged lattice + the synthetic/exception completion edges).
    // An activation-local (live range does NOT cross an await) leaves this
    // false and behaves exactly as a synchronous owned local. // per §30.5
    bool suspendLocal = false;

    // §28.3 (v0.180, #1626): maybe-consumed — the maybe-consumed lattice
    // state, realized as a flag ORTHOGONAL to the Owned state. Set at a
    // control-flow join where one incoming edge holds the local Owned and the
    // other has MOVED FROM it (MovedFrom via a move / `owned`-transfer / owned
    // argument) — ownership left the local on that branch, the object may be
    // freed by its new owner, and any post-join use is a use-after-free.
    //
    //   "A join of owned with moved-from ... yields maybe-consumed (v0.180):
    //    the variable may not be read, borrowed from, or consumed after the
    //    join, and may not flow around a loop back edge into any use;
    //    scope-end auto-drop applies per-path (disposal runs only on the
    //    still-owned path)."
    //
    // Rework (#1626 v2, reconciling §28.3 with §28.2 / #601): the marker is
    // NOT set for the Owned ⊓ DISPOSED split, even though §28.3's literal
    // "(or explicitly disposed)" clause groups it with moved-from. An explicit
    // Dispose() is idempotent — §28.2: "a further Dispose() call remains a
    // no-op, not an error, in both modes" — and the local still OWNS the
    // reference on both branches (Disposed is a logical state, not a transfer;
    // the object is freed only at the per-path scope-end auto-drop). So the
    // Owned ⊓ Disposed join resolves to plain Owned with no marker: the
    // post-join Dispose is the proper discharge on the owned path and an
    // idempotent no-op on the disposed path (#601's one-branch discharge
    // pattern), and reads fall to the runtime disposed-flag backstop (§28.2
    // checked mode) just as for any non-dominating use-after-dispose. Setting
    // the marker there would over-reject that valid program. The marker is the
    // move/transfer use-after-free danger ONLY.
    //
    // The state stays Owned (NOT a new enum lattice value) so that all the
    // discharge machinery — the end-of-scope leak check / affine auto-drop
    // (§28.3), the exception-path discharge, and #338's per-path obligation
    // retention — behave EXACTLY as for a plain Owned local: the still-owned
    // branch's value must still be disposed at scope end on that path, which
    // the runtime disposed-flag/null check makes a no-op on the moved-from
    // path. A fresh enum value would have required touching every
    // `state == Owned` discharge site (each a potential soundness gap or
    // over-rejection if mis-classified); the flag leaves that machinery
    // untouched by construction. It is consulted only at the use sites —
    // checkRead (read/borrow), markMovedByName (consume/move), and
    // markDisposedByName (explicit Dispose) — each of which rejects a
    // maybe-consumed local with a diagnostic pointing at the offending use
    // (the spec's "diagnostics should point at the offending use, not the
    // declaration"). Reassignment to a fresh owned value clears the flag
    // (the local is then definitely owned again). // per §28.3, §28.2
    //
    // fix #4312 (§28.3, v0.298): ALSO set on a surviving BORROWED record by
    // joinInto's `borrowedMovedFromSplit` — the move-discharge sibling of
    // `disposedOnSomePath`'s own Borrowed widening below: a plain alias
    // holder rebound to a fresh owned value and `move`d/transferred-out on
    // one if-arm, leaving a live untouched borrow on the other. The flag's
    // MEANING is unchanged ("a read/consume/dispose here may observe
    // freed-by-someone-else memory on some incoming path"); only the set of
    // states it is populated on widened. `markMovedByName` and
    // `markDisposedByName` already consult it unconditionally on state, so
    // only `checkRead`'s IdentifierExpr arm,
    // `reportMovedFromCapturesIn`'s `maybeConsumedAtLiteral`
    // (Ownership_Checks.cpp), and joinInto's OWN same-state OR-merge for
    // this flag needed widening from `Owned`-only to also cover `Borrowed`
    // — the same three sites `disposedOnSomePath`'s #4247 widening touched,
    // one flag over.
    bool maybeConsumed = false;

    // Every consume that made this record maybe-consumed also emptied the slot, so
    // the slot holds a value on exactly the paths that did not consume it. A disposal
    // that skips `null` is then right on each path (§36.3 clause 4, §38.4 K7.4).
    bool emptiedWhereMoved = false;

    // #1869 (§30.5 / Appendix C.6): set on a Disposed record produced by a
    // Pattern B `await` consume of a plain owned `OwningTask<T>` local
    // (recordAwaitOperandConsume). Unlike an idempotent `.Dispose()`, a Pattern B
    // await is a single-consumer SPEND — the result is moved out, a second await
    // raises InvalidOperationException, and a `move`/re-await moves out an
    // already-spent task. So the `Owned ⊓ Disposed` BRANCH-join benign rule
    // (#601 idempotent-Dispose, above) does NOT apply when the Disposed side is
    // an await-spend: joinInto upgrades that one-branch spend to `maybeConsumed`
    // (branch merges only — loop back-edges keep the plain-Owned/suspend-local
    // handling unchanged). // per §30.5, Appendix C.6, §28.3
    bool awaitSpent = false;

    // §28.3 (#1883): set on the Owned record resulting from an Owned ⊓
    // Disposed join (the post-#1626 rework Disposed-half behavior). Distinct
    // from `maybeConsumed` (which is the MOVED-FROM split's use-after-free
    // danger): the Disposed split is BENIGN for an explicit Dispose — §28.2
    // idempotence — but a READ after the join would operate on a disposed
    // object on the disposed-branch path (use-after-dispose, §28.2). The
    // markDisposedByName carve-out (#601: "a further Dispose() call remains
    // a no-op, not an error, in both modes") keeps the post-join Dispose
    // accepted, so this flag is consulted by checkRead / markMovedByName
    // only — NOT by markDisposedByName (which would otherwise over-reject
    // #601's one-branch discharge pattern). joinInto sets it on the
    // surviving Owned record (reassignment clears it via handleAssignment,
    // exactly like maybeConsumed — the local is then definitely owned again).
    // // per §28.3, §28.2
    //
    // fix #4247 (§28.3, v0.298): ALSO set on a surviving BORROWED record by
    // joinInto's `borrowedDischargedSplit` — a plain alias holder rebound to
    // a fresh owned value and disposed on one if-arm, left a live untouched
    // borrow on the other. The flag's MEANING is unchanged ("a read here may
    // observe freed memory on some incoming path"); only the set of states it
    // is populated on widened, because every existing consumer/reset site
    // either already handles both states (`checkRead`, widened alongside
    // this fix; every reassignment reset in `handleAssignment` and
    // `markDisposedByName`, all unconditional on state) or was never gated on
    // Owned in the first place. The lambda-capture read check
    // (Ownership_Checks.cpp's `disposedOnSomePathAtLiteral`) was DELIBERATELY
    // left NOT widened by this fix, on the claim that a captured
    // Borrowed+disposedOnSomePath local's use-after-dispose was
    // "separately-filed" as issue 4313 — ⚠ THAT CLAIM WAS FALSE: no such
    // issue existed at the time (confirmed by the #4312/#4313 review that
    // filed it after the fact). Fixed by fix #4312/#4313 (§28.3, v0.298):
    // `disposedOnSomePathAtLiteral` is now widened alongside `maybeConsumed`'s
    // own new `maybeConsumedAtLiteral` gate (see that flag's field comment
    // above) to also fire on `state == Borrowed`.
    bool disposedOnSomePath = false;

    // fix #4603 (§28.11, v0.330): element-borrow use-after-removal lint B.
    // When a local is initialized from an indexer-get on an owning collection
    // (`var w := xs[0]`), this field records the collection symbol the
    // element borrow was taken from. When a call on that collection DISPOSES
    // THE BORROWED ELEMENT, elementBorrowKilledByRemoval is set and
    // checkRead draws the warning. // per §28.11
    sema::Symbol* elementBorrowSourceColl = nullptr;
    bool elementBorrowKilledByRemoval = false;
    SourceLocation elementBorrowRemovalKillLoc;
    // §28.11 (v0.330): "The warning NAMES THE DISPOSING CALL and the
    // remedies". The three kill legs are different calls, so the member is
    // recorded rather than the diagnostic listing all three. A `std::string_view`
    // into the AST (the member name is a view there) — copied through joins.
    std::string_view elementBorrowKillMember;

    // §28.11 (v0.330) scopes the `RemoveAt(i)` leg of that warning to the
    // removal of "the element that was actually borrowed": it fires only where
    // the borrow was taken as `coll[i]` "with the same index expression — a
    // constant, or a local read not reassigned between". These three fields
    // carry that per-slot precision, reusing the same two index shapes the
    // moved-from tracking names ("a compile-time constant or a local read",
    // §28.11 line 7524):
    //   - Constant: elementBorrowIndexKind == Constant and
    //     elementBorrowIndexValue holds the literal slot number.
    //   - LocalRead: elementBorrowIndexLocal names the local that was read;
    //     a write to that local between the borrow and the kill makes the
    //     two expressions name different slots, so the kill no longer applies.
    //   - Opaque: anything else (a call, a field read, an unfoldable
    //     arithmetic expression) — no index leg is attempted at all, which
    //     §28.11's "a chosen silence, liftable" clause covers.
    enum class ElementBorrowIndexKind : unsigned char { None, Constant, LocalRead, Opaque };
    ElementBorrowIndexKind elementBorrowIndexKind = ElementBorrowIndexKind::None;
    long long elementBorrowIndexValue = 0;
    sema::Symbol* elementBorrowIndexLocal = nullptr;

    // §28.11 (v0.330): the warning requires "no structural operation of
    // §29.12's list on the same collection binding between the borrow and the
    // kill: a reposition or removal ahead of the slot would change which
    // element the index names". Set when such a call is seen on
    // elementBorrowSourceColl after this borrow was taken.
    bool elementBorrowIndexInvalidatedByStructuralOp = false;

    // §28.2 (v0.357) "Use after a dominating explicit disposal", the HOLDER
    // sentence (#7435 the alias, #7441 the borrow-bearing record): "where a
    // local holds a borrow of that value — an alias (`var b := a;`,
    // `const b := a;`), … a value that holds the borrow (… a borrow-bearing
    // record …, §9.7) … — taken while the variable held that value, and every
    // value in the holder's source set (K2.2) has been so disposed on every
    // path to the use, a use of the holder … is the same compile error".
    //
    // The fact lives on the HOLDER, not on the source variable, because the
    // rule is about the VALUE the holder borrowed, not about the variable's
    // current state: "A reassignment of the variable between the kill and the
    // use does not lift the error — the holder still borrows the disposed
    // value". A lookup of the source's state at the use would lose the kill at
    // the reassignment (the variable is Owned again), and would also blame a
    // holder for the disposal of a value it never borrowed.
    //
    // One entry per value the holder borrows:
    //   - `source`     the owner variable that held the value when the borrow
    //                  was taken;
    //   - `disposed`   an explicit disposal of that variable, made while it
    //                  still held that value, reaches this point on EVERY path
    //                  (set at the kill, AND-merged at a join — §28.2's "on
    //                  every path to the use");
    //   - `disposeLoc` the disposing site, for the diagnostic's note;
    //   - `killLo` / `killHi`  see the members.
    // EMPTY means the holder's source set is not tracked, and a use of it is
    // never this error (the runtime backstop stands behind it): a holder that
    // is ever re-bound, a source the pass cannot name, a store into the source
    // variable before its disposal, a join of paths that disagree.
    // Written by `bindHeldBorrows`, `markExplicitlyDisposed`,
    // `dropHeldBorrowsOnSourceStore` and `joinInto`; read by
    // `checkUseThroughDisposedBorrowHolder`. // per §28.2
    struct HeldBorrow {
        sema::Symbol* source = nullptr;
        bool disposed = false;
        SourceLocation disposeLoc;
        // The source-offset hull of the kills `disposed` stands for (one kill:
        // `killLo == killHi`; a join of two disposed paths widens it). Read
        // where a `try` makes a kill uncertain although the dataflow carries
        // it — an exception can leave a `try` body before the `Dispose()` in
        // it ran: `clearHeldBorrowKillsInside` (the edge into a `catch`
        // dispatch) and `heldBorrowKillPrecedesFinally` (a use in a
        // `finally`). Meaningful only while `disposed` is set.
        std::uint32_t killLo = 0;
        std::uint32_t killHi = 0;
    };
    std::vector<HeldBorrow> heldBorrows;
    // `heldBorrows` is the whole source set, which `null` leaves empty.
    bool heldBorrowsNamed = false;
    // The holder is a borrow-bearing record VALUE (§9.7) rather than an alias
    // of the source — the diagnostic's wording only. // per §28.2, §9.7
    bool heldBorrowsInRecord = false;
};

// Spelled state for diagnostics + tests.
inline std::string_view ownershipStateName(OwnershipState s) {
    switch (s) {
        case OwnershipState::Uninitialized: return "uninitialized";
        case OwnershipState::Owned:         return "owned";
        case OwnershipState::Borrowed:      return "borrowed";
        case OwnershipState::MovedFrom:     return "moved-from";
        case OwnershipState::Disposed:      return "disposed";
        case OwnershipState::PolyNull:      return "poly-null";
        case OwnershipState::Poisoned:      return "poisoned";
    }
    return "?";
}

} // namespace bezel::ownership
