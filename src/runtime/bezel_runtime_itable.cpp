// bezel_runtime_itable.cpp — per-interface itable lookup, exception-info helpers, bz_exc slot.
// Split from bezel_runtime.cpp per #1414 stage 2 (behavior-preserving motion).
#include "bezel_runtime_internal.hpp"

// ---------------------------------------------------------------------------
// ---------------------------------------------------------------------------
// CG35-itable / §13: per-interface itable lookup.
// `itmap` points to a null-terminated flat array
//   [ td*I1, itab*I1, td*I2, itab*I2, ..., NULL ]
// stored in vtable[1] of every class/box vtable. Walk pairs until a td*
// matches `iface_td` and return the adjacent itab* pointer. For a
// well-typed Bezel program this always succeeds (the implementing class
// must have the interface in its itmap); returning NULL here is unreachable.
extern "C" void** bz_itable_lookup(void** itmap, void* iface_td) {
    if (!itmap) return nullptr;
    for (void** p = itmap; *p; p += 2) {
        if (p[0] == iface_td) return (void**)p[1];
    }
    return nullptr;  // unreachable for a typed program
}

// fix #5115 (§11.1 / §11.2, v0.313): dispatch through a generic interface
// at a concrete instantiation. A class listing the interface at two or more
// instantiations carries one itab per instantiation, keyed by that
// instantiation's descriptor and placed before its shared `iface_td` entry;
// every other implementor carries only the shared entry. One pass: an
// instantiation-keyed match wins, else the shared match.
extern "C" void** bz_itable_lookup_inst(void** itmap, void* inst_td,
                                        void* iface_td) {
    if (!itmap) return nullptr;
    void** shared = nullptr;
    for (void** p = itmap; *p; p += 2) {
        if (p[0] == inst_td) return (void**)p[1];
        if (!shared && p[0] == iface_td) shared = (void**)p[1];
    }
    return shared;
}

// ---------------------------------------------------------------------------
// §12.9: does one type convert to another? The compiler's side, with the
// meaning of each part, is `InterfaceVariance` (src/codegen).

struct bz_type_rec;

struct bz_type_arg {
    const bz_type_rec* type;
    int64_t marks;  // 1 the argument is nullable, 2 an `out` parameter, 4 `in`
};

struct bz_type_rec {
    int64_t kind;  // 0 a value type, 1 a reference type, 2 `Object`
    const void* head;     // the variant interface it instantiates, or null
    const void* itab_key; // that instantiation's key in an itmap, or null
    const bz_type_rec* const* supertypes;  // ends at null; null when empty
    int64_t arg_count;
    bz_type_arg args[1];
};

extern "C" {
// Keys of an itmap. The value of the first is the record of the object's type.
// The second stands before the shared entry of an interface that the type
// lists at two or more instantiations, with the same value.
extern const char bz_itmap_type_key = 0;
extern const char bz_itmap_choice_key = 0;
}

// A conversion that is being decided. `class C: IN<IN<C>>` with `IN<in T>` asks
// for `C` to `IN<C>` while it decides that very question; a conversion that
// rests on itself does not hold.
struct bz_conversion {
    const bz_type_rec* from;
    const bz_type_rec* to;
    const bz_conversion* outer;
};

static bool bz_rec_converts(const bz_type_rec* from, const bz_type_rec* to,
                            const bz_conversion* outer);

// The arguments of two instantiations of one interface, in declaration order.
static bool bz_args_convert(const bz_type_rec* from, const bz_type_rec* to,
                            const bz_conversion* outer) {
    for (int64_t i = 0; i < to->arg_count; ++i) {
        const bz_type_arg& f = from->args[i];
        const bz_type_arg& t = to->args[i];
        if (f.type == t.type && f.marks == t.marks) continue;
        const bool in = (t.marks & 4) != 0;
        if (!in && !(t.marks & 2)) return false;
        // Per §12.9: an argument of a value type is matched by identity.
        if (!f.type->kind || !t.type->kind) return false;
        const bz_type_arg& s = in ? t : f;  // `in` turns the direction round
        const bz_type_arg& d = in ? f : t;
        if ((s.marks & 1) && !(d.marks & 1)) return false;
        if (!bz_rec_converts(s.type, d.type, outer)) return false;
    }
    return true;
}

static bool bz_instance_converts(const bz_type_rec* from, const bz_type_rec* to,
                                 const bz_conversion* outer) {
    return from == to ||
           (from->head && from->head == to->head &&
            bz_args_convert(from, to, outer));
}

// Does `from`, a class or the type of a boxed value, convert to `to`?
static bool bz_rec_converts(const bz_type_rec* from, const bz_type_rec* to,
                            const bz_conversion* outer) {
    if (from == to || to->kind == 2) return true;
    for (const bz_conversion* c = outer; c; c = c->outer)
        if (c->from == from && c->to == to) return false;
    const bz_conversion here{from, to, outer};
    if (bz_instance_converts(from, to, &here)) return true;
    if (const bz_type_rec* const* s = from->supertypes)
        for (; *s; ++s)
            if (bz_instance_converts(*s, to, &here)) return true;
    return false;
}

extern "C" int32_t bz_type_rec_converts(const void* from, const void* to) {
    return bz_rec_converts((const bz_type_rec*)from, (const bz_type_rec*)to,
                           nullptr);
}

// `obj` is null or has a vtable at word 0.
extern "C" int32_t bz_type_converts(void* obj, const void* to) {
    if (!obj) return 0;
    void** vtable = *(void***)obj;
    // The frame of an iterator has a shorter vtable, which names itself in
    // slot 0 and has no itmap.
    if (vtable[0] == (void*)vtable) return 0;
    void** itmap = (void**)vtable[1];
    if (!itmap) return 0;
    for (void** p = itmap; *p; p += 2)
        if (p[0] == &bz_itmap_type_key) return bz_type_rec_converts(p[1], to);
    return 0;
}

// `bz_itable_lookup_inst` for an instantiation that others convert to. An
// object whose type lists only such others has the first of them that converts
// answer the call (§12.9, §11.1): each has its own implementations.
extern "C" void** bz_itable_lookup_variant(void** itmap, void* inst_td,
                                           void* iface_td, const void* to) {
    if (!itmap) return nullptr;
    const bz_type_rec* target = (const bz_type_rec*)to;
    const bz_type_rec* choice = nullptr;
    for (void** p = itmap; *p; p += 2) {
        if (p[0] == inst_td) return (void**)p[1];
        if (p[0] == &bz_itmap_choice_key) {
            choice = (const bz_type_rec*)p[1];
            continue;
        }
        if (p[0] != iface_td) {
            choice = nullptr;
            continue;
        }
        if (choice)
            for (const bz_type_rec* const* s = choice->supertypes; *s; ++s) {
                if (!bz_instance_converts(*s, target, nullptr)) continue;
                for (void** q = itmap; *q; q += 2)
                    if (q[0] == (*s)->itab_key) return (void**)q[1];
            }
        return (void**)p[1];
    }
    return nullptr;
}

