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
//      reference at its scope end.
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
        return true;
    case FnSlotSink::None:
    case FnSlotSink::DictionaryValue:
    case FnSlotSink::QueueElement:
    case FnSlotSink::StackElement:
    case FnSlotSink::LinkedListElement:
    case FnSlotSink::ObjectSlot:
    case FnSlotSink::TaskResult:
    case FnSlotSink::RecordField:
    case FnSlotSink::ChoicePayload:
        return false;
    }
    return false;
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
    return FnSlotSink::None;
}

// The sink that an INDEXER-SET target `recv[i] := v` reaches, for a receiver
// of head `head` (the same built-in caveat as `fnSlotSinkForBuiltinStore`).
constexpr FnSlotSink fnSlotSinkForIndexerStore(std::string_view head) {
    if (head == "Array" || head == "IList") return FnSlotSink::ArrayElement;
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

} // namespace bezel::codegen
