#pragma once

// #9543 (§28.9 / §28.11, v0.361): the SINK KINDS of a function value held at
// a slot, and the ONE pairing question every part of a sink's pairing reads.
//
// WHAT A SINK IS. §28.9 puts every function-typed value in the runtime-managed
// tier ("Runtime management governs the *function value itself* — the
// heap-allocated closure object that backs it"), and §28.11's element slot
// policy puts a function type in the *runtime-managed reference* row, whose
// borrowing-family slot "stores the reference". So a slot that holds a
// function value past the statement that stored it — a collection element, a
// dictionary value, an `Object` slot, a task result, a record field, a choice
// payload — must keep the closure cell alive for as long as it holds it. Such
// a slot is a SINK, and the kind of slot is its SINK KIND (`FnSlotSink`).
//
// WHAT PAIRING A SINK MEANS. The compiler keeps a sink's closure cell alive
// with a PAIR of references, implemented in three parts that must agree:
//
//   1. TAKE. The store takes a reference of the slot's OWN
//      (`Emitter::emitFnSlotTake`): a fresh +1 producer's reference is
//      transferred into the slot, any other value is retained.
//   2. GIVE-BACK. The slot's release gives that reference back
//      (`Emitter::fnSlotReleaseThunk`: the `void(void*)` callback a
//      container's free / Remove / Clear / overwrite calls per slot).
//   3. ESCAPE RELIEF. The closure escape walk (`ClosureEscapeWalker`, run by
//      `Emitter::collectClosureReleaseEligible`) does not read a store into a
//      PAIRED slot as an escape, so the source local still releases its own
//      reference at its scope end. (`fnSlotSinkStoreRelievesSource`: every
//      paired kind but the dictionary value, below.)
//
// The three parts read ONE question, `isFnSlotSinkPaired`. If they disagree, a
// reference is stranded (a leak: a take with no give-back, or a paired store
// read as an escape) or dropped twice (a use-after-free: a give-back with no
// take, or a relief with no take). A kind that is NOT paired keeps the
// conservative reading: the walk reads its store as an escape, the source
// local's +1 moves silently into the slot, and nothing takes or gives back. That
// leaks when the slot dies first and is a use-after-free when the source does
// (the UNPAIRED rows of the #9543 sink census).
//
// PLUGGING A SINK IN (one commit per kind, all four steps together):
//   a. Map the sink's spellings to its kind below: `fnSlotSinkForCollectionHead`
//      for a container head, `fnSlotSinkForBuiltinStore` for a store method's
//      value argument, `fnSlotSinkForIndexerStore` for an indexer-set target,
//      and `fnSlotSinkElementTypeArg` for the generic argument that is the
//      slot's type.
//   b. At every store site: `if (isFnSlotPaired(kind, slotTy))
//      emitFnSlotTake(v, valueExpr);`.
//   c. At every release site (free, Remove, Clear, overwrite, teardown):
//      install `fnSlotReleaseThunk(kind)`.
//   d. Flip the kind's row in `isFnSlotSinkPaired` to `true`.
// Steps a-c without d do nothing, because every part asks `isFnSlotSinkPaired`
// first. Step d without b and c is a use-after-free: the walk's relief
// releases the source while the slot still reads the value.
//
// THE DICTIONARY VALUE SLOT (#9543 lane A, `FnSlotSink::DictionaryValue`).
// A dictionary hands its values out by many routes (the indexer, `GetOrNull`,
// `TryGetValue`'s `out`, `GetOrAdd`, `Values`, an entry's `.Value`, every
// enumeration), and before the slot was paired every one of them handed out a
// plain copy that stayed valid because the dictionary never let a value go.
// Pairing the slot must not turn any of those copies into a dangling one, and
// a list of read spellings cannot promise that (two attempts were refuted on
// exactly that, #10028). So the three parts differ from the Array's:
//
//   1. TAKE: `Emitter::emitDictFnValueTake`, not `emitFnSlotTake`. A fresh
//      producer's reference is still moved in; any other value is retained
//      by the RUNTIME (`bz_dict_fnval_take`), which counts that reference on
//      the closure cell as an extra one.
//   2. GIVE-BACK: `fnSlotReleaseThunk(DictionaryValue)` is the runtime's
//      `bz_dict_fnval_release`, a marker the table's letting-go paths
//      recognise. The rule lives in ONE runtime routine
//      (`dict_fnval_giveback`, bezel_runtime_collections.cpp): an extra
//      reference is always given back (the cell is left with every reference
//      it had before pairing); a reference the value always had is given
//      back only while the table has not LENT a value, and every reading
//      entry point of the runtime records the lend. No read route can be
//      missed, because there is no other way to get a value out.
//   3. NO ESCAPE RELIEF (`fnSlotSinkStoreRelievesSource`). A relieved source
//      local would drop, in compiled code, a reference it kept before
//      pairing — outside the rule in 2, so a lent copy could outlive it. The
//      source local keeps its reference exactly as before (a leak that is
//      not new); closing it needs the local's release routed through the
//      same runtime rule, which is left for a follow-up.
//
// PRECISION, not safety: a reader that takes a reference of its own right at
// the read confirms it (`Emitter::confirmFnSlotReadTaken`), which swaps the
// runtime read for its `_tracked` twin, so the table is not marked lent and a
// fresh value is released with its slot. An unconfirmed route leaks a fresh
// value, as it did before pairing; it never frees one in use.
//
// For another lane: a consumer that RETAINS a function value for a holder of
// its own (and keeps that reference for as long as the holder has the value)
// may call `confirmFnSlotReadTaken(v)` right after its retain. It returns
// false, and changes nothing, unless `v` is the result of the dictionary read
// just lowered with nothing emitted in between. Never confirm for a
// temporary retain while a plain copy of `v` goes on to live elsewhere.
//
// This header holds the parts the namespace-scope escape walkers
// (LlvmBackend_Setup.cpp) read as well as the `Emitter`, so they are free
// functions here, not `Emitter` members.

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace bezel::codegen {

// The sink kinds. Each row names the census rows it covers (#9543,
// `sinks.tsv`). PAIRED and UNPAIRED are read from `isFnSlotSinkPaired`, the
// one place that records them.
enum class FnSlotSink : std::uint8_t {
    // Not a slot this table classifies: every part keeps its own conservative
    // answer.
    None,
    // An array-backed element slot: `Array<F>` and the views of the same
    // `bz_array_t*` storage (`IList<F>`, `IReadOnlyList<F>`), and
    // `FrozenArray<F>`'s copy of such slots (stdlib §4.4 / §4.19; fix #9104 /
    // #9112). Census S01-S06.
    ArrayElement,
    // A `Dictionary` / `SortedDictionary` value slot. Census S09-S11, S35.
    DictionaryValue,
    // A `Queue<F>` element. Census S16.
    QueueElement,
    // A `Stack<F>` element. Census S17.
    StackElement,
    // A `LinkedList<F>` node. Census S18.
    LinkedListElement,
    // A function value held at an `Object`-typed slot: an `Object` local,
    // field, element, key, value or return. The slot holds the cell's OBJECT
    // VIEW (§3.1: a function value reaches `Object` with no box), and the
    // slot's occupant is known only at run time. Census S08, S12, S13, S15,
    // S20, S21. (S24, an `Object`-typed class field, is paired by the class
    // field store's own path and does not read this table.)
    ObjectSlot,
    // A `Task<Object>` result. Census S30. (S28 / S29, a `Task<F>` result,
    // are paired by the task result's own path and do not read this table.)
    TaskResult,
    // A record field: construction, copy, `with`. Census S31-S33.
    RecordField,
    // A choice payload. Census S34.
    ChoicePayload,
};

// Is `k` PAIRED: does its store take a reference of the slot's own, does its
// release give that reference back, and is its store therefore not an escape?
// Every part of a pairing reads THIS predicate first, so flipping a row is
// what turns a kind's take, give-back and escape relief on together.
constexpr bool isFnSlotSinkPaired(FnSlotSink k) {
    switch (k) {
    case FnSlotSink::ArrayElement:
    case FnSlotSink::DictionaryValue:
        return true;
    case FnSlotSink::None:
    case FnSlotSink::QueueElement:
    case FnSlotSink::StackElement:
    case FnSlotSink::LinkedListElement:
    case FnSlotSink::ObjectSlot:
    case FnSlotSink::RecordField:
    case FnSlotSink::ChoicePayload:
        return false;
    // #9543 lane D (§28.9 / §30.5, v0.361): the `Task<Object>` result holds a
    // reference of its own wherever the async `return` can prove the value
    // alive (`emitAsyncObjectResultTake`) and gives it back at the task's
    // teardown (`emitAsyncObjectResultGiveBack`). A reader never lives on that
    // reference: it takes its own (`sharedObjectAwaitReadSlot`) or disowns the
    // read. `asyncObjectResultTakesFnval` asks this row.
    case FnSlotSink::TaskResult:
        return true;
    }
    return false;
}

// Does a store into a PAIRED slot of kind `k` relieve the escape walk, so that
// the source local still releases its own reference at its scope end? Every
// paired kind but the dictionary value: see *The dictionary value slot* above
// (part 3).
constexpr bool fnSlotSinkStoreRelievesSource(FnSlotSink k) {
    return isFnSlotSinkPaired(k) && k != FnSlotSink::DictionaryValue;
}

// The element-slot sink of a built-in container, keyed on its head name
// (`Emitter::slotCollectionHead`). Every head that names the SAME runtime slot
// maps to the same kind, because the pair belongs to the RUNTIME slot, not to
// the static spelling of the receiver (fix-forward #9104).
constexpr FnSlotSink fnSlotSinkForCollectionHead(std::string_view head) {
    if (head == "Array" || head == "IList" || head == "IReadOnlyList" ||
        head == "FrozenArray")
        return FnSlotSink::ArrayElement;
    return FnSlotSink::None;
}

// #9543 lane B (§28.9 / §28.11, v0.361; stdlib §4.6, §4.11): the element slot
// of a built-in `Queue<F>`, `Stack<F>` or `LinkedList<F>`, keyed on its head
// name. Its own table, not a row of `fnSlotSinkForCollectionHead`, because
// these kinds are paired BY A RUNTIME STAMP rather than by the compiler (see
// `isFnSlotSinkPairedByStamp`).
constexpr FnSlotSink fnSlotSinkForSequenceHead(std::string_view head) {
    if (head == "Queue") return FnSlotSink::QueueElement;
    if (head == "Stack") return FnSlotSink::StackElement;
    if (head == "LinkedList") return FnSlotSink::LinkedListElement;
    return FnSlotSink::None;
}

// #9543 lane B: is `k` paired by the RUNTIME? Its container is stamped at
// construction, while still empty (`bz_seq_fnval_pair` / `bz_llist_fnval_pair`),
// and from then on the RUNTIME takes the slot's reference at every store and
// gives it back through the dictionary value slot's rule (lane A's
// `dict_fnval_giveback`) at every let-go: free, `Clear`, a remove, an unlink.
// Every runtime read that hands an element out records a lend. So none of
// `isFnSlotSinkPaired`'s compiler parts apply to these kinds: no codegen take
// (it would take twice), and no release thunk (the runtime ignores the
// disposer). The escape relief is NOT `fnSlotSinkStoreRelievesSource`'s: it
// is `fnSlotSinkForSequenceStore` below, with a runtime half of its own. What
// codegen adds otherwise is
// precision only: a fresh producer's store hands its reference over
// (`bz_seq_fnval_adopt`), a reader that takes a reference of its own reads
// through a `_tracked` twin (`confirmFnSlotReadTaken`), and a value moved out
// by `Dequeue` / `Pop` carries the slot's reference with it.
constexpr bool isFnSlotSinkPairedByStamp(FnSlotSink k) {
    return k == FnSlotSink::QueueElement || k == FnSlotSink::StackElement ||
           k == FnSlotSink::LinkedListElement;
}

// #9543 lane B: the stamped sink that argument `argIndex` of a built-in store
// METHOD `member` reaches, for a receiver of head `head` (the same built-in
// caveat as `fnSlotSinkForBuiltinStore`): `Enqueue(v)`, `Push(v)`,
// `AddFirst(v)` / `AddLast(v)` and `AddBefore(node, v)` / `AddAfter(node, v)`
// (stdlib §4.6, §4.11). Its own table, not rows of `fnSlotSinkForBuiltinStore`,
// because the relief it gives differs: the escape walk relieves a bare
// closure LOCAL stored here (it releases its own reference at its scope end),
// and that is sound only because the store re-counts the slot's reference as
// one the value always had (`Emitter::emitSeqFnValueStoreHandoff`,
// `bz_seq_fnval_relieved`) and a stamped container keeps every reference while
// it has lent a value (`seq_slot_giveback`). An unstamped container's slot
// takes a reference of its own in the same call and never gives it back.
constexpr FnSlotSink fnSlotSinkForSequenceStore(std::string_view head,
                                                std::string_view member,
                                                std::size_t argIndex) {
    const FnSlotSink k = fnSlotSinkForSequenceHead(head);
    if (k == FnSlotSink::QueueElement && member == "Enqueue")
        return argIndex == 0 ? k : FnSlotSink::None;
    if (k == FnSlotSink::StackElement && member == "Push")
        return argIndex == 0 ? k : FnSlotSink::None;
    if (k == FnSlotSink::LinkedListElement) {
        if (member == "AddFirst" || member == "AddLast")
            return argIndex == 0 ? k : FnSlotSink::None;
        if (member == "AddBefore" || member == "AddAfter")
            return argIndex == 1 ? k : FnSlotSink::None;
    }
    return FnSlotSink::None;
}

// #9543 lane A (§28.9 / §28.11, v0.361; stdlib §4.8, §4.17): the VALUE-slot
// sink of a built-in BORROWING dictionary, keyed on its head name. Its own
// table, not a row of `fnSlotSinkForCollectionHead`: that table names the
// heads whose storage is the Array slot (its consumers read `genericArgs[0]`
// as the element), while a dictionary's function value sits in its SECOND
// generic argument (`fnSlotSinkElementTypeArg(DictionaryValue)`). Both heads
// are the same runtime `bz_dict_t`. `OwningDictionary` is the owning family
// (its values are moved in and disposed by the element policy), so it is not
// listed.
constexpr FnSlotSink fnSlotSinkForDictionaryHead(std::string_view head) {
    if (head == "Dictionary" || head == "SortedDictionary")
        return FnSlotSink::DictionaryValue;
    return FnSlotSink::None;
}

// The sink that argument `argIndex` of a built-in store METHOD `member` reaches,
// for a receiver of head `head`. The escape walk asks this when it
// sees a call. The caller must check that the receiver's type is the BUILT-IN
// one: a user class with an `Add` method is not this table. Only heads that
// declare the member are listed: `IReadOnlyList` and `FrozenArray` have no
// element store.
constexpr FnSlotSink fnSlotSinkForBuiltinStore(std::string_view head,
                                               std::string_view member,
                                               std::size_t argIndex) {
    if (head == "Array" || head == "IList") {
        // `Add(v)` takes the value first; `Insert(i, v)` and `Set(i, v)` take
        // the index first.
        if (member == "Add")
            return argIndex == 0 ? FnSlotSink::ArrayElement : FnSlotSink::None;
        if (member == "Insert" || member == "Set")
            return argIndex == 1 ? FnSlotSink::ArrayElement : FnSlotSink::None;
    }
    // `Add(key, value)` and `TryAdd(key, value)` take the value second
    // (stdlib §4.8, §4.17).
    if (fnSlotSinkForDictionaryHead(head) == FnSlotSink::DictionaryValue &&
        (member == "Add" || member == "TryAdd"))
        return argIndex == 1 ? FnSlotSink::DictionaryValue : FnSlotSink::None;
    return FnSlotSink::None;
}

// The sink that an INDEXER-SET target `recv[i] := v` reaches, for a receiver
// of head `head` (the same built-in caveat as `fnSlotSinkForBuiltinStore`).
constexpr FnSlotSink fnSlotSinkForIndexerStore(std::string_view head) {
    if (head == "Array" || head == "IList") return FnSlotSink::ArrayElement;
    // `d[k] := v` adds or replaces the value at `k` (stdlib §4.8, §4.17).
    if (fnSlotSinkForDictionaryHead(head) == FnSlotSink::DictionaryValue)
        return FnSlotSink::DictionaryValue;
    return FnSlotSink::None;
}

// Which generic argument of the container's type is the SLOT's type, for a
// container sink kind (`Array<F>`'s 0, `Dictionary<K, F>`'s 1). Every other
// kind answers `npos`, because its slot is not a container's type argument.
inline constexpr std::size_t kFnSlotNoTypeArg = static_cast<std::size_t>(-1);
constexpr std::size_t fnSlotSinkElementTypeArg(FnSlotSink k) {
    switch (k) {
    case FnSlotSink::ArrayElement:
    case FnSlotSink::QueueElement:
    case FnSlotSink::StackElement:
    case FnSlotSink::LinkedListElement:
        return 0;
    case FnSlotSink::DictionaryValue:
        return 1;
    case FnSlotSink::None:
    case FnSlotSink::ObjectSlot:
    case FnSlotSink::TaskResult:
    case FnSlotSink::RecordField:
    case FnSlotSink::ChoicePayload:
        return kFnSlotNoTypeArg;
    }
    return kFnSlotNoTypeArg;
}

// LANE E: THE RECORD FIELD AND THE CHOICE PAYLOAD (#9543 lane E, §28.9 / §9.7
// / §35.3, v0.361; `FnSlotSink::RecordField`, `FnSlotSink::ChoicePayload`).
// A record or a value-like choice is a VALUE: every copy, field read, `with`,
// deconstruction and case binding copies the struct, and the function-typed
// cells inside it are bare aliases (the construction store is a bare store).
// Nothing a copy does can take or give back a reference, so the pair is
// placed where the value crosses a FRAME — the one place a record or choice
// holding a function value meets a lifetime it did not have before — and it
// is decided per CALLEE, statically, never by a run-time handshake:
//
//   1. TAKE AT THE RETURN (`Emitter::laneEEmitReturnTake`). A static,
//      private, non-generic method whose every `return` hands out cells
//      PROVEN ALIVE at that return (a +1 producer, a field read of a live
//      class object, a call to another such method, a traced-fresh local or
//      a `with` over one) has a KEEP plan (`Emitter::laneEReturnPlan`): each
//      return takes one reference per cell for the caller. A return that
//      merely forwards such a call's result (`return P(...)`, `return
//      P(...) with (...)`) moves that call's reference instead of taking a
//      second one. A cell whose liveness is not proven (a parameter's
//      component, a call to a method without a plan) gives the method no
//      plan at all: it takes nothing, exactly as before pairing.
//   2. GIVE-BACK AT THE DESTINATION (`Emitter::laneETakeCallResult`). Every
//      direct call of a KEEP method holds the references it was given in
//      slots of the calling frame and gives them back when the enclosing
//      scope ends (on either edge). So whatever the caller does with the
//      value — keep it, copy it, store it, discard it — the cells are left
//      with exactly the references they had before pairing, plus one that
//      lives until the scope ends: no route out of the value can dangle
//      where it did not before.
//   3. FRESH. A method whose every return hands out only +1 producers has a
//      FRESH plan: no take; a caller's local bound from the call is released
//      by the existing non-escape proof (`recordClosureFields`,
//      `valueLikeChoiceClosureRelease`), as a construction is.
// Steps 1-2 are only sound if every call is a direct call the compiler
// lowers here, so the plan requires the method to be referenced only as a
// callee (never as a method group) and not exported.
constexpr bool fnSlotSinkPairedAtReturn(FnSlotSink k) {
    return k == FnSlotSink::RecordField || k == FnSlotSink::ChoicePayload;
}

} // namespace bezel::codegen