// §31.4 (v0.162/v0.163) built-in exception object layout — byte offsets that
// must match the codegen constants in LlvmBackend_impl.hpp (kExc*Offset):
//   [0] vtable  [8] Message  [16] InnerException(TIE)  [24] CauseChain
//   [32] ParamName  [40] SupersededChain
static const int64_t BZ_EXC_MSG_OFFSET   = 8;
static const int64_t BZ_EXC_CAUSE_OFFSET = 24;
static const int64_t BZ_EXC_SUPERSEDED_OFFSET = 40;

// §31.4 ExceptionInfo record — the {TypeName, Message, StackTrace} value type
// codegen lowers to three consecutive bz_string* (a 24-byte {ptr,ptr,ptr}
// record), stored inline in the Array<ExceptionInfo> CauseChain.
struct bz_excinfo_t { void* typeName; void* message; void* stackTrace; };

// A process-lifetime, shared empty bz_string carrying the SENTINEL rc so
// retain/release are no-ops and it is never freed. Used for the §31.4 StackTrace
// stub ("") and to normalise a null Message to "" inside a snapshot.
static void* bz_rt_empty_string() {
    static struct EmptyStr {
        uint8_t buf[BZ_STRING_SIZEOF];
        EmptyStr() {
            memset(buf, 0, sizeof(buf));
            buf[16] = 1;  // width = 1 (UTF-8 bytes); data=null, len=0
            int64_t sentinel = BZ_STRING_RC_SENTINEL;
            memcpy(buf + BZ_STRING_RC_OFFSET, &sentinel, sizeof(int64_t));
        }
    } e;
    return e.buf;
}

// §31.4 / #811 snapshot-chaining: build a fresh Array<ExceptionInfo> for the
// (message, cause) constructor. The new chain is
//   [ {causeTypeName, causeMessage, ""} ]  ++  nested
// where `nested` is the cause's own CauseChain (or null) — outermost cause
// first, flattened. Every stored string is bz_string_retain'd so the snapshot
// survives the borrowed cause's disposal (§31.1: the cause is never retained as
// an instance). The snapshot array itself is reclaimed at process exit (see the
// disposal note above — it is not freed per-exception to stay crash-safe across
// the multiple exception disposal/reclaim paths).
extern "C" void* bz_exc_causechain_link(void* causeTypeName, void* causeMessage,
                                        void* nested) {
    auto* nchain = (bz_array_t*)nested;
    int64_t ncount = nchain ? nchain->count : 0;
    auto* arr = (bz_array_t*)bz_array_alloc_count_n(
        (int64_t)sizeof(bz_excinfo_t), 1 + ncount);
    auto* elems = (bz_excinfo_t*)arr->data;
    void* empty = bz_rt_empty_string();
    void* tn = causeTypeName ? causeTypeName : empty;
    void* mg = causeMessage ? causeMessage : empty;
    bz_string_retain(tn);
    bz_string_retain(mg);
    elems[0].typeName   = tn;
    elems[0].message    = mg;
    elems[0].stackTrace = empty;   // §31.4 stub — "" pre-debug-info
    if (nchain) {
        auto* src = (bz_excinfo_t*)nchain->data;
        for (int64_t i = 0; i < ncount; i++) {
            void* st = src[i].stackTrace ? src[i].stackTrace : empty;
            bz_string_retain(src[i].typeName);
            bz_string_retain(src[i].message);
            bz_string_retain(st);
            elems[1 + i].typeName   = src[i].typeName;
            elems[1 + i].message    = src[i].message;
            elems[1 + i].stackTrace = st;
        }
    }
    return arr;
}

// fix-forward #3261 (§31.2 / §31.4 / §28.3, v0.357): THE SUPERSEDEDCHAIN CARRIER
// AND THE LIFETIME OF A BORROWED CHAIN.
//
// `e.SupersededChain` is a `readonly property` of type `Array<ExceptionInfo>`
// (§31.4), so reading it hands user code a BORROW of the chain array (§28.3:
// a property read is a borrow, not an owned result), exactly as
// `e.CauseChain` does. Unlike the CauseChain, which is written once at
// construction, this chain CHANGES during the exception's life: §31.2's
// record-before-drop rule appends to it whenever the exception supersedes
// another, and §31.2's "The chain is per raise, not per instance" clause
// clears it when an owner (a task, §30.9; the failed type, §22.7) re-raises
// the instance. Both happen while a handler may still hold a borrow it read
// earlier — a local, or a `for` loop over the chain. §31.1 gives the catch
// arm's binding "the arm body's" lifetime, a borrow read through it lives as
// long, and neither clause of §31.2 says a re-raise ends it: "cleared first"
// states what the NEXT raise reports. So an array that was lent out is NEVER
// freed or rewritten at an append or a clear. It is RETIRED, and freed with
// the exception at its terminal reclaim (bz_exc_reclaim_causechain, the site
// that reclaims the CauseChain "strictly after every live borrow/read has
// concluded").
//
// A borrow therefore keeps reading the chain of the raise it was read in
// (the snapshot it borrowed), and a fresh `e.SupersededChain` read returns the
// current chain. The spec does not spell out what an outstanding borrow reads
// after a re-raise; this is the simplest reading that keeps every borrow valid.
//
// THE REPRESENTATION. The slot at byte 40 holds a `bz_exc_supchain_t*`, or
// null for the empty chain. The carrier's FIRST member is the `bz_array_t`
// user code borrows, so the pointer the reader returns is an ordinary
// `Array<ExceptionInfo>`. Behind it:
//   - `retired`: the carriers this one replaced that may still be borrowed.
//     Every carrier behind the head has `cleared` set.
//   - `lent`: set by the reader (bz_exc_superseded_borrow) the moment a borrow
//     of the array is handed out. An array nobody ever read cannot be
//     borrowed, so an append or a clear frees it at once — which is why a
//     supersession chain that the program never reads retains nothing.
//   - `cleared`: the carrier is no longer the exception's chain. A cleared
//     head reads as the empty chain; it stays in the slot only to keep its
//     array (and the retired ones behind it) alive for their borrowers.
// A live carrier always holds at least one entry, and its array is immutable
// from the moment it is installed.
//
// THE COST, RECORDED. A lent array lives as long as its exception. For a
// task-owned fault that is the task's life. For the cached
// `TypeInitializationException`, which its type keeps for the rest of the
// process (§22.7) and which is never reclaimed (see bz_exc_reclaim_causechain),
// a program that reads a NON-EMPTY chain and then makes the failed type
// re-raise retains one small array per such re-raise until exit (#8715).
// Freeing earlier needs to know that no handler still holds the instance,
// which the runtime does not track for an instance no task owns.
//
// THE LOCK. One process-wide mutex guards every slot read and write here. The
// two owner-owned instances are shared between threads: every domain that
// touches a failed type re-raises the SAME cached exception (§22.7), and a
// multi-awaited task re-raises one fault to awaiters on different workers
// (§30.4). Without the lock two concurrent clears of an unlent head free it
// twice. Supersession is a rare, diagnostic event, so one lock is enough. No
// user code runs under it.
extern "C" int8_t bz_exc_is_runtime_owned(void* obj);   // bezel_runtime_concurrency.cpp
extern "C" void* bz_exc_type_name(void* obj);           // defined below (§31.4)

struct bz_exc_supchain_t {
    bz_array_t arr;               // MUST stay first: `&arr` is what is lent
    bz_exc_supchain_t* retired;   // replaced carriers that may still be lent
    bool lent;                    // a borrow of `arr` was handed to user code
    bool cleared;                 // no longer the chain (kept for borrowers)
};

static std::mutex g_bz_exc_supchain_mtx;

// The slot's carrier, whatever its state. Caller holds the lock.
static bz_exc_supchain_t* bz_exc_supchain_head(void* exc) {
    void* head = nullptr;
    memcpy(&head, (uint8_t*)exc + BZ_EXC_SUPERSEDED_OFFSET, sizeof(void*));
    return (bz_exc_supchain_t*)head;
}

static void bz_exc_supchain_set_head(void* exc, bz_exc_supchain_t* head) {
    memcpy((uint8_t*)exc + BZ_EXC_SUPERSEDED_OFFSET, &head, sizeof(void*));
}

// The exception's CURRENT chain: the head unless it was cleared. Null is the
// empty chain. Caller holds the lock.
static bz_exc_supchain_t* bz_exc_supchain_live(void* exc) {
    bz_exc_supchain_t* head = bz_exc_supchain_head(exc);
    return head && !head->cleared ? head : nullptr;
}

// Release one carrier's strings and free it. Caller holds the lock (or owns
// the carrier outright, as the terminal reclaim does).
static void bz_exc_supchain_free(bz_exc_supchain_t* c) {
    auto* elems = (bz_excinfo_t*)c->arr.data;
    for (int64_t i = 0; i < c->arr.count; i++) {
        bz_string_release(elems[i].typeName);
        bz_string_release(elems[i].message);
        bz_string_release(elems[i].stackTrace);
    }
    free(c->arr.data);
    free(c);
}

// The reader behind `e.SupersededChain` (the qualified, the `?.` and the bare
// identifier spellings all lower to this call). Returns the current chain's
// array, or the CANONICAL EMPTY ARRAY for the empty chain, and marks the
// array LENT: from here on it is retired, never freed, when the chain changes.
//
// fix #10000 (§7.5 / §31.4, v0.361): the empty chain reads as the empty ARRAY
// (§31.4 declares `SupersededChain: Array<ExceptionInfo>` — non-nullable —
// "empty when nothing superseded", and the empty chain "shares the
// empty-array representation"), not as an absent value: a null here made
// `e?.SupersededChain` null, and the `?.` chain that follows it read as absent
// (`e?.SupersededChain?.Count ?? -1` answered -1 where the `.` spelling
// answers 0). The carrier is untouched — there is still no carrier, and so
// still nothing to lend, for an exception that superseded nothing.
extern "C" void* bz_exc_superseded_borrow(void* exc) {
    if (!exc) return bz_array_empty();
    std::lock_guard<std::mutex> lk(g_bz_exc_supchain_mtx);
    bz_exc_supchain_t* c = bz_exc_supchain_live(exc);
    if (!c) return bz_array_empty();
    c->lent = true;
    return &c->arr;
}

// fix #10000 (§7.5 / §31.4, v0.361): the reader behind `e.CauseChain` — the
// counterpart of bz_exc_superseded_borrow for the CAUSE chain.
//
// §31.4 declares `CauseChain: Array<ExceptionInfo>` — a NON-NULLABLE property
// — "empty when no cause", so the empty chain is the EMPTY ARRAY, not an
// absent value. The snapshot SLOT stays null (§31.4: the empty chain "shares
// the empty-array representation, so an exception that supersedes nothing
// allocates nothing"); this reader is where that internal representation
// becomes a value. §7.5: a non-null receiver "performs the access", so
// `e?.CauseChain` yields the empty array — and the `?.` chain that follows it
// reads the chain's length (0), not an absent value.
//
// `exc` is an exception object (built-in or a user subclass of one — the
// subclass layout mirrors the header at the same offsets), or null.
extern "C" void* bz_exc_causechain_borrow(void* exc) {
    if (!exc) return bz_array_empty();
    void* chain = nullptr;
    memcpy(&chain, (uint8_t*)exc + BZ_EXC_CAUSE_OFFSET, sizeof(void*));
    return chain ? chain : bz_array_empty();
}

// fix #3261 (§31.2 / §31.4, v0.357): the SUPERSEDEDCHAIN record-before-drop
// append.
//
// §31.2: "At the instant of supersession … and before the superseded exception
// is disposed … the runtime appends to the SUPERSEDING exception's
// `SupersededChain`: first, in order, every entry of the superseded exception's
// own `SupersededChain`, and then, last, an `ExceptionInfo` snapshot of the
// superseded exception itself — its type name, `Message`, and `StackTrace`."
// §31.4: "`SupersededChain` carries an `ExceptionInfo` snapshot of every
// exception this exception SUPERSEDED … chronologically, earliest-superseded
// first."
//
// THE ORDER. The appended block is `superseded.ownChain ++ [snapshot(superseded)]`,
// and the result is `superseding.ownChain ++ appended`. Because the SUPERSEDED
// exception's own chain is carried over first, a chain of supersessions reads
// earliest-first at every depth: E3 supersedes E2 supersedes E1 gives
// E3 = [snap(E1), snap(E2)].
//
// THE TYPE NAME. Read from the superseded exception's own type descriptor
// (bz_exc_type_name: the qualified name every compiler-generated descriptor
// carries one past its null terminator) — the SAME channel the `(message,
// cause)` snapshot uses (`emitExcCauseSnapshot`). The supersession site does
// not know the superseded exception's STATIC type (a call-propagated exception
// has no static type at all), and the descriptor is reached through the
// object alone. fix #3302: it used to be read through the virtual `ToString`
// (vtable slot 3), which §31.4 now makes the full RENDERING; a user override
// was CALLED here and its rendering became the `TypeName` (#8634's deviation,
// which the descriptor channel ends for both chains).
//
// THE APPEND IS BEST-EFFORT (§31.2's explicit exception to §17.7's fatal
// allocation rule): "the recording is diagnostic machinery, and a failed
// diagnostic allocation must not convert a diagnosable supersession into a
// process abort — so growing the carrier array or copying the strings, where it
// cannot be satisfied, silently drops the entry and the supersession proceeds
// exactly as without this rule". Hence this helper allocates with `calloc`
// directly (NOT `bz_array_alloc_count_n`, which TERMINATES on failure) and
// returns silently when the allocation cannot be satisfied.
//
// SELF-SUPERSESSION (§31.2) records nothing: "where the superseding and the
// superseded exception are the SAME INSTANCE … no entry is appended and the
// chain is unchanged".
extern "C" void bz_exc_superseded_append(void* superseding, void* superseded) {
    if (!superseding || !superseded) return;
    // §31.2 "Self-supersession records nothing".
    if (superseding == superseded) return;
    // fix #3302 (§31.2 / §31.4, v0.360): the snapshot's TYPE NAME is the
    // superseded exception's qualified type name, read from its own type
    // descriptor (bz_exc_type_name) — no longer through the virtual
    // `ToString` (vtable slot 3), which is now §31.4's RENDERING (the type
    // name, the message and both chains) or a user override. §31.2 records
    // "its type name", not its rendering. The name is a descriptor literal
    // (sentinel refcount), so adopting it below is the no-op it always was.
    void* typeName = bz_exc_type_name(superseded);
    void* message = nullptr;
    memcpy(&message, (uint8_t*)superseded + BZ_EXC_MSG_OFFSET, sizeof(void*));
    void* empty = bz_rt_empty_string();
    // The `ToString` result is the CALLER's: a `string` return is an owned
    // result (+1), so the snapshot ADOPTS it rather than retaining it a second
    // time. Retaining it leaked one reference per supersession whenever the
    // result was a fresh string — a user override such as `"X-" + Message`
    // (review r42-rev-m13-3261 F2: 400 allocations over 200 loops). A
    // type-name literal (the §8.5 default, every built-in thunk) carries the
    // sentinel refcount, so adopting it is the no-op it always was. `Message`
    // is a borrowed field read, so it IS retained (below, once the entry has a
    // slot to live in).
    void* tn = typeName ? typeName : empty;
    void* mg = message ? message : empty;

    std::lock_guard<std::mutex> lk(g_bz_exc_supchain_mtx);
    // The superseded exception's own chain (its earlier losses) — carried over
    // FIRST, then the superseded exception's own snapshot.
    bz_exc_supchain_t* own = bz_exc_supchain_live(superseded);
    int64_t ownCount = own ? own->arr.count : 0;
    // The superseding exception's chain so far — the new entries go AFTER it.
    bz_exc_supchain_t* head = bz_exc_supchain_head(superseding);
    bz_exc_supchain_t* cur = head && !head->cleared ? head : nullptr;
    int64_t curCount = cur ? cur->arr.count : 0;
    int64_t total = curCount + ownCount + 1;
    // Best-effort allocation (§31.2): a failure drops the entry, silently. The
    // adopted `ToString` result has no entry to live in then, so it is
    // released here.
    auto* next = (bz_exc_supchain_t*)calloc(1, sizeof(bz_exc_supchain_t));
    if (next)
        next->arr.data = calloc((size_t)total, sizeof(bz_excinfo_t));
    if (!next || !next->arr.data) {
        free(next);
        bz_string_release(tn);
        return;
    }
    next->arr.vtable   = (void*)bz_array_vtable;   // §8.2: runtime type identity
    next->arr.kind     = BZ_RUNTIME_KIND_ARRAY;
    next->arr.capacity = total;
    next->arr.count    = total;
    auto* elems = (bz_excinfo_t*)next->arr.data;
    int64_t w = 0;
    // 1. the superseding exception's own entries (unchanged, in order), then
    // 2. the superseded exception's OWN SupersededChain entries (§31.2:
    //    "first, in order, every entry of the superseded exception's own
    //    SupersededChain"). Each copy takes its own reference to the strings,
    //    so the source carrier keeps its own whatever becomes of it.
    for (bz_exc_supchain_t* from : {cur, own}) {
        if (!from) continue;
        auto* src = (bz_excinfo_t*)from->arr.data;
        for (int64_t i = 0; i < from->arr.count; i++) {
            void* st = src[i].stackTrace ? src[i].stackTrace : empty;
            bz_string_retain(src[i].typeName);
            bz_string_retain(src[i].message);
            bz_string_retain(st);
            elems[w].typeName   = src[i].typeName;
            elems[w].message    = src[i].message;
            elems[w].stackTrace = st;
            w++;
        }
    }
    // 3. and LAST, the snapshot of the superseded exception itself.
    bz_string_retain(mg);
    elems[w].typeName   = tn;
    elems[w].message    = mg;
    elems[w].stackTrace = empty;   // §31.4 stub — "" pre-debug-info
    // Install the new carrier. The one it replaces is freed only if no borrow
    // of its array was ever handed out; a lent one — and a head that an
    // owner's re-raise already cleared — is retired behind the new carrier
    // and lives until the exception's terminal reclaim (see the carrier's
    // comment above: a borrow held across this append stays valid).
    if (cur && !cur->lent) {
        next->retired = cur->retired;
        bz_exc_supchain_set_head(superseding, next);
        bz_exc_supchain_free(cur);
    } else {
        if (head) head->cleared = true;
        next->retired = head;
        bz_exc_supchain_set_head(superseding, next);
    }
}

// §31.2 (v0.357): "The chain is per raise, not per instance: when an owner
// re-raises one of those instances into the in-flight slot, its
// `SupersededChain` is cleared first, so it records only the supersessions of
// the raise being reported." Called BEFORE the instance enters the in-flight
// slot, so a supersession of this raise appends onto an empty chain: directly
// by the codegen at the cached-TIE re-raise sites, and through
// bz_task_fault_reraise_clear at a task's LATER `await` / `.Result` re-raise
// of its fault (the first one keeps the async body's own record; #8640).
// Not called for a bare `throw;` (§31.2: "is not such a raise ... and
// preserves the chain").
//
// THE OLD ARRAY IS NOT FREED WHILE IT CAN BE BORROWED. A handler that read
// `e.SupersededChain` before this re-raise may still hold that borrow (a
// local, a `for` loop over the chain), and the re-raise does not end it. So a
// lent head is only MARKED cleared: it reads as the empty chain from here on,
// and its array stays alive until the exception's terminal reclaim. A head
// nobody read is freed now, and the slot falls back to the carriers retired
// behind it (all cleared), or to null.
extern "C" void bz_exc_superseded_clear(void* exc) {
    if (!exc) return;
    std::lock_guard<std::mutex> lk(g_bz_exc_supchain_mtx);
    bz_exc_supchain_t* head = bz_exc_supchain_head(exc);
    if (!head || head->cleared) return;
    if (head->lent) {
        head->cleared = true;
        return;
    }
    bz_exc_supchain_set_head(exc, head->retired);
    bz_exc_supchain_free(head);
}

// §31.4/#811/#1389: reclaim a CauseChain snapshot at the exception object's
// TERMINAL reclaim (immediately before the object's own block is freed) —
// called from the codegen `emitDisposeAndReclaim` reclaim site
// (LlvmBackend_Disposal.cpp), never from the shared vtable Dispose
// (bz$exDisposeMsg). An exception object has several disposal/reclaim paths
// (catch-arm dispose, scope-end dispose, async fault propagation) that are
// not one idempotent site; earlier work tried freeing CauseChain@24 from the
// shared Dispose (mirroring how it releases Message/ParamName) and hit a
// use-after-free — a still-borrowed (not-yet-reclaimed) exception's
// CauseChain can be read (as a `cause`'s `nested` chain, via
// bz_exc_causechain_link below) AFTER its own Dispose has already dispatched
// on some path, so freeing it there raced that read. The reclaim site is
// different: ownership discipline runs it EXACTLY ONCE per object, strictly
// after every live borrow/read has concluded, so it cannot race an in-flight
// read.
//
// WHAT CARRIES THE SLOT. `excVtableTable` is the same null-terminated
// built-in-exception vtable table bz_unhandled_exception gates on: a directly
// constructed built-in exception's vtable is one of these. A USER subclass of
// a built-in exception (§31.4) carries the SAME §31.4 header (its layout
// mirrors Message@8/InnerException@16/CauseChain@24/ParamName@32/
// SupersededChain@40 via hasBuiltinExceptionBase in classStruct), but its
// vtable is vt$<C>, which is
// NOT in excVtableTable — so the vtable-identity gate alone skipped it and its
// CauseChain leaked (issue #2989/#2979). The compiler already records that
// header-bearing fact in the type's descriptor chain: vtable[0] is td$<C>, a
// null-terminated array of the type and every ancestor, and setupBuiltinExceptions
// appends the built-in exception ancestor descriptors (btd$Exception, …) for
// exactly these classes — the SAME chain emitIsA walks for `o is Exception`.
// `excDescTable` is that built-in exception descriptor set; when the vtable is
// not a direct built-in, walk obj's descriptor chain and reclaim iff some
// ancestor is a built-in exception descriptor. This is the one authority the
// language already uses for the type test, not a second derivation; the
// offset-24 read stays gated behind it. Reading vtable[0] here is safe because
// emitDynamicDispose (run immediately above this call, LlvmBackend_Disposal.cpp)
// already dispatched vtable[2], i.e. obj[0] is a CG35-itable vtable whose [0]
// is its td$ descriptor — true of every class/box that reaches this site.
// The pure-runtime vtable-Dispose-then-free reclaim sites that bypass codegen
// (bz_dispose_class_obj, bz_domain_spawn's DomainFaultedException wrap) reach
// this same reclaim through bz_exc_reclaim_causechain_registered below, which
// supplies the tables from the program-start registration instead of from a
// codegen-emitted argument they have no access to (issue 2330).
extern "C" void bz_exc_reclaim_causechain(void* obj, void** excVtableTable,
                                          void** excDescTable) {
    if (!obj) return;
    void* vtable; memcpy(&vtable, obj, sizeof(void*));
    // A null vtable cannot be a built-in exception, and the descriptor walk
    // below would dereference it. The codegen reclaim site never passes one
    // (every object reaching it is CG35-itable-headed), but the runtime sites
    // added for issue 2330 explicitly tolerate a null vtable
    // (bz_dispose_class_obj guards its own Dispose dispatch on it), so the
    // guard belongs here rather than at each caller.
    if (!vtable) return;
    bool builtinExc = false;
    if (excVtableTable)
        for (void** p = excVtableTable; *p; ++p)
            if (*p == vtable) { builtinExc = true; break; }
    if (!builtinExc && excDescTable) {
        // §31.4/#2989: obj's vtable is vt$<C> (a user subclass) or a non-class
        // object. vtable[0] is td$<C>, a null-terminated ancestor-descriptor
        // array; reclaim iff a built-in exception descriptor is among them.
        void* desc; memcpy(&desc, vtable, sizeof(void*));
        if (desc) {
            for (void** d = (void**)desc; *d; ++d) {
                for (void** p = excDescTable; *p; ++p)
                    if (*d == *p) { builtinExc = true; break; }
                if (builtinExc) break;
            }
        }
    }
    if (!builtinExc) return;
    // fix #3261 (§31.2 / §31.4, v0.357): the SupersededChain slot @40 is
    // reclaimed HERE too, by the same discipline and at the same site: it is a
    // heap array of retained strings owned by the exception object, and for
    // every instance that IS reclaimed this site runs exactly once, strictly
    // after every live borrow/read has concluded. That is what makes it the
    // one place a LENT array may be freed: the current carrier and every
    // carrier retired behind it (the arrays a borrow may have been reading
    // across an append or an owner's re-raise) go together.
    //
    // NOT for a RUNTIME-OWNED instance (the §22.7 cached
    // TypeInitializationException). That one is never reclaimed, yet it
    // reaches this site at the end of EVERY handling of it: it has no hold
    // entry, so bz_exc_end_handling answers "dispose" each time and only the
    // block's free is skipped (emitReclaimBlock). A handling that ends is not
    // the last one — a catch arm that touches the failed type again inside its
    // body nests a second handling of the same instance, and the outer arm may
    // hold a borrow of the chain across it. Freeing here freed that borrow
    // (MEASURED: heap-use-after-free, freed by this function, in the
    // cached-TIE row of the #3261 suite). So its carriers stay with it: an
    // unlent one is freed by the next re-raise's clear or the next append, a
    // lent one is kept for the life of the process.
    if (!bz_exc_is_runtime_owned(obj)) {
        bz_exc_supchain_t* supChain = nullptr;
        {
            std::lock_guard<std::mutex> lk(g_bz_exc_supchain_mtx);
            supChain = bz_exc_supchain_head(obj);
            bz_exc_supchain_set_head(obj, nullptr);
        }
        while (supChain) {
            bz_exc_supchain_t* older = supChain->retired;
            bz_exc_supchain_free(supChain);
            supChain = older;
        }
    }
    void* chain;
    memcpy(&chain, (uint8_t*)obj + BZ_EXC_CAUSE_OFFSET, sizeof(void*));
    if (!chain) return;
    auto* arr = (bz_array_t*)chain;
    auto* elems = (bz_excinfo_t*)arr->data;
    for (int64_t i = 0; i < arr->count; i++) {
        bz_string_release(elems[i].typeName);
        bz_string_release(elems[i].message);
        bz_string_release(elems[i].stackTrace);
    }
    free(arr->data);
    free(arr);
    // §28.2 exactly-once: null the slot after reclaiming it. Every caller frees
    // (or quarantines) the object immediately after this call, so the slot is
    // already unreachable in practice — but with the runtime sites of issue 2330
    // now sharing this reclaim, "exactly once" should not rest on each caller's
    // ordering: a second call on the same object returns at the `!chain` guard
    // above rather than double-freeing.
    void* null_chain = nullptr;
    memcpy((uint8_t*)obj + BZ_EXC_CAUSE_OFFSET, &null_chain, sizeof(void*));
}

// issue 2330 / §30.9 / §31.4: the built-in exception vtable + descriptor tables,
// registered once by the generated main prologue (emitMainStaticInitPrologue,
// LlvmBackend_Setup.cpp) before any user code runs.
//
// WHY A REGISTRATION rather than an argument. The codegen reclaim site passes
// these tables directly, because it is emitting code and has them in hand. The
// pure-runtime reclaim sites (bz_dispose_class_obj and bz_domain_spawn's
// DomainFaultedException wrap, bezel_runtime_concurrency.cpp) run inside task
// continuations with no codegen-supplied argument to carry them — which is
// exactly why they were left out of the original fix and leaked. Registering
// the tables at program start is the mechanism this runtime already uses for
// the same problem: bz_ser_exc_vtable_init (bezel_runtime.h) hands the
// SerializationException vtable to the runtime from the same prologue so
// bz_ser_throw can build a well-formed exception. This follows that precedent
// rather than inventing a second one.
//
// Both tables are module-level constants with program lifetime, and the
// registration runs on the main thread before any task or domain can spawn, so
// the later reads (which are the only other accesses) never race the write.
// btd$<name> is LinkOnceODR — one canonical address per type across modules —
// so the single registered descriptor table is authoritative program-wide.
static void** g_bz_exc_vtable_table = nullptr;
static void** g_bz_exc_desc_table = nullptr;

extern "C" void bz_exc_tables_init(void** excVtableTable, void** excDescTable) {
    g_bz_exc_vtable_table = excVtableTable;
    g_bz_exc_desc_table = excDescTable;
}

// The registered-table entry point for the pure-runtime reclaim sites. Before
// the tables are registered (or in a program whose entry point never ran) both
// are null, and bz_exc_reclaim_causechain's gates then reclaim nothing — the
// pre-issue-2330 behaviour, never a wrong free.
extern "C" void bz_exc_reclaim_causechain_registered(void* obj) {
    bz_exc_reclaim_causechain(obj, g_bz_exc_vtable_table, g_bz_exc_desc_table);
}

// Write a bz_string's UTF-8 bytes to `f` (nothing for a null / empty string).
static void bz_rt_fput_bzstring(void* s, FILE* f) {
    if (!s) return;
    char* data; int64_t len;
    memcpy(&data, (uint8_t*)s, sizeof(void*));         // data @ 0
    memcpy(&len,  (uint8_t*)s + 8, sizeof(int64_t));   // len  @ 8
    if (data && len > 0) fwrite(data, 1, (size_t)len, f);
}

static int64_t bz_rt_strlen(void* s) {
    if (!s) return 0;
    int64_t len; memcpy(&len, (uint8_t*)s + 8, sizeof(int64_t));
    return len;
}

// ── §31.4 (v0.357): the exception's QUALIFIED TYPE NAME ─────────────────────
//
// The TYPE DESCRIPTOR an object's vtable carries (vtable[0] = td$<C>) is a
// null-terminated array of the type and its ancestors:
//
//     [ td$C, td$Base…, null ]
//
// and, appended AFTER that terminator, the type's OWN qualified name — the
// stdlib §2.13 `Type.FullName` rendering ("System.FormatException",
// "MyModule.MyError"):
//
//     [ td$C, td$Base…, null, "<qualified name>" ]
//
// WHY IT LIVES HERE. §31.4's `ToString()` rendering must contain "the
// receiver's qualified type name", and §33.3's uncaught report must print the
// exception's type — and §33.3's report is explicitly NOT "defined as a call
// to `ToString()`" (§31.4 says so of §33.3, §32.8 and §22.13 alike). So the
// name has to be readable from the OBJECT ALONE, independently of the virtual
// ToString slot: the descriptor is the one per-type structure every object
// reaches through its own vtable, in the object's own module, so the lookup
// below is correct across a module boundary (a library module's exception
// class keeps its own descriptor and its own name).
//
// The walks that answer `o is T` (the codegen's emitIsA) and the runtime's own
// header-bearing test (bz_exc_reclaim_causechain) stop AT the null, so the
// appended name is invisible to them.
//
// The one caller discipline: this reads ONE PAST the descriptor's null
// terminator, so it is only sound for a COMPILER-GENERATED descriptor (every
// class and interface the compiler emits). The runtime-owned descriptors
// (bz_cts_desc, bz_sb_desc, bz_mutex_desc) are two-element
// [self, null] arrays with no name — but no EXCEPTION object ever carries one
// (an exception is always a class instance), and both callers below are
// reached only with an exception.
extern "C" void* bz_exc_type_name(void* obj) {
    if (!obj) return nullptr;
    void* vtable; memcpy(&vtable, obj, sizeof(void*));
    if (!vtable) return nullptr;
    void* desc; memcpy(&desc, vtable, sizeof(void*));
    if (!desc) return nullptr;
    void** d = (void**)desc;
    size_t i = 0;
    while (d[i]) i++;          // the null terminator ends the ancestor chain
    return d[i + 1];           // the name, one past it
}

// ── §31.4 (v0.357): the exception's ToString() RENDERING ────────────────────
//
// A conforming rendering contains (§31.4):
//   * the receiver's QUALIFIED TYPE NAME — always;
//   * the receiver's `Message`, when it is non-empty;
//   * every entry of the receiver's `CauseChain`, in that chain's order
//     (outermost cause first), each entry rendering its `ExceptionInfo`'s
//     `TypeName` and its `Message` when that is non-empty;
//   * every entry of the receiver's `SupersededChain`, in that chain's order
//     (earliest-superseded first), rendered BESIDE the causes rather than
//     merged with them.
// Nothing else is rendered: neither the receiver's `StackTrace` nor an
// entry's, and not `TypeInitializationException.InnerException`.
//
// The ARRANGEMENT is implementation-defined, subject to exactly two
// requirements: the qualified type name appears in every rendering, and a
// non-empty `CauseChain` is distinguishable from a non-empty
// `SupersededChain`. This one renders
//
//     <QualifiedTypeName>[: <Message>]
//     [\nCaused by: <CauseTypeName>[: <CauseMessage>]]*
//     [\nSuperseded by: <SupersededTypeName>[: <SupersededMessage>]]*
//
// — one line for the receiver, then a line per chain entry, each chain's
// prefix naming the chain it belongs to (so the two chains are never
// confusable).
//
// The `SupersededChain` is the receiver's CURRENT chain (the carrier in the
// slot at byte 40, read as bz_exc_superseded_borrow reads it, see the
// carrier's comment above), so the rendering of a superseding exception names
// what it superseded (§31.2's record-before-drop append). The chain lock is
// held for the whole rendering: the entries' strings belong to the carrier,
// and another thread's clear must not retire-and-free it under the copy. No
// user code runs under the lock (the rendering only copies code points).
extern "C" void* bz_exc_tostring(void* exc) {
    if (!exc) return bz_rt_empty_string();
    std::lock_guard<std::mutex> lk(g_bz_exc_supchain_mtx);
    bz_exc_supchain_t* supCarrier = bz_exc_supchain_live(exc);
    void* superseded = supCarrier ? (void*)&supCarrier->arr : nullptr;
    void* name = bz_exc_type_name(exc);
    if (!name) name = bz_rt_empty_string();
    void* message; memcpy(&message, (uint8_t*)exc + BZ_EXC_MSG_OFFSET,
                           sizeof(void*));
    void* chain; memcpy(&chain, (uint8_t*)exc + BZ_EXC_CAUSE_OFFSET,
                        sizeof(void*));

    // The two separators are process-lifetime sentinels: they are never
    // released (the rendering copies their code points into a fresh string).
    static void* kColon = nullptr;
    static void* kCausedBy = nullptr;
    static void* kSupersededBy = nullptr;
    if (!kColon) kColon = bz_string_from_utf8z(": ");
    if (!kCausedBy) kCausedBy = bz_string_from_utf8z("\nCaused by: ");
    if (!kSupersededBy) kSupersededBy = bz_string_from_utf8z("\nSuperseded by: ");

    // Count the parts first: the receiver's name, the message pair, and four
    // per chain entry (the prefix, the type name, and — when the entry's
    // message is non-empty — the separator and the message).
    int64_t nparts = 1;
    if (bz_rt_strlen(message) > 0) nparts += 2;
    int64_t nchain = 0;
    if (chain) nchain = ((bz_array_t*)chain)->count;
    int64_t nsuper = 0;
    if (superseded) nsuper = ((bz_array_t*)superseded)->count;
    for (int64_t i = 0; i < nchain + nsuper; i++) nparts += 4;

    void* partsArr = bz_array_alloc_count_n(sizeof(void*), nparts);
    void** parts = (void**)((bz_array_t*)partsArr)->data;
    int64_t k = 0;
    parts[k++] = name;
    if (bz_rt_strlen(message) > 0) {
        parts[k++] = kColon;
        parts[k++] = message;
    }
    if (chain) {
        auto* arr = (bz_array_t*)chain;
        auto* elems = (bz_excinfo_t*)arr->data;
        for (int64_t i = 0; i < arr->count; i++) {
            parts[k++] = kCausedBy;
            parts[k++] = elems[i].typeName ? elems[i].typeName : bz_rt_empty_string();
            if (bz_rt_strlen(elems[i].message) > 0) {
                parts[k++] = kColon;
                parts[k++] = elems[i].message;
            }
        }
    }
    if (superseded) {
        auto* arr = (bz_array_t*)superseded;
        auto* elems = (bz_excinfo_t*)arr->data;
        for (int64_t i = 0; i < arr->count; i++) {
            parts[k++] = kSupersededBy;
            parts[k++] = elems[i].typeName ? elems[i].typeName : bz_rt_empty_string();
            if (bz_rt_strlen(elems[i].message) > 0) {
                parts[k++] = kColon;
                parts[k++] = elems[i].message;
            }
        }
    }
    // The parts array is this function's own scratch: the rendering copies the
    // parts' CODE POINTS into a fresh string (§4.6's width rule), so the
    // array and its storage are released here.
    //
    // The array's COUNT is the number of parts actually filled (`k`), not the
    // capacity the allocation reserved: a chain entry with an EMPTY message
    // contributes two parts (the prefix and its type name) and not four, so
    // the reserved capacity can exceed the fill — and a count that overstates
    // the fill would make the flattener read the unfilled (null) tail slots.
    ((bz_array_t*)partsArr)->count = k;
    void* rendered = bz_strbuilder_to_string_obj(partsArr);
    free(((bz_array_t*)partsArr)->data);
    free(partsArr);
    return rendered;
}

// per §33.3 / §22.13 (line 3845) / #1366: the runtime's interception point for
// an exception that escapes Main with no enclosing handler. Codegen emits a call
// to this from Main's top-level no-handler propagation block (in place of the
// old `ret i32 0`, which conflated abnormal termination with normal completion /
// `return 0`), passing the in-flight exception object. §33.3 (v0.163) requires
// the runtime to print the exception's type, message, stack trace, and
// CauseChain (§31.4) to stderr, then exit 70 (EX_SOFTWARE, BSD sysexits.h). The
// exact format string is implementation-defined; type/message/chain content is
// normative.
//
// fix #3302 (§33.3 / §31.4, v0.357): the report's TYPE is read from the
// object's own type descriptor (bz_exc_type_name), NOT from the virtual
// ToString (vtable slot 3). §31.4 says of this report, §32.8's FFI-boundary
// abort and §22.13's exit-time report: "each fix their own content and none is
// defined as a call to `ToString()`" — and §31.4's `ToString()` now renders
// the type name, the message AND the chains, so routing the report through it
// would print the message and the chain twice. The descriptor's own name keeps
// the report's content its own (§33.3's enumerated list) while the rendering
// lives in the member.
extern "C" void bz_unhandled_exception(void* exc, void** excVtableTable) {
    FILE* f = stderr;
    if (!exc) {  // defensive: no in-flight object (should not happen)
        fputs("Unhandled exception\n", f);
        // fix #1609 / §33.3: use _exit, not exit — see the note at the §33.3
        // exit site below (an uncaught fault leaves the scheduler pool's worker
        // threads running; exit()'s atexit/static-dtor phase can deadlock or
        // race against them, so terminate without running them).
        fflush(f);
        _exit(70);
    }
    // The Message@8 / CauseChain@24 reads have the §31.4 built-in layout only;
    // gate them on the object's vtable being one of the built-in exception
    // vtables so a user class thrown uncaught (arbitrary layout / size) is
    // reported by type name alone, never by an out-of-bounds field read.
    void* vtable; memcpy(&vtable, exc, sizeof(void*));
    bool builtinExc = false;
    if (excVtableTable) {
        for (void** p = excVtableTable; *p; ++p)
            if (*p == vtable) { builtinExc = true; break; }
    }
    // The type name — every class instance carries it in its own descriptor.
    void* typeName = bz_exc_type_name(exc);

    fputs("Unhandled exception", f);
    if (bz_rt_strlen(typeName) > 0) { fputs(": ", f); bz_rt_fput_bzstring(typeName, f); }
    if (builtinExc) {
        void* message; memcpy(&message, (uint8_t*)exc + BZ_EXC_MSG_OFFSET,
                              sizeof(void*));
        if (bz_rt_strlen(message) > 0) {
            fputs(": ", f);
            bz_rt_fput_bzstring(message, f);
        }
    }
    fputc('\n', f);

    // §31.4 CauseChain (already snapshotted at construction) — render each record
    // outermost-cause-first. Only a built-in exception has the CauseChain slot.
    if (builtinExc) {
        void* chain;
        memcpy(&chain, (uint8_t*)exc + BZ_EXC_CAUSE_OFFSET, sizeof(void*));
        if (chain) {
            auto* arr = (bz_array_t*)chain;
            auto* elems = (bz_excinfo_t*)arr->data;
            for (int64_t i = 0; i < arr->count; i++) {
                fputs("Caused by: ", f);
                bz_rt_fput_bzstring(elems[i].typeName, f);
                if (bz_rt_strlen(elems[i].message) > 0) {
                    fputs(": ", f);
                    bz_rt_fput_bzstring(elems[i].message, f);
                }
                fputc('\n', f);
            }
        }
    }
    // fix #3261 / #8464 (§33.3 / §31.2 / §31.4, v0.357): the report's content
    // list is "the exception's type, message, stack trace, `CauseChain`, and
    // `SupersededChain`" — so the SupersededChain is printed too, BESIDE the
    // causes rather than merged with them (the two chains are independent, and
    // their orderings mean different things). The chain is runtime-populated
    // at each supersession (§31.2's record-before-drop rule), so this arm is
    // live: an exception that superseded another reports what it superseded,
    // earliest-superseded first. Before #3261 the slot did not exist and the
    // chain was always empty, so the report's omission was vacuous; it is not
    // vacuous now.
    if (builtinExc) {
        // The CURRENT chain only: a head an owner's re-raise cleared is the
        // empty chain (it stays in the slot for its borrowers, see the
        // carrier). The lock is held across the print: this is the process's
        // last act, and another thread must not retire-and-free under it.
        std::lock_guard<std::mutex> lk(g_bz_exc_supchain_mtx);
        if (bz_exc_supchain_t* chain = bz_exc_supchain_live(exc)) {
            auto* arr = &chain->arr;
            auto* elems = (bz_excinfo_t*)arr->data;
            for (int64_t i = 0; i < arr->count; i++) {
                fputs("Superseded: ", f);
                bz_rt_fput_bzstring(elems[i].typeName, f);
                if (bz_rt_strlen(elems[i].message) > 0) {
                    fputs(": ", f);
                    bz_rt_fput_bzstring(elems[i].message, f);
                }
                fputc('\n', f);
            }
        }
    }
    // fix #1609 / §33.3: terminate with _exit, NOT exit. This is the process's
    // abnormal-termination boundary for an uncaught exception. Reaching it from
    // an async Main (or any program that spawned domains) leaves the scheduler
    // pool's worker threads — and possibly the timer thread — still running: the
    // fault path completes the outer task and unwinds to `main`, but never calls
    // bz_scheduler_shutdown (that runs only on normal completion). exit() would
    // then run atexit handlers and C++ static destructors on THIS thread while
    // those worker threads are live and may hold a libc lock (malloc arena,
    // stdio) or be blocked in a system call — a deadlock (observed as a
    // multi-minute hang under load) or data race. _exit terminates immediately
    // without that teardown; stdio is flushed explicitly first so the §33.3
    // report above is not lost. Matches C++ std::terminate's abort-style exit
    // discipline for an already-failing process.
    fflush(f);
    _exit(70);
}

// fix #492 / §31.1 / §2.6: the per-thread in-flight exception pointer.
// Codegen emits ExternalLinkage references to "bz_exc" in every compiled module
// (library and main); the linker merges them all to this one definition.
// Null = no exception in flight; non-null = heap-allocated exception object.
// The symbol name is "bz_exc" (valid C identifier, extern "C" suppresses
// C++ name mangling). The previous per-module name "bz$exc" was InternalLinkage
// (BSS) — the $ was invisible externally and is dropped now that the symbol is
// external.
//
// fix #704 / §30.14: made thread_local so each domain worker thread has its own
// independent exception slot.  Before this fix, two concurrent Domain.Spawn
// workers racing on the single process-wide slot could clobber each other's
// in-flight exception: one worker's "bz_exc = nullptr" cleared the other's
// just-thrown exception, causing lost faults or incorrect fault detection.
// C++ allows extern "C" thread_local; the symbol name "bz_exc" is preserved so
// generated-code references that go through bz_exc_addr() still access the
// correct per-thread slot.  Single-domain / single-thread programs are
// unaffected: one TLS slot per thread behaves identically to the old single
// global in the one-thread case.
extern "C" thread_local void* bz_exc = nullptr;

// fix #704: bz_exc_addr() returns a pointer to the calling thread's bz_exc TLS
// slot.  Codegen emits `call ptr @bz_exc_addr()` followed by a load or store
// through the returned pointer, rather than referencing bz_exc as a TLS
// GlobalVariable.  This avoids the LLVM ORC JIT incompatibility: the JIT
// generates emulated-TLS code (looking for "__emutls_v.bz_exc") for any
// thread_local GlobalVariable, but the host process only exports the real TLS
// symbol "bz_exc".  Since bz_exc_addr() is a plain extern "C" function, the
// JIT resolves it via DynamicLibrarySearchGenerator and calls into the runtime,
// which then accesses the real TLS slot directly.
extern "C" void** bz_exc_addr() { return &bz_exc; }

// fix #713: return the g_current_domain value for the calling thread.
// Used by tests to verify domain_drain sets the tracker; not called from
// generated code.  Returns a void* (opaque handle) — tests compare with
// domain pointers obtained from bz_domain_spawn's join_task->domain, but
// more directly we expose it as void* to avoid exposing bz_domain_t.
// per stdlib §6.8 (Domain): Domain.Spawn attaches work to a per-domain
// runtime context; the per-thread current-domain pointer is the §30.13
// serial-per-domain dispatch carrier (see concurrency.cpp's bz_domain_t
// and `g_current_domain`).
extern "C" void* bz_current_domain_ptr() { return (void*)g_current_domain; }
