// bezel_runtime_collections.cpp — arrays, dictionaries, linked lists, Random, array/LINQ enumerators, GroupBy, Buffer<T>.
// Split from bezel_runtime.cpp per #1414 stage 2 (behavior-preserving motion).
#include "bezel_runtime_internal.hpp"

// fix #4748 / stdlib §4.4 (v0.307): thread-local sort-in-progress tracking.
// Approach: during bz_array_sort_closure, any structural mutator (Add/RemoveAt/
// InsertAt/Clear) calls longjmp to escape back. bz_array_sort_closure uses
// setjmp to catch this, and after std::sort returns, checks the flag and
// throws InvalidOperationException so the Bezel landing pad catches it.
#include <csetjmp>
#include <new>
thread_local void*  bz_sort_in_progress_arr = nullptr;  // null = no sort in progress
thread_local bool   bz_sort_mutation_attempted = false;  // true = mutation during sort
thread_local std::jmp_buf* bz_sort_jmp_buf = nullptr;   // non-null = jump target

// fix #4748 / stdlib §4.4: the InvalidOperationException vtable, registered at program
// startup via bz_ioe_vtable_init. Used by bz_throw_invalid_operation and the shim's
// catch block to allocate a well-formed exception object.
void* bz_ioe_vtable = nullptr;

// ---------------------------------------------------------------------------
// fix #3026 (spec §28.2 / §28.9 / §8.1, stdlib §4.1 / §4.6-§4.9, v0.240):
// the polymorphic collection-interface dispose dispatcher. The dispose chain
// in LlvmBackend_Calls2.cpp's `isCollectionInterfaceName` arm (IReadOnlyCollection<T>
// / ICollection<T> / IOwningCollection<T>) emits a call to this helper
// instead of a single bz_*_free: the static type erases which concrete
// backing the runtime value holds, and the three backings have incompatible
// structs (bz_array_t / bz_llist_t / bz_dict_t). Each struct carries a
// `kind` field (see the BZ_RUNTIME_KIND_* constants on bz_array_t) set by
// its alloc fn; this helper reads the field and dispatches to the matching
// free. `dispose_elem` is the static-element-type disposer the caller
// computed (null for borrowing, the class-element disposer for IOwningCollection<T>)
// and is sound for every backing because bz_array_free / bz_llist_free /
// bz_dict_free all accept the same dispose_elem signature (and a null
// dispose_elem is a no-op for Set<T> where bz_dict_free does not dispose
// values).
//
// PROBE. Every backing opens with its vtable word (bz_array_vtable /
// bz_sb_vtable since #6776; bz_llist_vtable / bz_dict_vtable since #8533), so
// the dispatch is three word-0 compares and reads nothing else. (Before #8533
// the list and the table were told apart by negative `kind` sentinels at
// offsets 48 and 88, which read past the end of any smaller block.)
//
// UNTAGGED POINTER. An untagged pointer (BZ_RUNTIME_KIND_NONE = 0, or any
// other value the probes do not match) is treated as a bounded leak —
// return without doing anything. The trade is the same one #2967/#2970
// record for the prior diagnostic-untagged positions, and the only path
// that produces an untagged pointer is fresh stack scratch the runtime
// never hands to codegen, so the no-op is defensive rather than
// observable. // per §28.9 / §28.2
// ---------------------------------------------------------------------------
// fix #6776 (§8.2, v0.340): a bz_array_t now opens with its vtable word
// (bz_array_vtable, or bz_sb_vtable for a StringBuilder's parts array), so
// the array probe is a word-0 compare; the `kind` field is no longer what
// identifies an array.
static inline bool bz_word0_is_array(void* p) {
    void* word0;
    memcpy(&word0, p, sizeof(void*));
    return word0 == (void*)bz_array_vtable || word0 == (void*)bz_sb_vtable;
}
// fix #8533 (§8.2 / §28.5, v0.357): bz_llist_t and bz_dict_t open with a
// vtable word too (bz_llist_vtable / bz_dict_vtable), so ALL THREE backings
// are identified by a word-0 compare and the offset-48 / offset-88 `kind`
// probes described above are gone: nothing is read past word 0 of a block
// whose size this helper does not know. The `kind` fields are still set by
// the allocators (they are what `bz_runtime_kind` reports) but no longer
// identify anything.
static inline bool bz_word0_is(void* p, void* vtable) {
    void* word0;
    memcpy(&word0, p, sizeof(void*));
    return word0 == vtable;
}

// fix #8118 (§28.1 / §8.1 / §15.2, v0.355): the EXPORTED form of the array
// probe above — 1 iff `obj` is non-null and its word 0 is one of the
// ARRAY-BACKED built-in vtables (bz_array_vtable / bz_sb_vtable), i.e. the
// value is a `bz_array_t`: the representation of the heap-array CLASSES
// `Array<T>` / `OwningArray<T>` (§15.2) and of a StringBuilder's parts array.
//
// It is asked by the codegen's discharge of an `owned` slot whose declared
// type is `Object` (§28.1: "`Object` is such a class type (§8.1) … here and at
// an `owned` field"), where the value's kind is not statically decidable
// (§5.1). It is DELIBERATELY narrower than `bz_obj_is_tagged_builtin`: that
// helper also answers 1 for the Mutex / CancellationTokenSource handles, and
// those must NOT take the class protocol — their vtable Dispose slot
// (`bz_mutex_obj_dispose` / `bz_cts_obj_dispose`) frees the handle ITSELF, so
// a Dispose-then-reclaim discharge would free it twice. The runtime's kind
// dispatcher (`bz_runtime_dispose`) is no help either: it answers only for
// the three collection backings.
extern "C" int32_t bz_obj_is_array(void* obj) {
    if (!obj) return 0;
    return bz_word0_is_array(obj) ? 1 : 0;
}

// #2615 (§36.7, §41.1, v0.387): the declared interface knows neither the backing
// nor who owns the elements: an `ICollection<string>` can hold a `Set<string>`,
// whose strings are the table's keys, and an `IReadOnlyCollection<C>` an
// `OwningArray<C>`. The value's own record (#2608, #8533) decides, and
// `dispose_elem`, which the static element type gives, serves a value without one.
static void bz_llist_free_recorded(void* listp, void (*dispose_elem)(void*));
static void bz_dict_free_recorded(void* dp);

extern "C" void bz_runtime_dispose(void* p, void (*dispose_elem)(void*)) {
    if (!p) return;
    if (bz_word0_is_array(p)) {
        auto* recorded = ((bz_array_t*)p)->elem_disposer;
        bz_array_free(p, recorded ? recorded : dispose_elem);
        return;
    }
    if (bz_word0_is(p, (void*)bz_llist_vtable)) {
        bz_llist_free_recorded(p, dispose_elem);
        return;
    }
    if (bz_word0_is(p, (void*)bz_dict_vtable)) {
        bz_dict_free_recorded(p);
        return;
    }
    // untagged — bounded leak (see header).
}

extern "C" int64_t bz_runtime_kind(void* p) {
    if (!p) return BZ_RUNTIME_KIND_NONE;
    if (bz_word0_is_array(p)) return BZ_RUNTIME_KIND_ARRAY;
    if (bz_word0_is(p, (void*)bz_llist_vtable)) return BZ_RUNTIME_KIND_LLIST;
    if (bz_word0_is(p, (void*)bz_dict_vtable)) return BZ_RUNTIME_KIND_DICT;
    return BZ_RUNTIME_KIND_NONE;
}

// ---------------------------------------------------------------------------
// bz_array_t — dynamic array
// ---------------------------------------------------------------------------

// fix #6560 / §28.11 / §28.9 / §9.7 (v0.338): the MUTATOR half of the
// `{bz_string*, V}` Key co-ownership that `bz_array_own_str_dict_keys` records.
//
// THE RULE, restated as an invariant over the WHOLE population rather than the
// population at stamp time. #6550 recorded a stride and released `count` slots at
// free, which was correct for an array nobody had touched and wrong the moment
// anyone did. Both directions of drift were reachable from ordinary Bezel:
//
//   * GROWTH — `a1.Add(a2[0])` appended a slot holding a Key the array had never
//     retained, so the free-time walk released a reference nobody owned:
//     MEASURED `bezel: fatal: refcount over-release (string) — two releases for
//     one reference; terminating per §28.9`, process ABORTED (rc 134) on a
//     five-line program that ran to completion before #6550.
//   * SHRINKAGE — `Clear()` sets `count = 0` with no element discharge (stdlib
//     §4.4), so the free-time walk visited nothing and the retained Keys were
//     stranded: MEASURED 21000 bytes in 1200 allocations over 200 iterations of
//     a three-entry dictionary, and 14000 in 800 with distinct keys.
//
// So the invariant is not "the array co-owned what it had when it was stamped"
// — that is a property of the past, and no amount of free-time bookkeeping can
// recover it, because `Clear` has already destroyed the only record of which
// slots were owned. The invariant is:
//
//     A STAMPED ARRAY CO-OWNS EXACTLY ONE REFERENCE ON THE Key OF EVERY SLOT
//     IN [0, count).
//
// That is a property of the PRESENT, so each mutator maintains it at the point
// it changes the population: an insert TAKES a reference on the slot it adds, a
// remove or clear GIVES BACK the slot it drops. This is why the fix is the
// mutator half and not the free-time-re-derivation half: a retained-count or
// ownership BITMAP would have to be shifted by `RemoveAt`, appended to by
// `Add`, and — fatally — would have to survive `Clear`, which is precisely the
// operation that erases the information. Keeping the property implicit in
// "every slot is owned" costs no extra state and makes `Clear` fall out for
// free.
//
// WHY `Add` TAKES rather than copies the value in unchanged. §28.11's value-copy
// row says the store "copies the value in" and `Dispose()` does "no user-visible
// work" — that governs USER-VISIBLE disposal, not the refcounts §28.9 leaves
// open, and it is the same sentence `bz_array_retain_strings` already lives
// under: "an insert-built array retains at Add (codegen), a copy/materialize-
// built array retains here, so both are symmetric and release exactly their +1
// at free" (#429). `Array<string>` has always retained at `Add`; this makes a
// stamped entry array follow the identical discipline.
//
// PROVENANCE, so every other array family is untouched. The stamp is non-zero
// only when `bz_array_own_str_dict_keys` set it, which only
// `bz_lazy_to_array_str_dict_keys` calls, for a `Dictionary<string, V>` entry
// snapshot. Every helper below is a no-op at `str_key_esz == 0`, so the other
// array families are byte-for-byte unaffected — including the ones whose
// `dispose_elem` handles their own elements.

static inline bool bz_array_str_key_slot(const bz_array_t* arr, int64_t esz) {
    return arr && arr->data && esz > 0 && arr->str_key_esz == esz;
}

// Take the co-owned reference on slot `idx` (a slot this array has just gained).
// fix #8386 (§28.9 / §28.3.1 K1.6 / §28.11, v0.357): WHAT "the references a
// slot carries" means is a property of the stamp. The #6550 stamp co-owns one
// string at struct field 0 (a `DictionaryEntry<string, V>` Key). The #8386
// stamp generalizes it to an element whose embedded strings sit anywhere in
// the value — a user record with one or more `string` components, nested
// records, a choice payload — by carrying a per-element-type walk the
// compiler generated from the record's own layout (`emb_visit`, applied to
// the ADDRESS of one element; see `bz_coown_collect`). Every take and every
// give-back in this file goes through the two slot helpers below, so the two
// stamps share one discipline and cannot drift.
//
// fix #8592 (§28.9 / §28.11 *The element slot policy*, v0.357): A REFERENCE IS
// TAKEN UNLESS THE STRING IS PROVEN DEAD.
//
// THE DEFECT. The takes above were unconditional: every `Add` / `Insert` /
// indexer store into a stamped array retained every string the incoming
// element embeds. But an element VALUE is a byte copy, and a byte copy holds
// no reference of its own (§28.11's value row) — so a value can reach the
// store (a local copied from another local, a method's return value, a class
// field, an async or iterator local, a for-in variable copied to an outer
// local, a record built from a source that has since died) carrying a pointer
// whose string was already freed, typically because this very array had been
// its last owner and gave the reference back at an overwrite, a `RemoveAt` or
// a `Clear`. Retaining through it is a write into freed memory: `bezel:
// fatal: refcount over-release (string)`, or a SEGV under ASan (#8592's nine
// programs, each of which ran clean before the three co-ownership fixes
// because the store was then a byte copy that never touched the string).
//
// THE RULE. §28.11's copy slot "copies the value in", and a string held
// through the copy keeps §28.9's unbounded lifetime through every later
// mutation or disposal of the source — so a co-owner takes its reference on
// EVERY string it cannot prove dead. It skips exactly one kind: a string whose
// address the runtime has recorded as freed and not reallocated since (the
// TOMBSTONES of bezel_runtime_refcounting.cpp). §28.9 gives a string an
// unbounded lifetime for its HOLDERS; it does not make a stale copy of a
// pointer a holder, and no reference can be taken on a string that no longer
// exists. Such a string is stored exactly as it was before the stamp existed:
// byte-copied, untouched, and recorded as NOT OWNED so the give-back walk does
// not release a reference this array never took.
//
// The direction of the default is the point (the first cut of this fix took a
// reference only on a string something vouched for, and thereby stored LIVE
// strings unowned whenever nothing did: a for-in variable, a dictionary
// value, a record parameter's component — a use-after-free as soon as the
// source was cleared). A live string is never in the tombstone set, so no
// program that was sound under the unconditional takes can lose a reference.
//
// If a dead string's address has been reused by a new string, the stale
// pointer is indistinguishable from the new one; taking a reference then
// retains the new, live string and the matching give-back releases it, which
// is balanced and memory-safe (the stale slot was already unreadable).
static inline bool bz_coown_hold(void* p) {
    return bz_string_retain_unless_dead(p);
}
// Give back one reference a co-owner took with `bz_coown_hold`.
static inline void bz_coown_unhold(void* p) {
    bz_string_release(p);
}

// One mutex for the holder-block pool below (holders are bound and dropped on
// whatever thread runs the binding's scope).
static std::mutex& bz_coown_mutex() {
    alignas(std::mutex) static unsigned char buf[sizeof(std::mutex)];
    static std::mutex* m = new (buf) std::mutex();   // never destroyed: atexit
    return *m;                        // disposal still gives references back
}

// A holder's LIST of the strings it holds a reference on: a chain of
// fixed-size blocks drawn from a recycled pool (the first batch is static
// storage; a batch is never returned to the allocator, and every batch stays
// reachable from `bz_coown_batches`).
struct bz_coown_block {
    bz_coown_block* next;
    size_t n;
    void* leaf[6];
};
enum { BZ_COOWN_BATCH = 16 };
struct bz_coown_batch {
    bz_coown_batch* next;
    bz_coown_block blocks[BZ_COOWN_BATCH];
};
static bz_coown_batch bz_coown_batch0;
static bz_coown_batch* bz_coown_batches = nullptr;
static bz_coown_block* bz_coown_pool = nullptr;
// Append `p` to the list at `*head`.
static void bz_coown_list_push(bz_coown_block** head, void* p) {
    std::lock_guard<std::mutex> lk(bz_coown_mutex());
    bz_coown_block* b = *head;
    if (!b || b->n == sizeof(b->leaf) / sizeof(b->leaf[0])) {
        if (!bz_coown_pool) {
            bz_coown_batch* batch = &bz_coown_batch0;
            if (bz_coown_batches) {
                batch = (bz_coown_batch*)calloc(1, sizeof(bz_coown_batch));
                if (!batch) bz_alloc_fail("co-owner holder list");
            }
            batch->next = bz_coown_batches;
            bz_coown_batches = batch;
            for (int i = 0; i < BZ_COOWN_BATCH; i++) {
                batch->blocks[i].next = bz_coown_pool;
                bz_coown_pool = &batch->blocks[i];
            }
        }
        bz_coown_block* fresh = bz_coown_pool;
        bz_coown_pool = fresh->next;
        fresh->next = b;
        fresh->n = 0;
        *head = b = fresh;
    }
    b->leaf[b->n++] = p;
}
// Give back every reference in the list `b` and recycle its blocks.
static void bz_coown_list_giveback(bz_coown_block* b) {
    while (b) {
        for (size_t i = 0; i < b->n; i++) bz_coown_unhold(b->leaf[i]);
        bz_coown_block* next = b->next;
        std::lock_guard<std::mutex> lk(bz_coown_mutex());
        for (size_t i = 0; i < b->n; i++) b->leaf[i] = nullptr;
        b->n = 0;
        b->next = bz_coown_pool;
        bz_coown_pool = b;
        b = next;
    }
}

// The embedded strings ("leaves") of one element. The Key stamp has exactly
// one, at field 0. The #8386 stamp carries a compiler-generated walk of the
// record's own layout (`emb_visit`, applied to the ADDRESS of an element) that
// reports every embedded string pointer to `bz_coown_leaf`, which appends it
// to the collector the current thread has installed.
struct bz_coown_leaves {
    void* inl[8];
    std::vector<void*> more;
    size_t n = 0;
    void push(void* p) { if (n < 8) inl[n] = p; else more.push_back(p); n++; }
    void* at(size_t i) const { return i < 8 ? inl[i] : more[i - 8]; }
};
static thread_local bz_coown_leaves* bz_coown_leaf_sink = nullptr;
extern "C" void bz_coown_leaf(void* p) {
    if (p && bz_coown_leaf_sink) bz_coown_leaf_sink->push(p);
}
static void bz_coown_collect(void (*visit)(void*), const void* elem,
                             bz_coown_leaves& out) {
    if (!visit) {
        void* key = *(void* const*)elem;
        if (key) out.push(key);
        return;
    }
    bz_coown_leaves* saved = bz_coown_leaf_sink;
    bz_coown_leaf_sink = &out;
    visit((void*)elem);
    bz_coown_leaf_sink = saved;
}

// The strings this array stores WITHOUT owning a reference on them (see THE
// RULE above): a multiset of pointer values, created on the first such store.
// It is keyed by pointer, not by slot, so a sort, a reverse or a shift needs
// no bookkeeping, and the invariant is a count: for every string pointer `p`,
//   references this array holds on p  =  slots carrying p  -  unowned(p).
typedef std::unordered_map<const void*, int64_t> bz_coown_unowned_t;
static void bz_array_note_unowned(bz_array_t* arr, void* p) {
    if (!arr->coown_unowned) arr->coown_unowned = new bz_coown_unowned_t();
    (*(bz_coown_unowned_t*)arr->coown_unowned)[p]++;
}
static bool bz_array_consume_unowned(bz_array_t* arr, void* p) {
    auto* u = (bz_coown_unowned_t*)arr->coown_unowned;
    if (!u) return false;
    auto it = u->find(p);
    if (it == u->end()) return false;
    if (--it->second <= 0) u->erase(it);
    return true;
}
static void bz_array_forget_unowned(bz_array_t* arr) {
    delete (bz_coown_unowned_t*)arr->coown_unowned;
    arr->coown_unowned = nullptr;
}
// Take / give back the references of the strings in `leaves` for `arr`.
static void bz_array_take_leaves(bz_array_t* arr, const bz_coown_leaves& leaves) {
    for (size_t i = 0; i < leaves.n; i++) {
        void* p = leaves.at(i);
        if (!bz_coown_hold(p)) bz_array_note_unowned(arr, p);
    }
}
static void bz_array_drop_leaves(bz_array_t* arr, const bz_coown_leaves& leaves) {
    for (size_t i = 0; i < leaves.n; i++) {
        void* p = leaves.at(i);
        if (!bz_array_consume_unowned(arr, p)) bz_coown_unhold(p);
    }
}
static inline void bz_array_take_slot_refs(bz_array_t* arr, const void* slot) {
    bz_coown_leaves leaves;
    bz_coown_collect(arr->emb_visit, slot, leaves);
    bz_array_take_leaves(arr, leaves);
}
static inline void bz_array_drop_slot_refs(bz_array_t* arr, const void* slot) {
    bz_coown_leaves leaves;
    bz_coown_collect(arr->emb_visit, slot, leaves);
    bz_array_drop_leaves(arr, leaves);
}

static void bz_array_take_str_dict_key(void* arrp, int64_t idx, int64_t esz) {
    auto* arr = (bz_array_t*)arrp;
    if (!bz_array_str_key_slot(arr, esz) || idx < 0 || idx >= arr->count) return;
    char* slot = (char*)bz_array_ptr_at(arr, idx, esz);
    bz_array_take_slot_refs(arr, slot);
}

// Give back the co-owned reference on slot `idx` (a slot this array is losing).
// Null-safe: bz_string_release is a no-op on null and on a literal sentinel.
static void bz_array_drop_str_dict_key(void* arrp, int64_t idx, int64_t esz) {
    auto* arr = (bz_array_t*)arrp;
    if (!bz_array_str_key_slot(arr, esz) || idx < 0 || idx >= arr->count) return;
    char* slot = (char*)bz_array_ptr_at(arr, idx, esz);
    bz_array_drop_slot_refs(arr, slot);
}

// Give back the co-owned reference on the POINTER VALUE `key` itself rather
// than on a slot — the discharge half of a replace that must read the displaced
// Key before the copy can overwrite it. Split out from `bz_array_drop_str_dict_key`
// precisely because that helper re-derives the slot address, which a replace has
// already overwritten by the time it wants to release.
//
// fix #6560 (review `ab860a86f9a8ebce7`): the take/drop PAIR for an indexer
// store is order-SENSITIVE in a way the grow/shrink mutators are not, because
// only the store's source can ALIAS its destination. §28.11's value row makes
// the indexer-get a plain "copy out", so a value copied out of a stamped array
// — into a local, or into a second slot — carries the SAME `bz_string*` the
// source slot holds. A store whose incoming Key IS the displaced Key is then
// not "replace A with A"; it is the identity, and the two halves must cancel.
//
//   drop → memcpy → take   (the shape #6560 first shipped) is wrong here: the
//   drop drives that Key's count to 0 and FREES it, the memcpy writes the
//   now-dangling pointer back into the slot, and the take retains freed memory.
//   MEASURED on this lane's tip `0ff67af8` (reproduced independently of the
//   review that found it, via `scripts/agent_check.sh --probe --asan`):
//   `AddressSanitizer: heap-use-after-free`, READ of size 8, freed by
//   `bz_string_release` <- `bz_array_drop_str_dict_key`
//   (bezel_runtime_collections.cpp:164) <- `bz_array_set` (:279), rc=99, on
//   `arr[0] := arr[0]`, on `var e := arr[0]; arr[0] := e;`, and on the
//   `var t := arr[0]; arr[0] := arr[1]; arr[1] := t;` swap — while the
//   distinct-Key control `arr[0] := other[0]` was clean, which is why a fixture
//   set that only ever stores a DIFFERENT Key cannot see this class at all.
//   (QUOTED from the reviewing agent, not re-measured here: its generated-code
//   binaries carried `nm -D | grep -c __asan` = 182 against 0 on the parent.)
//
// THE RULE this restores is the one the stamp already states: a stamped array
// co-owns exactly one reference on the Key of every slot in [0, count). A
// replace therefore has to be ATOMIC with respect to that reference — the old
// owner must let go only once the new owner has taken, so the count never
// passes through zero on an object that is still reachable. Take-then-release
// is the only ordering with that property:
//
//   take(incoming) → memcpy → release(displaced)
//
// Self-assignment then nets to a no-op (count 1 → 2 → 1), and a genuine
// replacement still nets to one-for-one. Note the displaced pointer is read
// BEFORE the memcpy, so a store that also moves its own source (a swap's second
// half, `arr[1] := t` after `arr[0] := arr[1]`) releases the value that was
// there, not the value it just wrote — the same "read the old pointer before
// the store" rule `bz_array_set_disposing` has always used for an owning
// element's disposal (issue #388 / stdlib §4.5).
//
// fix #8592: both stamps now share ONE replace, `bz_array_replace_coown_slot`
// below, which keeps exactly this ordering.

// Give back every slot the array currently holds. Shared by the two clears and
// by the two frees, so all four discharge exactly the slots they empty.
//
// `keep_stamp` is the one difference between them. A FREE clears the stamp, so
// the array no longer claims ownership of anything and a second discharge (the
// checked `bz_array_mark_disposed` followed by `bz_array_free`) visits nothing.
// A CLEAR keeps it (fix #6557, §28.9 / §28.11, v0.357): the array lives on, its
// caller sets `count` to 0 right after this walk, so the invariant "co-owns one
// reference on every slot in [0, count)" holds vacuously — and the DISCIPLINE
// has to survive, or every element added after the `Clear` would be stored
// without its reference and the re-filled array would be back on the borrowed
// footing whose Keys die with their source (the #6557 use-after-free, one
// `Clear` later).
static void bz_array_drop_all_str_dict_keys(void* arrp, bool keep_stamp = false) {
    auto* arr = (bz_array_t*)arrp;
    if (!arr || !arr->data || arr->str_key_esz <= 0) return;
    int64_t esz = arr->str_key_esz;
    for (int64_t i = 0; i < arr->count; i++) {
        char* slot = (char*)bz_array_ptr_at(arr, i, esz);
        bz_array_drop_slot_refs(arr, slot);
    }
    // fix #8592: every slot has been given back, so no unowned mention can
    // still be outstanding; the (now empty) record goes with the slots.
    bz_array_forget_unowned(arr);
    if (!keep_stamp) {
        arr->str_key_esz = 0;
        arr->emb_visit = nullptr;    // fix #8386: the walk goes with the stamp
    }
}

// The REPLACE half of an indexer store into a stamped array, shared by the two
// indexer stores and by both stamps (fix #8386 / fix #8592). Ordering as the
// take-then-release note above requires: the incoming element's references
// are taken BEFORE the displaced element's are given back, so a self-store
// nets to nothing instead of freeing a string the slot still holds. The
// displaced element's strings are read BEFORE the copy overwrites them.
static void bz_array_replace_coown_slot(bz_array_t* arr, int64_t idx,
                                        const void* elem, int64_t esz) {
    char* slot = (char*)arr->data + idx * esz;
    bz_coown_leaves displaced;
    bz_coown_collect(arr->emb_visit, slot, displaced);
    bz_array_take_slot_refs(arr, elem);
    memcpy(slot, elem, (size_t)esz);
    bz_array_drop_leaves(arr, displaced);
}

void* bz_array_alloc(int64_t elem_size, int64_t initial_cap) {
    // §31.4: both allocations terminate on failure. The `data` check in
    // particular is load-bearing — the pre-existing code set `capacity` whether
    // or not the buffer materialized, so an OOM here handed back a header
    // claiming capacity over a NULL buffer and the first add wrote through it.
    auto* arr = (bz_array_t*)calloc(1, sizeof(bz_array_t));
    if (!arr) bz_alloc_fail("Array<T> header");
    arr->vtable = (void*)bz_array_vtable;  // fix #6776 (§8.2): identity at allocation
    arr->kind = BZ_RUNTIME_KIND_ARRAY;  // fix #3026
    if (initial_cap > 0) {
        arr->data = calloc((size_t)initial_cap, (size_t)elem_size);
        if (!arr->data) bz_alloc_fail("Array<T> backing store");
        arr->capacity = initial_cap;
    }
    return arr;
}

int64_t bz_array_len(void* arrp) {
    return arrp ? ((bz_array_t*)arrp)->count : 0;
}

// fix #10000 (§7.5 / §31.4, v0.361): the CANONICAL EMPTY ARRAY.
//
// §31.4 declares the two exception chain properties as NON-NULLABLE
// (`CauseChain: Array<ExceptionInfo>` — "empty when no cause";
// `SupersededChain: Array<ExceptionInfo>` — "empty when nothing superseded")
// and says the empty chain "shares the empty-array representation, so an
// exception that supersedes nothing allocates nothing". So the empty chain is
// a SHARED, zero-element ARRAY, not an absent value — and one process-wide
// array serves every empty chain (a per-exception empty array would allocate,
// which §31.4 forbids).
//
// The chain SLOT in the exception block stays null (§31.4's "allocates
// nothing"); the chain READERS (bz_exc_causechain_borrow /
// bz_exc_superseded_borrow) hand out this array instead, so the property's
// value is the empty ARRAY the spec declares. §7.5: a non-null receiver
// "performs the access", so `e?.CauseChain` yields the empty array and the
// `?.` chain that follows it reads the chain's length, not an absent value.
//
// IT IS A STATIC OBJECT, not a heap allocation, so its identity is a
// link-time constant: the free paths below compare against it without any
// lazy initialization (and without a race between a first read and a first
// free). It is never freed and never mutated — it has no elements, so an
// element write is out of bounds (§16.6), and the mutators of `Array<T>` are
// not reachable through a `readonly property` of type `Array<ExceptionInfo>`.
static bz_array_t g_bz_canonical_empty = {
    .vtable = (void*)bz_array_vtable,  // fix #6776 (§8.2): identity at allocation
    .kind = BZ_RUNTIME_KIND_ARRAY,      // fix #3026
};

void* bz_array_empty(void) {
    return &g_bz_canonical_empty;
}

// fix #10000 (§7.5 / §31.4, v0.361): the canonical empty array is SHARED and
// IMMORTAL — freeing it would leave every later empty-chain read dangling,
// and quarantining it (checked disposal) would make every later read see a
// disposed array. The free paths skip it; nothing else can reach it.
static bool bz_array_is_canonical_empty(void* arrp) {
    return arrp && (void*)arrp == (void*)&g_bz_canonical_empty;
}

// stdlib §4.4/§4.5: the array-backed collection's allocated capacity (#741).
int64_t bz_array_capacity(void* arrp) {
    return arrp ? ((bz_array_t*)arrp)->capacity : 0;
}

// §4.14: allocate a bz_array_t with n pre-filled (zero-initialized) slots.
// Used by `new OwningBuffer<T>(n)` so that index-assignment data[i] := v is valid
// for i in 0..<n without requiring Add() first. All n elements are calloc'd to 0.
void* bz_array_alloc_count_n(int64_t elem_size, int64_t n) {
    auto* arr = (bz_array_t*)calloc(1, sizeof(bz_array_t));
    if (!arr) bz_alloc_fail("Array<T> header");
    arr->vtable = (void*)bz_array_vtable;  // fix #6776 (§8.2): identity at allocation
    arr->kind = BZ_RUNTIME_KIND_ARRAY;  // fix #3026
    if (n > 0) {
        arr->data = calloc((size_t)n, (size_t)elem_size);
        arr->capacity = n;
        arr->count    = n;  // all slots are pre-populated (zero-valued)
    }
    return arr;
}

// fix #1762 finding R5: realloc-into-same-pointer leaks on failure — the
// canonical anti-pattern `p = realloc(p, n)` overwrites `p` with NULL, losing
// the only pointer to the original block. Use a tmp pointer.
//
// "collection growth" is named verbatim in §31.4's allocation-failure list, so
// a failed growth TERMINATES. That is also the only safe option here: this
// function returns void and its callers write immediately afterwards, so any
// non-terminating failure posture (silently not growing) would leave them
// writing past a buffer that was never grown — a heap-buffer-overflow, which
// is strictly worse than the NULL-deref crash the tmp-pointer change removed.
static void bz_array_grow(bz_array_t* arr, int64_t elem_size, int64_t min_cap) {
    int64_t new_cap = arr->capacity < 4 ? 4 : arr->capacity * 2;
    if (new_cap < min_cap) new_cap = min_cap;
    void* tmp = realloc(arr->data, (size_t)(new_cap * elem_size));
    if (!tmp) bz_alloc_fail("collection growth (Array<T> backing store)");
    arr->data = tmp;
    // Zero new entries for safety
    if (new_cap > arr->capacity) {
        memset((char*)arr->data + arr->capacity * elem_size, 0,
               (size_t)((new_cap - arr->capacity) * elem_size));
    }
    arr->capacity = new_cap;
}

// fix #4748 / stdlib §4.4: forward declaration — implementation below.
static inline void bz_throw_invalid_operation(void);

// ---------------------------------------------------------------------------
// #9543 lane B (§28.9 / §28.11, v0.361; stdlib §4.6, §4.11): the function
// VALUE slot of a `Queue<F>` / `Stack<F>` (this array) and of a
// `LinkedList<F>` (the list below) holds a reference of its own.
//
// It is the dictionary value slot's pairing (lane A, *the function VALUE slot
// of a `Dictionary`* below), one container kind over, and it gives a
// reference back by the SAME routine (`dict_fnval_giveback`), so its argument
// carries over unchanged: a slot's reference is a fresh producer's, moved in,
// or an EXTRA one, counted on the cell; an extra one is always given back,
// and one the value always had is given back only while the container has
// not LENT a value — every runtime entry point that hands an element out
// (`bz_array_get`, `bz_array_ptr_at`, a copy, a slice, a sort, a drain, the
// enumerator, `bz_llist_node_value_ptr`) records the hand-out. Codegen never
// reads either struct, so there is no other way to get a value out.
//
// What differs from the dictionary is WHERE the pairing is decided. A queue's
// storage is the ordinary `bz_array_t`, shared with every array-backed kind,
// so the pairing is a STAMP on the header (`fn_paired`), set by codegen while
// the container is still EMPTY (`bz_seq_fnval_pair`, at `new`). Every store
// into a stamped container takes an extra reference in the runtime itself
// (`bz_array_add` / `insert_at` / `set`, and the list's `add_*`), so a store
// spelling the compiler does not know still pays for its slot; a fresh
// producer's store then hands its own reference over (`bz_seq_fnval_adopt`).
// Every letting-go path of a stamped container (free, Clear, a disposing
// remove, the list's unlink) gives each slot back through the rule and
// IGNORES the disposer it was passed, so no caller can release a slot outside
// the rule. An unstamped container (a literal, a runtime-produced array,
// every non-function element) behaves exactly as before.
//
// A value MOVED OUT of a slot (`Dequeue` / `Pop`) takes the slot's reference
// with it: `bz_seq_fnval_take_out` gives the caller a reference of its own
// and the slot's back by the rule, `bz_seq_fnval_drop_out` hands a plain copy
// and gives the slot's back as a lent one, and `bz_seq_fnval_move_out` (the
// chain call `q.Dequeue()()`, whose caller releases the value right after
// the call — what it did before pairing) transfers the slot's reference.
// ---------------------------------------------------------------------------
extern "C" void bz_closure_retain(void* c);
extern "C" void bz_closure_release(void* c);
extern "C" void bz_dict_fnval_take(void* v);
static void dict_fnval_giveback(bool lent, void* v);

static inline bool seq_fn_paired(const bz_array_t* a) {
    return a && a->fn_paired;
}
// Record a hand-out of a paired container's element (idempotent; see
// `dict_lend_vals` for the relaxed-store reasoning).
static inline void seq_lend(bz_array_t* a) {
    if (!seq_fn_paired(a)) return;
    if (!__atomic_load_n(&a->fn_lent, __ATOMIC_RELAXED))
        __atomic_store_n(&a->fn_lent, (int8_t)1, __ATOMIC_RELAXED);
}
static inline bool seq_is_lent(const bz_array_t* a) {
    return __atomic_load_n(&a->fn_lent, __ATOMIC_RELAXED) != 0 ||
           __atomic_load_n(&a->fn_pins, __ATOMIC_RELAXED) > 0;
}
// The give-back of a queue / stack / list slot: lane A's dictionary rule,
// with the CONTAINER's lent state (`fn_lent` / an active `foreach` pin)
// standing for the dictionary's per-read lend. An extra reference goes
// back; a reference the value always had is kept while a copy is out.
static void seq_slot_giveback(bool containerLent, void* v) {
    dict_fnval_giveback(containerLent, v);
}
// #9543 lane C (§28.9 / §8.1, v0.361): the OBJECT pairing of an
// `Array<Object>` / `Set<Object>` (stamp value 2, `bz_seq_objfn_pair`). An
// `Object` slot may hold anything -- a class instance, a string, a box, or a
// function value's OBJECT VIEW (`bz_fnval_as_object`) -- and only the last
// holds a reference the slot can pair: every take and give-back of such a
// container tests the occupant (`bz_obj_is_fnval`), and every other occupant
// is handled exactly as on an unstamped array. Stamp 1 (lane B's function
// element) pairs every non-null occupant, as before.
static const int8_t BZ_SEQ_OBJFN_PAIRED = 2;
static inline bool seq_slot_paired(const bz_array_t* a, void* v) {
    if (!a || !v || !a->fn_paired) return false;
    if (a->fn_paired == BZ_SEQ_OBJFN_PAIRED) return bz_obj_is_fnval(v) != 0;
    return true;
}
static inline void seq_slot_take(bz_array_t* a, void* v) {
    if (seq_slot_paired(a, v)) bz_dict_fnval_take(v);
}
// Give every slot of a paired array back (the container lets them all go).
// An Object-paired array also NULLS each slot it gave back, so a disposer the
// caller runs over the remaining occupants (never a function value's) cannot
// reach it.
static void seq_giveback_all(bz_array_t* a) {
    if (!a->data) return;
    const bool lent = seq_is_lent(a);
    const bool objMode = a->fn_paired == BZ_SEQ_OBJFN_PAIRED;
    for (int64_t i = a->count - 1; i >= 0; --i) {
        void* v = ((void**)a->data)[i];
        if (!seq_slot_paired(a, v)) continue;
        seq_slot_giveback(lent, v);
        if (objMode) ((void**)a->data)[i] = nullptr;
    }
}
// #9543 lane C: an Object-paired array hands out a SLOT ADDRESS
// (`bz_array_ptr_at`), which the caller may write through as well as read
// (a span, an in-place fill, a swap) -- a store the pairing never sees. The
// array therefore stops pairing first: every slot is given back as a lent
// one (an extra reference is released, a reference the value always had is
// kept), which leaves each cell with exactly the references it would have
// had if the array had never been paired, and the array is unstamped for
// good.
static void seq_objfn_unpair(bz_array_t* a) {
    if (!a || a->fn_paired != BZ_SEQ_OBJFN_PAIRED) return;
    if (a->data)
        for (int64_t i = a->count - 1; i >= 0; --i) {
            void* v = ((void**)a->data)[i];
            if (seq_slot_paired(a, v)) seq_slot_giveback(true, v);
        }
    a->fn_paired = 0;
}

// #9543 lane C (§28.9 / §9.6, v0.361): a compare scan of an Object-paired
// container dispatches the OCCUPANT's `Equals` with the scanned item as its
// argument (`lowerObjectEquals(existing, item)`). A function value passed to a
// user `Equals` may be kept there (a field store), where the slot pairing never
// sees it, so the container is LENT first: every slot it gives back from then
// on keeps a reference the value always had (a leak, never a release). Only a
// function-value item meeting an occupant whose `Equals` may be user code
// (neither a function value nor a string) lends.
static inline bool objfn_user_eq_sees_fn(void* recv, void* other,
                                         void** vtable_table) {
    if (!recv || !other || !bz_obj_is_fnval(other) || bz_obj_is_fnval(recv))
        return false;
    return !(vtable_table && bz_obj_is_string(recv, vtable_table));
}
// The ARGUMENT side of the same hazard (§28.9 / §9.6, v0.361): the scanned
// item may be a closure LOCAL that releases its own reference at its scope
// end, and a user `Equals` that kept it then holds a pointer nothing counts.
// The call site of such a scan holds a reference of its own across the call
// (`bz_objfn_scan_begin`) and gives it back afterwards only if no user
// `Equals` saw a function value meanwhile (`bz_objfn_scan_end`); otherwise
// the reference stays with whatever the `Equals` kept (a leak, never a
// release). `bz_objfn_scan_seen` counts those sightings, per thread; every
// guarded compare (`bz_seq_objfn_scan_guard`, `dict_find_gen`) bumps it, on
// a stamped container or not.
static thread_local uint64_t bz_objfn_scan_seen = 0;
extern "C" int64_t bz_objfn_scan_begin(void* fn) {
    bz_closure_retain(fn);
    return (int64_t)bz_objfn_scan_seen;
}
extern "C" void bz_objfn_scan_end(void* fn, int64_t seen) {
    if ((uint64_t)seen == bz_objfn_scan_seen) bz_closure_release(fn);
}

// fix #10670 (§28.9 / §28.11, v0.361): the PENDING scan keep — the
// reference OF ITS OWN the call site took for an argument a built-in COMPARES
// against its occupants (`keepFnValueAtObjectScan`: a statement temp's
// reference is stolen, a local's is retained). That reference is the SLOT's
// when the member STORES the argument (the store's own take adopts it,
// `bz_dict_fnval_take`); where NOTHING is stored — a compare-only member
// (`Contains` / `ContainsKey`), a `TryAdd` on a present element or key, a
// duplicate `Add` — no store adopts it, and the call site gives it back
// after the call (`bz_objfn_scan_keep_end`). Before this the reference was
// never given back: one closure leaked per call.
//
// The give-back is conditional on no user `Equals` having seen the value
// meanwhile (`bz_objfn_scan_seen`, the same counter `bz_objfn_scan_end`
// reads): such an `Equals` may have kept the value anywhere, and the
// reference that keeps it alive is this one (the leak the argument was before
// the relief). A STACK, not a slot: a user `Equals` may itself call a
// built-in that compares.
//
// The give-back NAMES THE VALUE (`bz_objfn_scan_keep_end(fn)`), and the
// stack hands back the MOST RECENT keep of that value: the give-back of one
// call must never take back another call's keep (the nested-call shape: a
// member call inside another member call's argument). MEASURED, fix #10670:
// the positional give-back released the OUTER call's keep when the inner
// call had taken none — "refcount over-release (closure)", §28.9's fatal.
#define BZ_OBJFN_KEEP_DEPTH 16
static thread_local void* bz_objfn_keep_cell[BZ_OBJFN_KEEP_DEPTH];
static thread_local uint64_t bz_objfn_keep_seen[BZ_OBJFN_KEEP_DEPTH];
// The keep is HELD: the give-back must not release it. Two reasons, one
// consequence:
//   - a PAIRED slot took a reference of its own (`bz_dict_fnval_take`), so the
//     scan keep's reference of its own is the SLOT's (§28.11: the slot stores
//     the reference and gives it back when the slot goes away);
//   - an UNPAIRED slot took NO reference of its own (the store spelling the
//     compiler does not know), so the slot holds the CALLER's reference: the
//     caller's reference must outlive the call (giving it back would leave
//     the slot dangling — a use-after-free, #10254's family).
static thread_local uint8_t bz_objfn_keep_held[BZ_OBJFN_KEEP_DEPTH];
static thread_local int bz_objfn_keep_depth = 0;
// The scan keep took a reference of its own for `fn` (a cell or its view).
extern "C" void bz_objfn_scan_keep_take(void* fn) {
    void* c = bz_closure_base(fn);
    if (!c) return;
    if (bz_objfn_keep_depth >= BZ_OBJFN_KEEP_DEPTH) return;
    bz_objfn_keep_cell[bz_objfn_keep_depth] = c;
    bz_objfn_keep_seen[bz_objfn_keep_depth] = bz_objfn_scan_seen;
    bz_objfn_keep_held[bz_objfn_keep_depth] = 0;
    ++bz_objfn_keep_depth;
}
// Is the pending scan keep the reference of `c`? (nothing holds it yet)
static inline bool objfn_keep_pending(void* c) {
    if (!c) return false;
    for (int i = bz_objfn_keep_depth - 1; i >= 0; --i)
        if (bz_objfn_keep_cell[i] == c && !bz_objfn_keep_held[i])
            return true;
    return false;
}
// The slot holds the keep's reference (see the note above): the give-back
// must not release it.
static inline void objfn_keep_held(void* c) {
    if (!c) return;
    for (int i = bz_objfn_keep_depth - 1; i >= 0; --i)
        if (bz_objfn_keep_cell[i] == c && !bz_objfn_keep_held[i]) {
            bz_objfn_keep_held[i] = 1;
            return;
        }
}
// The call is over: give the reference back if nothing took it. The keep
// given back is the MOST RECENT one of THAT value (see the note above).
extern "C" void bz_objfn_scan_keep_end(void* fn) {
    void* c = bz_closure_base(fn);
    if (!c) return;
    for (int i = bz_objfn_keep_depth - 1; i >= 0; --i) {
        if (bz_objfn_keep_cell[i] != c) continue;
        uint64_t seen = bz_objfn_keep_seen[i];
        const bool held = bz_objfn_keep_held[i] != 0;
        // the keep is gone: the entries above it move down
        for (int j = i; j + 1 < bz_objfn_keep_depth; ++j) {
            bz_objfn_keep_cell[j] = bz_objfn_keep_cell[j + 1];
            bz_objfn_keep_seen[j] = bz_objfn_keep_seen[j + 1];
            bz_objfn_keep_held[j] = bz_objfn_keep_held[j + 1];
        }
        --bz_objfn_keep_depth;
        bz_objfn_keep_cell[bz_objfn_keep_depth] = nullptr;
        bz_objfn_keep_held[bz_objfn_keep_depth] = 0;
        if (held) return;                     // a slot holds it
        if (bz_objfn_scan_seen != seen) return;  // a user `Equals` kept it
        bz_closure_release(c);
        return;
    }
}
extern "C" void bz_seq_objfn_scan_guard(void* arrp, void* existing, void* item,
                                        void** vtable_table) {
    auto* a = (bz_array_t*)arrp;
    if (!objfn_user_eq_sees_fn(existing, item, vtable_table)) return;
    ++bz_objfn_scan_seen;
    if (a && a->fn_paired == BZ_SEQ_OBJFN_PAIRED) seq_lend(a);
}
extern "C" void bz_seq_objfn_pair(void* arrp) {
    auto* a = (bz_array_t*)arrp;
    if (!a || a->count != 0 || a->fn_paired) return;  // EMPTY and unstamped
    if (bz_array_is_canonical_empty(arrp)) return;
    a->fn_paired = BZ_SEQ_OBJFN_PAIRED;
}
extern "C" void bz_seq_fnval_pair(void* arrp) {
    auto* a = (bz_array_t*)arrp;
    if (!a || a->count != 0) return;  // only an EMPTY container is stamped
    if (bz_array_is_canonical_empty(arrp)) return;  // shared: never stamped
    a->fn_paired = 1;
}
// The store of a FRESH producer's value into a paired container: the store
// took an extra reference, and the producer's own reference becomes the
// slot's (a reference this value has always had). Unpaired: nothing was
// taken, and the producer's reference stays in the slot as before.
static void seq_fnval_adopt(void* v) {
    uint8_t* c = (uint8_t*)bz_closure_base(v);
    if (!c) return;
    // fix #10670 (§28.9 / §28.11, v0.361): the store took NO reference (the
    // member stored NOTHING: a `TryAdd` on a present element or key, a
    // duplicate `Add`), so there is no extra reference of the slot's to give
    // back here — the pending scan keep is the CALL SITE's to give back
    // (`bz_objfn_scan_keep_end`). Releasing one here would take back a
    // reference the value still has.
    if (objfn_keep_pending(c)) return;
    uint32_t* xp = (uint32_t*)(c + BZ_CLOSURE_SLOT_EXTRA_OFFSET);
    uint32_t x = __atomic_load_n(xp, __ATOMIC_RELAXED);
    while (x > 0 && x < UINT32_MAX) {
        if (__atomic_compare_exchange_n(xp, &x, x - 1, true,
                                        __ATOMIC_ACQ_REL, __ATOMIC_RELAXED)) {
            bz_closure_release(c);
            return;
        }
    }
}
extern "C" void bz_seq_fnval_adopt(void* arrp, void* v) {
    if (!seq_slot_paired((bz_array_t*)arrp, v)) {
        // fix #10670 (§28.9 / §28.11, v0.361): an UNPAIRED container's store
        // took NO reference of its own, so the slot holds the CALLER's
        // reference: the call site must not give it back (a released
        // reference would leave the slot dangling — #10254's family).
        objfn_keep_held(bz_closure_base(v));
        return;
    }
    seq_fnval_adopt(v);
}
// The store of a closure LOCAL that releases its own reference at its scope
// end (the escape walk's relief for this store): the slot's reference must
// then be one the value ALWAYS had — given back only while nothing was lent —
// never an extra one, which the rule gives back even while a copy is out
// (that copy would otherwise live on the local's reference, which is going).
// Paired: the store's extra reference is re-counted as such (no release).
// Unpaired: nothing was taken, so the slot takes a reference of its own here
// (never given back: a leak, never a release).
static void seq_fnval_relieved(bool paired, void* v) {
    uint8_t* c = (uint8_t*)bz_closure_base(v);
    if (!c) return;
    if (!paired) {
        bz_closure_retain(c);
        return;
    }
    uint32_t* xp = (uint32_t*)(c + BZ_CLOSURE_SLOT_EXTRA_OFFSET);
    uint32_t x = __atomic_load_n(xp, __ATOMIC_RELAXED);
    while (x > 0 && x < UINT32_MAX) {
        if (__atomic_compare_exchange_n(xp, &x, x - 1, true,
                                        __ATOMIC_ACQ_REL, __ATOMIC_RELAXED))
            return;
    }
}
extern "C" void bz_seq_fnval_relieved(void* arrp, void* v) {
    if (!arrp || !v) return;
    // #9543 lane C: an Object-paired array's non-function occupant: nothing.
    if (((bz_array_t*)arrp)->fn_paired == BZ_SEQ_OBJFN_PAIRED &&
        !bz_obj_is_fnval(v))
        return;
    seq_fnval_relieved(seq_fn_paired((bz_array_t*)arrp), v);
}
// `v` was just read out of slot `arrp` (by a `_tracked` read) and the slot is
// about to be removed without a give-back. The caller gets a reference of its
// OWN; the slot's goes back by the rule.
extern "C" void bz_seq_fnval_take_out(void* arrp, void* v) {
    auto* a = (bz_array_t*)arrp;
    if (!v) return;
    bz_closure_retain(bz_closure_base(v));
    if (!seq_fn_paired(a)) return;  // the slot held no reference of its own
    seq_slot_giveback(seq_is_lent(a), v);
}
// As above, but the caller keeps a PLAIN copy: the slot's reference goes
// back as a lent one (an extra reference is released, one the value always
// had is kept), and the cell remembers that a copy is out.
extern "C" void bz_seq_fnval_drop_out(void* arrp, void* v) {
    if (!seq_fn_paired((bz_array_t*)arrp) || !v) return;
    seq_slot_giveback(true, v);
}
// The reader of `v` (just read out of slot `arrp`, the slot then removed
// without a give-back) has JUST taken a reference of its own and holds it for
// every use of the value (codegen's `confirmFnSlotReadTaken` swaps the
// `drop_out` above for this): the slot's reference goes back by the rule.
extern "C" void bz_seq_fnval_let_go(void* arrp, void* v) {
    auto* a = (bz_array_t*)arrp;
    if (!seq_fn_paired(a) || !v) return;
    seq_slot_giveback(seq_is_lent(a), v);
}
// #10546 (§28.9 / §28.11, v0.361): the `Object`-typed ELEMENT slot of a
// stamped container (`Array<Object>` / `Set<Object>` / `Stack<Object>` /
// `Queue<Object>`) is a shared-reference slot like the function-typed one: its
// store takes a reference of its own on a function-value occupant (the
// occupant test, `bz_obj_is_fnval`), and the reference goes back when the
// slot goes away.
//
// The two entries below are the `Object` twins of `bz_seq_fnval_drop_out` /
// `bz_seq_fnval_let_go`, the MOVE-OUT of such a slot (`Pop` / `Dequeue`): the
// slot's reference goes back by the rule when the reader has taken one of its
// own (`let_go`), or as a lent one for a plain copy (`drop_out`). They test
// the OCCUPANT before they touch the cell: an `Object` slot may hold a class
// instance, a string or a box, and the cell arithmetic (`bz_closure_base` and
// the extra counter) is the function value's alone.
extern "C" void bz_seq_objfn_drop_out(void* arrp, void* v) {
    if (!seq_fn_paired((bz_array_t*)arrp) || !v) return;
    if (!bz_obj_is_fnval(v)) return;  // not a function value: nothing to pair
    seq_slot_giveback(true, v);
}
extern "C" void bz_seq_objfn_let_go(void* arrp, void* v) {
    auto* a = (bz_array_t*)arrp;
    if (!seq_fn_paired(a) || !v) return;
    if (!bz_obj_is_fnval(v)) return;  // not a function value: nothing to pair
    // #10546 (§28.9 / §28.11, v0.361): the give-back is made only when the
    // cell still has a reference that is NOT this slot's — the reader's own.
    // The reader's reference may be taken AFTER this call (the cast-callee
    // path defers it to its own boundary), and releasing the slot's
    // reference then would free the value under the reader: a
    // use-after-free. So the give-back is WITHHELD while the reader's
    // reference is not taken yet — a leak, never a release under a live
    // reader (§28.9's safe direction).
    uint8_t* c = (uint8_t*)bz_closure_base(v);
    if (!c) return;
    // The cell's reference count (the runtime's refcount, §28.9). The
    // refcounting unit owns this offset (`BZ_CLOSURE_RC_OFFSET` there); it is
    // repeated here because the test above needs it.
    static const int64_t kClosureRcOffset = 16;
    int64_t* rcp = (int64_t*)(c + kClosureRcOffset);
    if (__atomic_load_n(rcp, __ATOMIC_RELAXED) <= 1) return;
    seq_slot_giveback(seq_is_lent(a), v);
}
// The chain call `q.Dequeue()()`: the caller releases the value right after
// the call, which is what it did before the slot was paired. The slot's
// reference is TRANSFERRED to it: an extra one leaves the count, and one the
// value always had is marked dropped (`owed`), as the rule records it.
extern "C" void bz_seq_fnval_move_out(void* arrp, void* v) {
    auto* a = (bz_array_t*)arrp;
    if (!seq_fn_paired(a) || !v) return;
    uint8_t* c = (uint8_t*)bz_closure_base(v);
    if (!c) return;
    // A lent container (or a lent cell) keeps the slot's reference: the
    // caller's release after the call is then paid for here (a leak, never a
    // release a plain copy relies on).
    if (seq_is_lent(a) ||
        __atomic_load_n(c + BZ_CLOSURE_SLOT_LENT_OFFSET, __ATOMIC_ACQUIRE)) {
        __atomic_store_n(c + BZ_CLOSURE_SLOT_LENT_OFFSET, (uint8_t)1,
                         __ATOMIC_RELEASE);
        bz_closure_retain(c);
        return;
    }
    uint32_t* xp = (uint32_t*)(c + BZ_CLOSURE_SLOT_EXTRA_OFFSET);
    uint32_t x = __atomic_load_n(xp, __ATOMIC_RELAXED);
    while (x > 0) {
        if (__atomic_compare_exchange_n(xp, &x, x - 1, true,
                                        __ATOMIC_ACQ_REL, __ATOMIC_RELAXED))
            return;
    }
    __atomic_store_n(c + BZ_CLOSURE_SLOT_OWED_OFFSET, (uint8_t)1,
                     __ATOMIC_RELEASE);
}
// An iteration that reads the container through `_tracked` reads and keeps
// no copy past itself: while it runs, every give-back is a lent one (the
// value it is calling stays alive). An exit that skips the unpin only leaves
// the container read as lent (a leak, never a release).
extern "C" void bz_seq_fnval_pin(void* arrp) {
    auto* a = (bz_array_t*)arrp;
    if (seq_fn_paired(a)) __atomic_add_fetch(&a->fn_pins, 1, __ATOMIC_RELAXED);
}
extern "C" void bz_seq_fnval_unpin(void* arrp) {
    auto* a = (bz_array_t*)arrp;
    if (seq_fn_paired(a) && __atomic_load_n(&a->fn_pins, __ATOMIC_RELAXED) > 0)
        __atomic_sub_fetch(&a->fn_pins, 1, __ATOMIC_RELAXED);
}
// The give-back marker the compiler may install for these sinks: a no-op, as
// `bz_dict_fnval_release` is (the release happens behind the rule above).
extern "C" void bz_seq_fnval_release(void* v) { (void)v; }

void bz_array_add(void* arrp, const void* elem, int64_t elem_size) {
    auto* arr = (bz_array_t*)arrp;
    // fix #4748 / stdlib §4.4: structural mutation during sort callback → longjmp out.
    // Using longjmp instead of throw avoids std::terminate() from C++ exceptions
    // propagating through std::sort.
    if (bz_sort_in_progress_arr == arr && bz_sort_jmp_buf) {
        bz_sort_mutation_attempted = true;
        std::longjmp(*bz_sort_jmp_buf, 1);
        return;  // not reached
    }
    if (arr->count >= arr->capacity) bz_array_grow(arr, elem_size, arr->count + 1);
    memcpy((char*)arr->data + arr->count * elem_size, elem, (size_t)elem_size);
    arr->count++;
    // fix #6560: the appended slot is now part of the array's population, so a
    // stamped array must take the reference the free-time walk will give back.
    // Without this `a1.Add(a2[0])` appended a Key the array never owned and the
    // walk released it once per stamped array — the §28.9 over-release abort.
    if (arr->str_key_esz > 0) bz_array_take_str_dict_key(arrp, arr->count - 1, elem_size);
    // #9543 lane B: a paired container's slot takes a reference of its own.
    // (fn_paired first: an unpaired array's element may be narrower than a pointer)
    if (arr->fn_paired && elem) seq_slot_take(arr, *(void* const*)elem);
    arr->mod_count++;  // §29.12 / #1232: structural mutation
}

void bz_array_get(void* arrp, int64_t idx, void* out, int64_t elem_size) {
    auto* arr = (bz_array_t*)arrp;
    seq_lend(arr);  // #9543 lane B: a hand-out of a paired slot
    memcpy(out, (char*)arr->data + idx * elem_size, (size_t)elem_size);
}

// #9543 lane B: the same read for a reader that takes a reference of its own
// before anything else runs (codegen's `confirmFnSlotReadTaken`): no record.
extern "C" void bz_array_get_tracked(void* arrp, int64_t idx, void* out,
                                     int64_t elem_size) {
    auto* arr = (bz_array_t*)arrp;
    memcpy(out, (char*)arr->data + idx * elem_size, (size_t)elem_size);
}

void bz_array_set(void* arrp, int64_t idx, const void* elem, int64_t elem_size) {
    auto* arr = (bz_array_t*)arrp;
    // fix #6560: an indexer store REPLACES the slot, so a stamped array gives
    // back the Key it co-owned and takes the one it now co-owns.
    //
    // fix #6560 follow-up: TAKE FIRST, THEN RELEASE (see
    // the take-then-release note above for the measurement and the rule). The
    // displaced Key is read out of the slot before the memcpy — exactly as
    // `bz_array_set_disposing` does for an owning array's element (issue #388
    // / stdlib §4.5) — so a store whose source is the slot it overwrites, or a
    // later slot the caller is about to overwrite, releases the value that was
    // there. Releasing BEFORE the copy is what freed the Key under a
    // self-aliasing store; the incoming one is taken first so the count never
    // passes through zero while the Key is still reachable from either side.
    if (arr->str_key_esz > 0) {
        // Same bounds the slot helpers apply: a stamp at a DIFFERENT stride, or
        // an index outside [0, count), is not a slot this array co-owns, so no
        // Key is taken or given back — only the bytes move.
        if (bz_array_str_key_slot(arr, elem_size) && idx >= 0 && idx < arr->count) {
            // fix #8386 / fix #8592: one replace for both stamps.
            bz_array_replace_coown_slot(arr, idx, elem, elem_size);
            return;
        }
    }
    // #9543 lane B: a paired slot is REPLACED — take the incoming value's
    // reference first, then give the displaced one back by the rule.
    if (arr->fn_paired && idx >= 0 && idx < arr->count && elem) {
        void* prev = ((void**)arr->data)[idx];
        void* next = *(void* const*)elem;
        seq_slot_take(arr, next);  // lane C: an Object slot tests the occupant
        memcpy((char*)arr->data + idx * elem_size, elem, (size_t)elem_size);
        if (seq_slot_paired(arr, prev)) seq_slot_giveback(seq_is_lent(arr), prev);
        return;
    }
    memcpy((char*)arr->data + idx * elem_size, elem, (size_t)elem_size);
}

// issue #388 / stdlib §4.5: OwningArray<T>'s `set(owned)` indexer — dispose the
// element currently at idx (a pointer-sized owned object reference) before
// overwriting the slot with the new owner. Reading the old pointer before the
// store guarantees exactly-once disposal of the displaced owner.
void bz_array_set_disposing(void* arrp, int64_t idx, const void* elem,
                            int64_t elem_size, void (*dispose_elem)(void*)) {
    if (!arrp) return;
    auto* arr = (bz_array_t*)arrp;
    if (dispose_elem && arr->data) {
        void* prev = ((void**)arr->data)[idx];
        if (prev) dispose_elem(prev);
    }
    // fix #6560: for a stamped entry snapshot the disposer above is NULL (a
    // value-row element has no element disposal, §28.11), so this slot's Key is
    // discharged by the strided walk instead — exactly once, either way.
    //
    // fix #6560 follow-up: same TAKE-THEN-RELEASE ordering as `bz_array_set`,
    // and for the same reason — this function has the identical drop → copy →
    // take shape, so it carried the identical aliasing defect, and a fix that
    // corrected only the non-disposing store would leave a stamped array
    // reachable through `set(owned)` just as broken. `elem_size` is the
    // stamped stride here precisely because the value-row element is 16 B while
    // the `((void**)arr->data)[idx]` disposer read above is a stride-8 reach.
    if (arr->str_key_esz > 0 &&
        bz_array_str_key_slot(arr, elem_size) && idx >= 0 && idx < arr->count) {
        // fix #8386 / fix #8592: one replace for both stamps.
        bz_array_replace_coown_slot(arr, idx, elem, elem_size);
        return;
    }
    memcpy((char*)arr->data + idx * elem_size, elem, (size_t)elem_size);
}

static void array_remove_at_raw(void* arrp, int64_t idx, int64_t elem_size);

// #9543 lane B: a remove whose caller keeps a PLAIN copy of the element (or
// none) gives a paired slot back as a lent one: an extra reference is
// released, one the value always had is kept (`bz_seq_fnval_drop_out`'s
// rule). A remove that moved the slot's reference out (codegen's `Dequeue` /
// `Pop` with a give-back of its own) uses `bz_array_remove_at_kept`.
void bz_array_remove_at(void* arrp, int64_t idx, int64_t elem_size) {
    auto* arr = (bz_array_t*)arrp;
    if (arr && arr->fn_paired && idx >= 0 && idx < arr->count && arr->data &&
        !(bz_sort_in_progress_arr == arr && bz_sort_jmp_buf)) {
        void* v = ((void**)arr->data)[idx];
        // #9543 lane C: an Object-paired array's `RemoveAt` / `Remove` keeps
        // no copy of the element (every copy that was made LENT the array),
        // so its slot goes back by the container's own lent state.
        if (seq_slot_paired(arr, v))
            seq_slot_giveback(arr->fn_paired == BZ_SEQ_OBJFN_PAIRED
                                  ? seq_is_lent(arr) : true, v);
    }
    array_remove_at_raw(arrp, idx, elem_size);
}

extern "C" void bz_array_remove_at_kept(void* arrp, int64_t idx,
                                        int64_t elem_size) {
    array_remove_at_raw(arrp, idx, elem_size);
}

static void array_remove_at_raw(void* arrp, int64_t idx, int64_t elem_size) {
    auto* arr = (bz_array_t*)arrp;
    // fix #4748 / stdlib §4.4: structural mutation during sort callback → longjmp out.
    if (bz_sort_in_progress_arr == arr && bz_sort_jmp_buf) {
        bz_sort_mutation_attempted = true;
        std::longjmp(*bz_sort_jmp_buf, 1);
        return;  // not reached
    }
    if (idx < 0 || idx >= arr->count) return;
    // fix #6560: give back the reference on the slot being dropped, BEFORE the
    // shift. Ownership follows the SLOT, so the survivors stay co-owned without
    // any further bookkeeping — which is the whole point of stating the
    // invariant over the present population rather than over the stamp.
    if (arr->str_key_esz > 0) bz_array_drop_str_dict_key(arrp, idx, elem_size);
    // Shift elements left
    int64_t tail = arr->count - idx - 1;
    if (tail > 0) {
        memmove((char*)arr->data + idx * elem_size,
                (char*)arr->data + (idx + 1) * elem_size,
                (size_t)(tail * elem_size));
    }
    arr->mod_count++;  // §29.12 / #1232: structural mutation (also covers pop_at and remove_at_disposing which delegate here)
    arr->count--;
}

// stdlib §4.5: insert at idx, shifting [idx, count) up by one.
void bz_array_insert_at(void* arrp, int64_t idx, const void* elem,
                        int64_t elem_size) {
    auto* arr = (bz_array_t*)arrp;
    // fix #4748 / stdlib §4.4: structural mutation during sort callback → longjmp out.
    if (bz_sort_in_progress_arr == arr && bz_sort_jmp_buf) {
        bz_sort_mutation_attempted = true;
        std::longjmp(*bz_sort_jmp_buf, 1);
        return;  // not reached
    }
    if (idx < 0) idx = 0;
    if (idx > arr->count) idx = arr->count;            // clamp; idx==count appends
    if (arr->count >= arr->capacity)
        bz_array_grow(arr, elem_size, arr->count + 1);
    int64_t tail = arr->count - idx;                    // elements to shift up
    if (tail > 0) {
        memmove((char*)arr->data + (idx + 1) * elem_size,
                (char*)arr->data + idx * elem_size,
                (size_t)(tail * elem_size));
    }
    memcpy((char*)arr->data + idx * elem_size, elem, (size_t)elem_size);
    arr->count++;
    // fix #6560: the inserted slot joins the population — take its reference.
    if (arr->str_key_esz > 0) bz_array_take_str_dict_key(arrp, idx, elem_size);
    // #9543 lane B: a paired container's slot takes a reference of its own.
    // (fn_paired first: an unpaired array's element may be narrower than a pointer)
    if (arr->fn_paired && elem) seq_slot_take(arr, *(void* const*)elem);
    arr->mod_count++;  // §29.12 / #1232: structural mutation
}

void bz_array_clear(void* arrp) {
    if (arrp) {
        auto* arr = (bz_array_t*)arrp;
        // fix #4748 / stdlib §4.4: structural mutation during sort callback → longjmp out.
        if (bz_sort_in_progress_arr == arr && bz_sort_jmp_buf) {
            bz_sort_mutation_attempted = true;
            std::longjmp(*bz_sort_jmp_buf, 1);
            return;  // not reached
        }
        // fix #6560: `Clear` erases `count`, which is the ONLY record of which
        // slots this array co-owned — so the discharge has to happen HERE, not at
        // free, where the walk would visit nothing and strand every Key. Emptying
        // a stamped array is the one place the invariant cannot survive as a
        // free-time property.
        //
        // THE STAMP SURVIVES (fix #6557, §28.9 / §28.11, v0.357). Until #6557
        // `bz_array_drop_all_str_dict_keys` zeroed `str_key_esz` as it walked, so
        // an emptied stamped array was PERMANENTLY unstamped and every later
        // `Add` took nothing — recorded here at the time as "a behaviour change
        // to the re-fill path ... filed rather than smuggled in". #6557 is that
        // change: a user-built `Array<DictionaryEntry<string,V>>` is now stamped
        // at construction, so its `Add` takes the Key reference the for-in entry
        // snapshot is about to release, and a `Clear` in the middle must not
        // switch that off — the re-filled array would store its next Keys
        // borrowed and read them freed. The walk discharges exactly the slots
        // `count` is about to forget; the stamp stays, and `bz_array_add`'s
        // take keeps every later slot owned.
        bz_array_drop_all_str_dict_keys(arrp, /*keep_stamp=*/true);
        // #9543 lane B: `count` is about to forget every paired slot — give
        // each one back first (the pairing, like the Key stamp, survives).
        if (arr->fn_paired) seq_giveback_all(arr);
        arr->count = 0;
        arr->mod_count++;  // §29.12 / #1232: structural mutation
    }
}

// stdlib §4.5: dispose every non-null class-typed element, then empty.
void bz_array_clear_disposing(void* arrp, void (*dispose_elem)(void*)) {
    if (!arrp) return;
    auto* arr = (bz_array_t*)arrp;
    // #9543 lane B: a paired slot is given back by the rule, never through
    // whatever disposer the caller passed.
    if (arr->fn_paired) {
        seq_giveback_all(arr);
        // lane C: an Object-paired array nulled the slots it gave back; any
        // other occupant keeps the caller's disposer.
        if (arr->fn_paired != BZ_SEQ_OBJFN_PAIRED) dispose_elem = nullptr;
    }
    // fix #4748 / stdlib §4.4: structural mutation during sort callback.
    // Dispose elements FIRST (before any jump), then signal the mutation.
    // Since the sort result is abandoned anyway when a mutation is detected,
    // disposing before longjmp is correct — the array contents are discarded.
    if (dispose_elem && arr->data) {
        for (int64_t i = 0; i < arr->count; ++i) {
            void* elem_ptr = ((void**)arr->data)[i];
            // Null the slot before disposing so the live range never re-reaches
            // a disposed object (mirrors the spec's move-and-null pattern).
            ((void**)arr->data)[i] = nullptr;
            if (elem_ptr) dispose_elem(elem_ptr);
        }
    }
    // fix #6560: same reason as bz_array_clear — the stride-8 disposer above is NULL
    // for a value-row entry element, so the strided walk is what discharges the
    // Keys, and it has to run before `count` is erased.
    bz_array_drop_all_str_dict_keys(arrp, /*keep_stamp=*/true);  // fix #6557: see bz_array_clear
    arr->count = 0;
    arr->mod_count++;  // §29.12 / #1232: structural mutation
    if (bz_sort_in_progress_arr == arr && bz_sort_jmp_buf) {
        bz_sort_mutation_attempted = true;
        std::longjmp(*bz_sort_jmp_buf, 1);
        // not reached
    }
}

// stdlib §4.5: dispose the non-null element at idx, then remove it.
void bz_array_remove_at_disposing(void* arrp, int64_t idx, int64_t elem_size,
                                  void (*dispose_elem)(void*)) {
    if (!arrp) return;
    auto* arr = (bz_array_t*)arrp;
    if (idx < 0 || idx >= arr->count) return;
    if (arr->fn_paired) {  // #9543 lane B: the slot goes back by the rule
        void* v = arr->data ? ((void**)arr->data)[idx] : nullptr;
        // lane C: an Object-paired array pairs only a function occupant; any
        // other one keeps the caller's disposer.
        if (seq_slot_paired(arr, v)) {
            seq_slot_giveback(seq_is_lent(arr), v);
            dispose_elem = nullptr;
        } else if (arr->fn_paired != BZ_SEQ_OBJFN_PAIRED) {
            dispose_elem = nullptr;
        }
    }
    if (dispose_elem && arr->data) {
        void* elem_ptr = ((void**)arr->data)[idx];
        if (elem_ptr) dispose_elem(elem_ptr);
    }
    array_remove_at_raw(arrp, idx, elem_size);  // given back above
}

// fix #642 / stdlib §4.5: PopAt(i) — copy element at idx into *out (transferring
// ownership to the caller) then remove the slot WITHOUT disposal.  The caller
// holds the sole reference after this call; it must dispose when done.
// Unlike bz_array_remove_at_disposing this never invokes a disposer.
void bz_array_pop_at(void* arrp, int64_t idx, void* out, int64_t elem_size) {
    if (!arrp || !out) return;
    auto* arr = (bz_array_t*)arrp;
    if (idx < 0 || idx >= arr->count) return;
    seq_lend(arr);  // #9543 lane B: a hand-out of a paired slot
    // Copy the element bytes BEFORE shifting so the pointer/value is captured.
    memcpy(out, (char*)arr->data + idx * elem_size, (size_t)elem_size);
    // Remove the slot (no disposal — ownership transferred to caller).
    bz_array_remove_at(arrp, idx, elem_size);
}

// #2608 / §28.11 / stdlib §4.3: record an OWNING array-backed collection's
// element disposer in the header at CONSTRUCTION. Called by codegen only for a
// concrete owning collection (`new OwningArray<T>()` etc.) whose element policy
// yields a disposer thunk; never for a borrowing collection, which leaves the
// calloc-zeroed NULL in place. Idempotent and null-safe.
void bz_array_set_elem_disposer(void* arrp, void (*dispose_elem)(void*)) {
    if (!arrp) return;
    if (bz_array_is_canonical_empty(arrp)) return;  // shared: never stamped
    ((bz_array_t*)arrp)->elem_disposer = dispose_elem;
}

// #2608: free an array whose element ownership is not statically known at the
// free site — an `owned` field typed by one of the read-only interfaces SHARED
// by the borrowing and owning collection hierarchies (stdlib §4.3), where the
// dynamic backing may be either `Array<T>` (borrowing — elements must NOT be
// disposed) or `OwningArray<T>` (owning — elements MUST be disposed). The
// recorded header disposer is the only sound discriminator; an untagged
// (borrowing) array yields NULL and this degenerates EXACTLY to today's
// `bz_array_free(arr, nullptr)`, so this path can never over-dispose.
void bz_array_free_dynamic(void* arrp) {
    if (!arrp) return;
    bz_array_free(arrp, ((bz_array_t*)arrp)->elem_disposer);
}

// fix #7045 (§28.2 / §28.3, v0.340): the CHECKED-DISPOSAL twin of
// bz_array_free_dynamic — same "consult the header's recorded disposer" rule
// (the static head is erased, so the backing may be a borrowing Array<T> or an
// owning OwningArray<T>), but the block is QUARANTINED rather than reclaimed:
// the data buffer is freed, the header survives with disposed=1, and the
// header's disposed flag stays readable for the §28.2 backstop.
//
// WHY THE QUARANTINE. §28.3's store-rule residual admits a call that stores
// a borrow of a plain (non-`owned`) argument into a field, and the temporary
// is NOT lifetime-extended: it is disposed at its boundary while the stored
// borrow may still be read afterwards. In checked mode the read must raise
// DisposedAccessException (§28.2 K4.1), which requires the disposed flag to
// still be readable — so the release must not reclaim the block. Unchecked
// mode keeps the immediate free: use-after-dispose is undefined there
// (§28.2's checked/unchecked split), so the release reclaims as before.
void bz_array_mark_disposed_dynamic(void* arrp) {
    if (!arrp) return;
    bz_array_mark_disposed(arrp, ((bz_array_t*)arrp)->elem_disposer);
}

// #6439 (§28.6 / §28.11, v0.338): the OWNING enumerable WRAP's slot-1 free, for
// the BORROWING `IEnumerable<T>` head only. Same header-consulting rule as
// `bz_array_free_dynamic`, with `fallback` standing in for a header the
// construction site left NULL — which is the shape that made the wrap leak its
// string elements before #2710 derived `fallback` from the element type.
//
// WHY THE HEAD IS THE DISCRIMINATOR, and why the header alone is not enough.
// The wrap's slot-1 Dispose frees the backing array for an `IEnumerable<T>`
// field; whether the array's class elements are still LIVE at that point is a
// property of which vtable the wrap installed, not of the array:
//
//   * `IEnumerable<T>` head — the wrap installs the BORROWING `Current`
//     (#2710's rule): iteration LENDS each element and the collection keeps
//     every one of them, so at Dispose the header's answer is authoritative
//     and consulting it is required. Skipping it is #6439's leak (2x16 B,
//     measured, with the property never read — a store-time cascade gap).
//
//   * `IOwningEnumerable<T>` head — §29.1/§29.2 make slot 3 `TakeCurrent`, so
//     ownership LEAVES the collection at each yield. Whichever wrap serves that
//     head, the elements the loop consumed are gone and the array must not be
//     asked to dispose them again. `wrapArrayAsIEnumerable` gets this right by
//     routing to the draining wrap (`owningDrainWrapForHead`), whose
//     `bz_array_drain_next` REMOVES each slot; the OWNING twins
//     (`wrapOwnedArrayAsIEnumerable` / `wrapOwnedStackAsIEnumerator`) do NOT
//     drain — MEASURED: zero `bz_array_drain_next` calls in the IR of a
//     callee-owned `IOwningEnumerable<Item>` return — so there the loop has
//     already discharged each element while the array still holds the pointer,
//     and consulting the header is a DOUBLE DISPOSE (heap-use-after-free in
//     `bz$elemDispose` <- `bz_array_free`, reproduced on the unsound
//     header-always variant).
//
// So the head is passed as an explicit flag rather than inferred: a
// header-always rule would over-dispose on the owning head, and no
// header-consulting rule at all leaks on the borrowing one. The owning head
// keeps its element-type-derived disposer verbatim.
void bz_array_free_owning_wrap(void* arrp, void (*fallback)(void*),
                               int32_t consult_header) {
    if (!arrp) return;
    auto* arr = (bz_array_t*)arrp;
    void (*disp)(void*) = consult_header && arr->elem_disposer
                              ? arr->elem_disposer
                              : fallback;
    bz_array_free(arrp, disp);
}

// fix #6550 / §28.11 / §28.9 / §9.7 (v0.338): the DISCHARGE half of the
// {string, V} Key co-ownership recorded by `bz_array_own_str_dict_keys`.
//
// §28.11 puts a `DictionaryEntry<string, V>` in the VALUE row — the array
// "copies the value in", its `Dispose()` does "no user-visible work", and the
// indexer-get "copies out" — so the DISPOSAL side of that array must not call
// a user `Dispose()` on its entries and must not touch their Values. But §28.9
// leaves the mechanism of a runtime-managed `string`'s lifecycle unspecified
// ("reference counting, region allocation, or other is not part of this
// specification"), and the implementation chose refcounting, so the runtime's
// OWN refcount discipline is what has to be symmetric across the copy.
//
// `bz_array_free`'s per-element disposer cannot express this: it is a
// `void(*)(void*)` applied to the slot at STRIDE 8
// (`((void**)arr->data)[i]`), which for the 16-byte `{bz_string*, V}` entry
// struct reaches neither field. `wrapDictionaryEntryArrayAsIEnumerable`'s
// Dispose already performs exactly this walk on the enumerator side —
// `bz_array_ptr_at(arr, i, esz)`, `bz_string_release` on field 0, then
// `bz_array_free(arr, null)` — and its own comment records the same limitation.
// This is that walk, lifted to the array side, driven by the header's recorded
// stride so no free site has to learn the element size.
//
// ORDER. The Keys are released in insertion order and BEFORE the
// `dispose_elem` loop, which by the guard above can only be non-NULL for a
// pointer-element array (a `{bz_string*, V}` array reaches here with a NULL
// disposer), so the two never overlap on one array.
//
// fix #6560: this is now `bz_array_drop_all_str_dict_keys` verbatim — the same
// walk the two clears perform. It used to be a SEPARATE copy of the loop, which
// is exactly how the #6560 Clear leak shipped: `Clear` emptied `count` through
// its own path and this walk then had nothing left to visit. One helper, three
// callers, no way for the emptying paths to drift from the freeing path again.
static void bz_array_release_str_dict_keys(bz_array_t* arr) {
    bz_array_drop_all_str_dict_keys(arr);
}

// fix #6550 / §28.11 (v0.338): the PRODUCE half — a snapshot array whose
// elements are `{bz_string*, V}` structs takes a +1 reference on each slot's
// Key, and records the stride so `bz_array_free` / `bz_array_mark_disposed`
// can give it back.
//
// THE RULE, and why it is a co-ownership rather than a transfer. §28.11's
// value-copy row makes the snapshot array's own disposal obligation empty, so
// nothing in the element policy will discharge these Keys for it — and §9.7
// explains why that is consistent: a record whose reference-typed fields are
// runtime-managed does NOT make the record borrow-bearing "because
// runtime-managed values have unbounded lifetime by construction". The
// implementation realizes that unbounded lifetime by refcount, so for a
// snapshot that OUTLIVES the pipeline which produced it, the +1 has to be held
// by something. Before #6550 the two halves were each defensible alone and
// wrong together: the LINQ pipeline released the rebuilt Key +1
// (`arr_str_keys` → `bz_lazy_release_str_dict_keys`) and the result array
// released nothing, so a caller reading `arr[i].Key` after the drain read a
// freed `bz_string` — a heap-use-after-free measured at
// bezel_runtime_collections.cpp:2733.
//
// SYMMETRY, which is what makes this a retain and not a move. The pipeline
// still releases its own +1 as it always did; this entry adds a SECOND
// reference first, so each Key's count goes 1 → 2 → 1 (pipeline) → 0 (snapshot
// free) rather than being transferred. Retaining rather than suppressing the
// pipeline's release keeps the invariant local and self-checking — a stamped
// array owns exactly one reference per slot, discharged at whichever free runs
// — and leaves `bz_lazy_dispose` untouched for every other consumer (for-in,
// `First()`, `Count()`, the `for var e in d` loop), whose Keys never escape.
//
// PROVENANCE, NOT ELEMENT TYPE. This is stamped only by a producer that
// actually took the reference, never inferred from the element type alone: the
// runtime never looks at a slot and guesses. Since fix #6557 (§28.9 / §28.11,
// v0.357) there are two such producers — the `ToArray()` snapshot below, and
// the construction site of a user-built `Array<DictionaryEntry<string,V>>`
// (`lowerNew`), which stamps the array while it is still EMPTY so that every
// later `Add` / `Insert` / indexer store takes the reference as it stores. An
// array that reaches the runtime any other way leaves `str_key_esz` zero and
// is byte-for-byte unaffected.
//
// fix #8592: the initial walk is a take like any other (see THE RULE above),
// and a stamp is what makes this process one that has a co-owner: the tracking
// of string deaths is turned on here if the module constructor has not
// already done it.
static void bz_array_coown_stamp_slots(bz_array_t* arr, int64_t esz) {
    bz_string_track_deaths();
    if (!arr->data) return;
    for (int64_t i = 0; i < arr->count; ++i) {
        char* slot = (char*)bz_array_ptr_at(arr, i, esz);
        if (slot) bz_array_take_slot_refs(arr, slot);
    }
}
extern "C" void bz_array_own_str_dict_keys(void* arrp, int64_t esz) {
    if (!arrp || esz <= 0) return;
    auto* arr = (bz_array_t*)arrp;
    // fix #6557 (§28.9 / §28.11, v0.357): an array with NO backing store yet is
    // still stamped — it holds nothing, so there is nothing to retain, and the
    // stamp is what makes the first `Add` take. Returning early here (the
    // pre-#6557 shape) left a zero-length `new Array<...>(0, fill)` unstamped
    // for life. A disposed array is the one header that must stay unstamped.
    if (arr->disposed || arr->str_key_esz > 0) return;
    arr->emb_visit = nullptr;
    bz_array_coown_stamp_slots(arr, esz);
    arr->str_key_esz = esz;
}

// fix #8386 (§28.9 / §28.3.1 K1.6 / §28.11, v0.357): stamp an array whose
// elements are VALUE AGGREGATES WITH EMBEDDED STRINGS — a record with `string`
// components — as the co-owner of every string its slots carry.
//
// THE RULE. `string` is runtime-managed (§28.9) and a runtime-managed value
// "carries no classification and no obligation" (K1.6): the program neither
// disposes a string nor keeps its source alive, so a string STORED somewhere
// has to stay valid for as long as it is stored. The runtime realizes that by
// refcount, which means the store has to HOLD a reference. `Array<string>`
// does (it retains at `Add` and releases at free); `Array<E>` for a record `E`
// did not — §28.11's value row makes `Add` a byte copy, and a record's string
// component carries whatever reference state it had at construction, which for
// `new E(f[0])` is a BORROW of the element of `f`. So
//     rows.Add(new E(f[0]));        // f a loop-local Array<string>
// stored a pointer that died with `f` at the end of the iteration, and a later
// `rows[i].Name` read freed memory (#8386: it printed whatever reused the
// block).
//
// THE MECHANISM is #6550's, generalized: the array is stamped (by `lowerNew`,
// at construction, while empty — or after a `(size, fill)` fill, in which case
// the walk below takes one reference set per pre-populated slot), and from
// then on every mutator in this file keeps "this array holds one reference on
// every string of every slot in [0, count)" true: add / insert take, the
// indexer store takes-then-releases, remove / clear / the frees give back.
// What differs from the Key stamp is only WHERE the strings are: at arbitrary
// offsets, so the walk is the two compiler-generated thunks rather than
// "field 0".
//
// PAIRED BY CONSTRUCTION. Each take has exactly one give-back, so a stored
// string's lifetime becomes max(its source's, its slot's) — never shorter than
// before, never unbounded. No program that was clean before the stamp can
// leak or over-release because of it.
//
// fix #8592: ONE entry point for the compiler's stamp, for both element
// shapes. `visit` is the element's leaf walk (see `bz_coown_collect`), or NULL
// for the Key stamp ("the string at field 0"). The strings already in the
// slots (a `(size, fill)` fill value) are taken under THE RULE above.
extern "C" void bz_array_coown_stamp(void* arrp, int64_t esz,
                                     void (*visit)(void*)) {
    if (!arrp || esz <= 0) return;
    auto* arr = (bz_array_t*)arrp;
    if (arr->disposed || arr->str_key_esz > 0) return;  // never re-stamp
    arr->emb_visit = visit;
    bz_array_coown_stamp_slots(arr, esz);
    arr->str_key_esz = esz;
}

// fix #6566 (§28.11 *The element slot policy*, §28.9, v0.357): the COPY-OUT
// half of the co-ownership the two stamps above record.
//
// THE RULE. §28.11's operations table, copy-slot column, indexer-get row:
// "copy out (a runtime-managed reference the copy holds — a
// `DictionaryEntry<string, V>`'s `Key` — keeps §28.9's unbounded lifetime
// through every later mutation or disposal of the collection)". A stamped
// array holds exactly one reference per string per slot and gives it back when
// the slot is overwritten, removed or cleared, so a bare byte copy of the
// element — `var t := rows[0];` — dangled as soon as
//     rows[0] := rows[1];          // the array's reference on t's strings: gone
// ran, and `rows[1] := t;` then took a reference on freed memory (#6566's
// swap; `RemoveAt(0)` + `Add(t)` and `Clear()` + `Add(t)` are the same shape).
//
// THE MECHANISM (as of fix #8592). The binding owns a HOLDER — `*slot`, null
// or the list of strings it holds a reference on. `value` is the address of a
// private byte copy of an element the caller has JUST read out of `arrp`
// (nothing ran in between, so the slot still holds the same bytes). When
// `arrp` is a co-owner of its slots' strings, the holder takes one reference
// on each embedded string under THE RULE above — every one that is not proven
// dead; a slot can carry a dead string (one that was stored unowned), and the
// copy of it is then not held either. When `arrp` is NOT a co-owner (an
// unstamped array: nothing here was ever taken on the strings' behalf) the
// holder takes nothing. Whatever the slot held before (a re-bind) is given
// back AFTER the new references are taken, so a value whose strings only the
// old holder kept alive stays held. (Until fix #8592 the holder was a shadow
// copy of the element, released field by field; a per-string decision needs a
// list.)
extern "C" void bz_array_coown_bind(void** slot, void* arrp, const void* value,
                                    int64_t esz) {
    if (!slot) return;
    bz_coown_block* held = nullptr;
    auto* arr = (bz_array_t*)arrp;
    if (value && arr && !arr->disposed && bz_array_str_key_slot(arr, esz)) {
        bz_coown_leaves leaves;
        bz_coown_collect(arr->emb_visit, value, leaves);
        for (size_t i = 0; i < leaves.n; i++) {
            void* p = leaves.at(i);
            if (p && bz_coown_hold(p)) bz_coown_list_push(&held, p);
        }
    }
    auto* old = (bz_coown_block*)*slot;
    *slot = held;
    bz_coown_list_giveback(old);
}
// Give back what `bz_array_coown_bind` took (the binding's scope end) and
// empty the slot, so a second call releases nothing.
extern "C" void bz_coown_holder_drop(void** slot) {
    if (!slot) return;
    auto* old = (bz_coown_block*)*slot;
    if (!old) return;
    *slot = nullptr;
    bz_coown_list_giveback(old);
}

// fix #8627 (§28.11, §28.9, v0.357): the copy-out of a `return rows[i];` whose
// receiver dies with the returning function. `copy` is the address of a
// scratch byte copy of the element just read out of `arrp`; when `arrp`
// co-owns its slots' strings, one reference per embedded string is taken on
// behalf of the value being returned — under THE RULE above, so a dead string
// a slot carries unowned is left alone (fix #8592). Nothing gives these
// references back: the returned value is a byte copy with no holder of its
// own (#8627's recorded interpretation).
extern "C" void bz_array_coown_copy_out(void* arrp, void* copy, int64_t esz) {
    if (!copy || esz <= 0) return;
    auto* arr = (bz_array_t*)arrp;
    if (arr && !arr->disposed && bz_array_str_key_slot(arr, esz)) {
        bz_coown_leaves leaves;
        bz_coown_collect(arr->emb_visit, copy, leaves);
        for (size_t i = 0; i < leaves.n; i++) (void)bz_coown_hold(leaves.at(i));
        return;
    }
    memset(copy, 0, (size_t)esz);
}

void bz_array_free(void* arrp, void (*dispose_elem)(void*)) {
    if (!arrp) return;
    // fix #10000 (§7.5 / §31.4, v0.361): the canonical empty array is shared
    // and immortal — see bz_array_empty.
    if (bz_array_is_canonical_empty(arrp)) return;
    auto* arr = (bz_array_t*)arrp;
    bz_array_release_str_dict_keys(arr);
    if (arr->fn_paired) {  // #9543 lane B: every slot goes back by the rule
        seq_giveback_all(arr);
        // lane C: an Object-paired array nulled the slots it gave back; any
        // other occupant keeps the caller's disposer.
        if (arr->fn_paired != BZ_SEQ_OBJFN_PAIRED) dispose_elem = nullptr;
    }
    if (dispose_elem && arr->data) {
        // Dispose elements in REVERSE insertion order per §28.11: ordered owning
        // collections (OwningArray, OwningStack, OwningQueue) dispose last-inserted
        // first. For pointer-sized elements, elem_size = sizeof(void*).
        // bz_array_free with non-null dispose is for pointer-element arrays only
        // (the codegen ensures this).
        for (int64_t i = arr->count - 1; i >= 0; --i) {
            void* elem_ptr = ((void**)arr->data)[i];
            if (elem_ptr) dispose_elem(elem_ptr);
        }
    }
    free(arr->data);
    free(arr->order_ranks);  // fix #9781: the recorded order, if any
    free(arr);
}

// §28.2 v0.135 / issue #621: checked-disposal-mode variant of bz_array_free.
// Instead of freeing the header block, it:
//  1. Runs element disposal (same as bz_array_free).
//  2. Frees the DATA buffer (contents are gone, no double-free risk).
//  3. Sets disposed = 1 on the HEADER, then leaves the header alive
//     (quarantine) so the disposed flag remains readable for subsequent
//     indexer-guard loads. This is a deliberate memory leak in checked
//     (debug) builds — consistent with the class-instance quarantine used
//     by emitDisposeAndReclaim for §28.2 compliance.
void bz_array_mark_disposed(void* arrp, void (*dispose_elem)(void*)) {
    if (!arrp) return;
    // fix #10000 (§7.5 / §31.4, v0.361): the canonical empty array is shared
    // and immortal — quarantining it would make every later read of an empty
    // chain see a disposed array; see bz_array_empty.
    if (bz_array_is_canonical_empty(arrp)) return;
    auto* arr = (bz_array_t*)arrp;
    if (arr->disposed) return;  // idempotent
    // fix #6550: the checked-disposal twin must discharge the co-owned
    // {string, V} Keys exactly as bz_array_free does — same reason, same
    // stride-recorded walk — or a checked build would leak every Key of a
    // snapshot array that bz_array_free would have released.
    bz_array_release_str_dict_keys(arr);
    if (arr->fn_paired) {  // #9543 lane B: every slot goes back by the rule
        seq_giveback_all(arr);
        // lane C: an Object-paired array nulled the slots it gave back; any
        // other occupant keeps the caller's disposer.
        if (arr->fn_paired != BZ_SEQ_OBJFN_PAIRED) dispose_elem = nullptr;
    }
    if (dispose_elem && arr->data) {
        for (int64_t i = arr->count - 1; i >= 0; --i) {
            void* elem_ptr = ((void**)arr->data)[i];
            if (elem_ptr) dispose_elem(elem_ptr);
        }
    }
    free(arr->data);
    arr->data  = nullptr;
    arr->count = 0;
    free(arr->order_ranks);  // fix #9781: the recorded order, if any
    arr->order_ranks = nullptr;
    arr->order_nranks = 0;
    arr->disposed = 1;
    // Do NOT free(arr) — header stays alive for the disposed-flag guard.
}

// §28.2 v0.135 / issue #621: return the disposed byte for a bz_array_t*.
// Called by checked-mode indexer guards to test use-after-dispose.
// Returns 0 (live) or 1 (disposed).  Null pointer treated as non-disposed
// (a null array hits the bounds-check guard separately).
int8_t bz_array_is_disposed(void* arrp) {
    if (!arrp) return 0;
    return ((bz_array_t*)arrp)->disposed;
}

void bz_array_sort(void* arrp, int64_t elem_size,
                   int (*cmp)(const void*, const void*)) {
    auto* arr = (bz_array_t*)arrp;
    if (arr && arr->count > 1) {
        qsort(arr->data, (size_t)arr->count, (size_t)elem_size, cmp);
        arr->mod_count++;  // §29.12 / #4631: structural mutation (Sort repositions)
    }
}

// stdlib §3 / #472: Sort with a closure-bearing comparator.
// `cmpfn(closure, a, b)` wraps the user lambda `(T, T) -> int`.
// We use a thread-local shim so qsort (which takes a plain function pointer)
// can reach the closure without a global lock.
//
// fix #4748 / stdlib §4.4 (v0.307): a structural mutation that reaches the
// same array from inside its own sort callback must raise InvalidOperationException
// (§4.4 loud-failure discipline, extended from enumerator invalidation).
// We use setjmp/longjmp to escape from the mutation in the comparator back to
// bz_array_sort_closure, where we throw after std::sort returns.
// fix #4748 / stdlib §4.4: signal a pending InvalidOperationException during a sort
// callback. After std::sort returns, bz_array_sort_closure checks the mutation flag
// and throws InvalidOperationException so the Bezel landing pad catches it.
extern "C" thread_local void* bz_exc;  // defined in bezel_runtime_itable.cpp
extern "C" void bz_ioe_vtable_init(void* vtable) { bz_ioe_vtable = vtable; }
// fix #4748 / stdlib §4.4: raise InvalidOperationException by setting bz_exc.
// Bezel's exception handling uses explicit control flow (setjmp/longjmp), NOT C++
// EH with landing pads. The generated code checks bz_exc after the call via
// emitPendingCheck() and branches to the catch handler. Returning normally lets
// the generated code's pending-check mechanism handle the control-flow transfer.
__attribute__((noinline)) static void bz_throw_invalid_operation(void) {
    if (!bz_ioe_vtable) return;  // defensive: not initialized (shouldn't happen)
    void* obj = calloc(1, (size_t)BZ_EXC_OBJ_SIZE);
    if (!obj) return;
    *(void**)obj = bz_ioe_vtable;
    bz_exc = obj;  // set so emitPendingCheck() in generated code branches to catch
}

void bz_array_sort_closure(void* arrp, int64_t elem_size,
                           void* closure,
                           int (*cmpfn)(void*, const void*, const void*)) {
    auto* arr = (bz_array_t*)arrp;
    seq_lend(arr);  // #9543 lane B: the comparer sees the elements
    if (!arr || arr->count < 2) return;
    bz_sort_in_progress_arr = arr;       // fix #4748: mark sort-in-progress
    bz_sort_mutation_attempted = false;  // clear any stale flag

    // fix #10553 (stdlib §4.4 clause (3) / spec §31.1, v0.361): the
    // in-flight exception as it stands when the sort STARTS.
    //
    // A comparer that THROWS leaves its instance in the thread's in-flight
    // slot (bz_exc) and the sort must stop at the FIRST such raise. §31.1
    // gives the raised instance to the runtime's exception machinery, and
    // that machinery holds exactly ONE in-flight instance: a SECOND raise
    // OVERWRITES the slot, so the first instance is orphaned — nothing points
    // at it any more, and its owner has lost it, so it LEAKS (MEASURED on the
    // base: 3 x 64 B per sort, 600 allocations / 38 400 B over the issue's
    // 200-iteration loop; every leaked block was the comparer's own 64-byte
    // exception instance). Stopping at the first raise also gives the caller
    // the exception the comparer actually raised, which is what stdlib §4.4
    // clause (3) asks for ("a comparer that throws mid-sort propagates the
    // exception").
    //
    // The test is "the comparer has raised SINCE THE SORT STARTED", not "an
    // exception is in flight": a sort that runs while an exception is already
    // in flight (a `finally` entered on an exception edge) must still sort,
    // and a comparer that raises and catches internally leaves the slot empty
    // again. So the slot's value at ENTRY is the baseline, and a raise is a
    // slot that now holds a DIFFERENT, non-null instance.
    void* const exc_before = bz_exc;

    // fix #4748 / stdlib §4.4: use setjmp/longjmp to escape from the comparator.
    // longjmp from inside std::sort avoids C++ exception propagation issues.
    // After longjmp returns (non-zero), we throw InvalidOperationException.
    // Declare volatile variables BEFORE setjmp so their values survive longjmp.
    volatile int64_t volatile_count = arr->count;
    volatile void** volatile_ptrs = nullptr;  // heap-allocated, survives longjmp
    volatile bool did_longjmp = false;
    jmp_buf jbuf;
    bz_sort_jmp_buf = &jbuf;
    if (::setjmp(jbuf) == 0) {
        // Normal path: run std::sort
        int64_t count = volatile_count;
        void** ptrs = (void**)malloc((size_t)count * sizeof(void*));
        if (!ptrs) {
            bz_sort_in_progress_arr = nullptr;
            bz_sort_jmp_buf = nullptr;
            return;  // allocation failure: skip sort
        }
        volatile_ptrs = (volatile void**)ptrs;
        char* base = (char*)arr->data;
        for (int64_t i = 0; i < count; i++)
            ptrs[i] = base + i * elem_size;
        std::sort(ptrs, ptrs + count,
            [cmpfn, closure, exc_before](void* a, void* b) -> bool {
                // fix #10553 (stdlib §4.4 clause (3) / spec §31.1, v0.361):
                // the comparer has already raised — do NOT call it again.
                // Every call re-enters the comparer, which mints a FRESH
                // exception instance and overwrites the in-flight slot, so the
                // previous instance is orphaned and leaks (#10553). The raised
                // comparer left no value behind, so the comparison answers
                // "not less than" and the sort keeps the elements it holds —
                // stdlib §4.4 clause (3)'s "exactly the original elements in
                // unspecified order" (none lost, none duplicated).
                if (bz_exc && bz_exc != exc_before) return false;
                return cmpfn(closure, a, b) < 0;
            });
        // Permute elements in place to match sorted order.
        // ptrs[i] now points to the slot holding the element that belongs at position i.
        // Walk the permutation chain: at position i, if ptrs[i] != &base[i], swap the
        // bytes and follow where the displaced element came from until we return to i.
        // This is the standard in-place permutation algorithm (heap's algorithm variant).
        for (int64_t i = 0; i < count; i++) {
            char* target_slot = base + i * elem_size;  // slot that should hold element i
            char* elem_slot = (char*)ptrs[i];         // slot currently holding element i
            if (elem_slot == target_slot) continue;    // already in place
            // Swap the bytes at target_slot and elem_slot
            char tmp[256];
            if (elem_size > 256) {
                for (int64_t b = 0; b < elem_size; b++) {
                    char t = target_slot[b];
                    target_slot[b] = elem_slot[b];
                    elem_slot[b] = t;
                }
            } else {
                memcpy(tmp, target_slot, (size_t)elem_size);
                memcpy(target_slot, elem_slot, (size_t)elem_size);
                memcpy(elem_slot, tmp, (size_t)elem_size);
            }
            // Now elem_slot holds the bytes that were at target_slot.
            // Find which sorted position these bytes belong at: search ptrs for the slot
            // that pointed to target_slot before the swap.
            char* displaced = target_slot;  // the slot whose bytes we just moved to elem_slot
            for (int64_t j = i + 1; j < count; j++) {
                if ((char*)ptrs[j] == displaced) {
                    ptrs[j] = elem_slot;  // update ptrs so it stays consistent
                    break;
                }
            }
        }
        free(ptrs);
        bz_sort_in_progress_arr = nullptr;
        bz_sort_jmp_buf = nullptr;
        arr->mod_count++;  // §29.12 / #4631
    } else {
        // longjmp path: a mutation was attempted during the sort
        did_longjmp = true;
        bz_sort_in_progress_arr = nullptr;
        bz_sort_jmp_buf = nullptr;
        // volatile_ptrs still holds the malloc'd pointer if we got it before the jump
        if (volatile_ptrs) free((void*)volatile_ptrs);
    }
    if (did_longjmp) {
        // Throw InvalidOperationException so the Bezel landing pad catches it
        bz_throw_invalid_operation();
    }
}

// §29.12, v0.307: record an in-place repositioning that the CALLER performed.
//
// The in-place `Array<T>`/`OwningArray<T>` `Reverse()` (stdlib §4.4) is lowered
// as an inlined element-swap loop in codegen (`Emitter::tryLowerArrayCall`'s
// `Reverse` arm) rather than as a call into this file, so unlike every other
// structural mutator here it had no site at which to bump the modification
// epoch. §29.12 names it in the same breath as `Sort()` — "together with the
// in-place `Sort()`/`Reverse()` (they reposition)" — so a `for` over the array
// that reverses it in the loop body must raise `InvalidOperationException` at
// the next advance, exactly as `Sort()` already does via `bz_array_sort`.
//
// The `count > 1` guard mirrors `bz_array_sort`'s: an array of 0 or 1 elements
// repositions nothing, so no enumerator is invalidated.
void bz_array_note_repositioned(void* arrp) {
    auto* arr = (bz_array_t*)arrp;
    if (arr && arr->count > 1)
        arr->mod_count++;  // §29.12 / #4631: structural mutation (Reverse repositions)
}

// stdlib §3 / #472: Shallow-copy `arr` — allocate a new bz_array_t with the
// same element bytes.  The copy does NOT deep-clone pointer-typed elements;
// for the borrowing Array<T> this is correct (Array<T> does not own its class
// elements — ownership stays with the original owner).  The returned array is
// fresh-owned by the caller; dispose with bz_array_free(result, nullptr).
void* bz_array_copy(void* arrp, int64_t elem_size) {
    auto* src = (bz_array_t*)arrp;
    if (!src) return bz_array_alloc(elem_size, 0);
    seq_lend(src);  // #9543 lane B: the copy's elements are plain copies
    auto* dst = (bz_array_t*)bz_array_alloc(elem_size, src->count);
    // fix #6776 (§8.2): a copy is a new instance of the SAME instantiation —
    // carry the source's per-instantiation descriptor (codegen re-stamps the
    // one producer whose result type can differ, the §4.19 copying
    // construction).
    dst->type_desc = src->type_desc;
    if (src->count > 0 && src->data) {
        memcpy(dst->data, src->data, (size_t)(src->count * elem_size));
        dst->count = src->count;
        if (dst->capacity < src->count) dst->capacity = src->count;
    }
    return dst;
}

// fix #682 / §15.6: copy elements [start, end) from `arr` into a fresh array.
// `end` is exclusive (half-open interval). Precondition: callers have already
// verified start >= 0, end <= Count, and start <= end via codegen bounds-checks
// (emitGuardThrow before this call).
void* bz_array_slice(void* arrp, int64_t start, int64_t end, int64_t elem_size) {
    auto* src = (bz_array_t*)arrp;
    seq_lend(src);  // #9543 lane B: the slice's elements are plain copies
    int64_t count = end - start;
    if (count < 0) count = 0;
    auto* dst = (bz_array_t*)bz_array_alloc(elem_size, count > 0 ? count : 0);
    if (src) dst->type_desc = src->type_desc;  // fix #6776 (§8.2): same Array<T>
    if (count > 0 && src && src->data) {
        memcpy(dst->data, (char*)src->data + start * elem_size,
               (size_t)(count * elem_size));
        dst->count = count;
    }
    return dst;
}

// #429 / §4.6 / §28.9: retain every non-null pointer-sized string element so a
// freshly copied / materialized Array<string> independently co-owns a +1 per
// element. Each slot is a bz_string*; bz_string_retain is a no-op on a
// sentinel/literal or null, so a partial/empty array is safe. This pairs with
// the per-element bz_string_release the array's later free/dispose issues — an
// insert-built array retains at Add (codegen), a copy/materialize-built array
// retains here, so both are symmetric and release exactly their +1 at free.
void bz_array_retain_strings(void* arrp) {
    if (!arrp) return;
    auto* arr = (bz_array_t*)arrp;
    if (!arr->data) return;
    for (int64_t i = 0; i < arr->count; ++i) {
        void* elem = ((void**)arr->data)[i];
        if (elem) bz_string_retain(elem);
    }
}

// fix #7170 / #7215 (§28.3 K8.1, §28.9, v0.361): the no-scope fallback of an
// element-out LINQ terminal (`First`, `Last`, `ElementAt`, ...) whose snapshot
// cannot live to the K8 boundary (a destructor body, or no enclosing scope).
// The terminal frees the snapshot before its consumer has taken the element,
// and in a CO-OWNED snapshot (a drained SELECT/ZIP string pool,
// bz_lazy_coown_pooled_strings) the snapshot's reference is the element's
// last one. Each co-owned element therefore keeps one stranded reference,
// which leaks: the safe direction that a disposer body's other temporaries
// already take. An array that is not co-owned (the elements are borrows of a
// live source) is left alone, so a borrowing pipeline is unaffected.
extern "C" void bz_array_strand_coowned_strings(void* arrp) {
    if (!arrp) return;
    auto* arr = (bz_array_t*)arrp;
    if (arr->disposed || arr->str_key_esz != (int64_t)sizeof(void*)) return;
    bz_array_retain_strings(arrp);
}

// fix #9104 / #9112 / §28.11 / §28.9 (v0.359): the FUNCTION-typed twin of
// `bz_array_retain_strings` — a function type is the same §28.11
// *runtime-managed reference* row as `string` (a shared-reference slot), so a
// freshly copied / materialized `Array<() -> R>` independently co-owns a +1 per
// element exactly as `Array<string>` does.
//
// This pairs with the per-element `bz_closure_release` the array's later
// free / dispose issues (the compiler's per-element release thunk for a
// function-typed slot): an insert-built array retains at the store (codegen),
// a copy/materialize-built array retains here, so both are symmetric and
// release exactly their +1 at free. `bz_closure_retain` is null-safe (a
// `null` slot of a nullable function element is a no-op), so a
// partial/empty array is safe.
void bz_array_retain_closures(void* arrp) {
    if (!arrp) return;
    auto* arr = (bz_array_t*)arrp;
    seq_lend(arr);  // #9543 lane B: a copy of the elements is being made
    if (!arr->data) return;
    for (int64_t i = 0; i < arr->count; ++i) {
        void* elem = ((void**)arr->data)[i];
        if (elem) bz_closure_retain(elem);
    }
}

void* bz_array_ptr_at(void* arrp, int64_t idx, int64_t elem_size) {
    auto* arr = (bz_array_t*)arrp;
    // #9543 lane C: a slot ADDRESS of an Object-paired array may be written
    // through -- the array stops pairing (seq_objfn_unpair).
    if (arr && arr->fn_paired == BZ_SEQ_OBJFN_PAIRED) seq_objfn_unpair(arr);
    seq_lend(arr);  // #9543 lane B: a hand-out of a paired slot
    return (char*)arr->data + idx * elem_size;
}

// #9543 lane B: the same address for a reader that takes a reference of its
// own before anything else runs, or reads under a pin (bz_seq_fnval_pin).
extern "C" void* bz_array_ptr_at_tracked(void* arrp, int64_t idx,
                                         int64_t elem_size) {
    auto* arr = (bz_array_t*)arrp;
    return (char*)arr->data + idx * elem_size;
}

void bz_array_reserve(void* arrp, int64_t elem_size, int64_t cap) {
    auto* arr = (bz_array_t*)arrp;
    if (arr && cap > arr->capacity) bz_array_grow(arr, elem_size, cap);
}

// ---------------------------------------------------------------------------
// bz_dict_t — open-addressing hash table (string keys, void* values)
// ---------------------------------------------------------------------------

struct bz_entry_t {
    char*   key;        // malloc'd copy, null = empty slot
    int64_t key_len;    // string mode: CODE POINTS (§4.6); generic mode: key_size bytes
    void*   val;
    uint32_t hash;
    bool    deleted;
    // fix #4499 (spec §4.6 / §8.3, v0.306): the storage WIDTH (1/2/4 bytes per
    // code point) of `key` in string-key mode. The pre-fix table stored only
    // (bytes, code-point count) and used the code-point count as a BYTE count,
    // so a width>1 key was truncated to its first `len/width` code points and
    // distinct keys collided. Width is not recoverable from the bytes — the
    // width-2 key `"日"` and the width-1 key `"\u00E5e"` have the SAME two
    // bytes — so identity needs it. Zero in generic-key mode (unused there).
    int8_t  key_w;
};

struct bz_dict_t {
    // fix #8533 (§8.2 / §28.5, v0.357): word 0 is the runtime-owned
    // `bz_dict_vtable` (bezel_runtime_refcounting.cpp), set by both
    // allocators, so a table at an `IDisposable` slot is disposed through the
    // ordinary class dispatch. Codegen never reads this struct (every access
    // is a `bz_dict_*` call), so the word is runtime-internal.
    void*       vtable;
    bz_entry_t* buckets;
    int64_t     count;
    int64_t     capacity;  // always a power of 2
    // Generic-key mode (issue #343, §4.8 "K must provide consistent Equals and
    // GetHashCode"). When key_size > 0 the table holds raw key bytes and uses
    // the synthesized hash/eq function pointers instead of the string path.
    int64_t     key_size;  // 0 = string-key mode; >0 = generic key byte count
    uint64_t  (*hash_fn)(const void* key);
    bool      (*eq_fn)(const void* a, const void* b);
    // issue #622 / stdlib §4.8: insertion-order tracking for Dictionary<K,V>.
    // order[] holds bucket indices in insertion order; -1 entries are tombstones
    // (from removes). order_count is the used length (including tombstones);
    // order_cap is the allocated size. Iterated in 0..order_count order; -1
    // slots are skipped. Compacted on rehash (tombstones dropped).
    // OwningDictionary does NOT promise insertion order (§4.9) but shares this
    // struct; we still maintain order for it (cheap, harmless).
    int64_t*    order;       // malloc'd array of bucket indices
    int64_t     order_count; // used length (including -1 tombstones)
    int64_t     order_cap;   // allocated slots in order[]
    // §28.2 v0.135 / issue #627: checked-disposal-mode quarantine flag.
    // Set by bz_dict_mark_disposed (called instead of bz_dict_free in checked
    // builds); tested by bz_dict_is_disposed for method guards.
    int8_t      disposed;
    // §29.12 / issue #1232: modification epoch. Bumped on every mutation
    // (Add/Update/Remove/Clear). Captured by for-in codegen at loop start;
    // checked on each iteration — mismatch → InvalidOperationException.
    int64_t     mod_count;
    // fix #3026: kind tag (BZ_RUNTIME_KIND_DICT) set by bz_dict_alloc /
    // bz_dict_alloc_generic; reported by bz_runtime_kind. Since #8533 the
    // table is IDENTIFIED by its word-0 vtable, not by this field.
    int64_t     kind;
    // fix #8533 (§28.5 / §28.11, v0.357): what disposing this table through
    // an ERASED slot must run, recorded at CONSTRUCTION
    // (bz_dict_set_dyn_disposers) for exactly the reason #2608 records an
    // array's element disposer — the concrete type is known only there, and an
    // `IDisposable` slot cannot name it. The three are the typed free's own
    // three steps (the scope-end `dict` arm of LlvmBackend_Disposal.cpp):
    // release a string-element Set's co-owned keys, dispose an owning Set's
    // collection keys, dispose each live value. All null/zero (calloc) for a
    // table the runtime itself produced: nothing extra is run, which is the
    // pre-#8533 typed behaviour of a value-typed table and the leak direction
    // otherwise. Consulted ONLY by bz_dict_obj_dispose — the typed frees keep
    // taking their disposer from the static type.
    void      (*dyn_value_disposer)(void*);
    void      (*dyn_key_disposer)(void*);
    int8_t      dyn_string_keys;
    int8_t      dyn_stamped;   // the three above (and type_name) were recorded
    // The §8.5 default rendering (the qualified instantiation name) as the
    // string LITERAL codegen emitted (rc sentinel, never freed); null for a
    // runtime-produced table.
    void*       type_name;
    // fix #9376 (stdlib §4.8 / §4.9, spec §28.9, v0.360): the `Keys` view
    // snapshots this table holds a reference on (bz_dict_keys_view_t, newest
    // first). stdlib §4.9: "The view objects are owned by the collection and
    // handed out as receiver-sourced borrows ... they stay valid while the
    // collection lives". `keys_view_mod/count/order` record the table state
    // the newest snapshot was taken from, so an unmutated table hands it back
    // instead of growing a new one per read. Null/zero (calloc) for a table
    // no view was ever taken of.
    void*       keys_views;
    int64_t     keys_view_mod;
    int64_t     keys_view_count;
    int64_t     keys_view_order;
    // #9543 lane A (spec §28.9, v0.361): set once a stored VALUE has been
    // handed out of this table to a reader that took no reference of its own
    // (see `dict_lend_vals` below). Zero (calloc) for a table every reader of
    // which was a reference-taking one. Consulted only by the function-value
    // give-back (`dict_val_giveback`); never cleared.
    int8_t      fn_vals_lent;
    // #9543 lane C (spec §28.9 / §8.1, v0.361): the OBJECT pairing of a
    // `Dictionary<_, Object>` value / `Dictionary<Object, _>` key slot
    // (`bz_dict_objfn_pair`, stamped by the compiler while the table is
    // EMPTY). Every take and give-back of a stamped side tests the occupant
    // (`bz_obj_is_fnval`) and pairs a function value's object view by lane
    // A's rule; every other occupant is left exactly as on an unstamped
    // table. `fn_keys_lent` is the key side's `fn_vals_lent`; `fn_pins`
    // counts the reference-free reads in progress (a pinned `for`), during
    // which both sides read as lent. Zero (calloc) for every other table.
    int8_t      fn_obj_vals;
    int8_t      fn_obj_keys;
    int8_t      fn_keys_lent;
    int32_t     fn_pins;
    // fix #10127 (spec §28.11 / §28.9, v0.361; stdlib §4.8 / §5): the VALUE
    // column of a table whose values are runtime-managed `string` references
    // is a PAIRED slot — the table holds a reference of its OWN on the value
    // it stores.
    //
    // §28.11's *element slot policy* puts a `string` in the *runtime-managed
    // reference* row, whose borrowing-family column reads "shared
    // references": the store "stores the reference" — the collection holds a
    // reference of its OWN on the element — and the slot's own release gives
    // that reference back when the slot goes away (the house reading of this
    // row is #9361's, LlvmBackend_Setup.cpp). The `Add` / indexer-set /
    // literal insert paths have always taken that +1 (the codegen's
    // `isStrVal` arm: `emitStringRetain(val)`, LlvmBackend_Assign.cpp; the
    // `dictIsStringValue` predicate that picks the case, #8207,
    // LlvmBackend_Calls.cpp) and every release site gives it back (the
    // `stringElementReleaseThunk` the typed frees pass — `Clear`, `Remove`,
    // the scope-end free).
    //
    // The ToDictionary materialization path had NO insert-side take: the
    // runtime built the table itself, so the table's free released a
    // reference it never took (the over-release), and the key selector's +1
    // was never given back at all (the leak). stdlib §5's *What
    // materialization copies* (#2557) reads "Materialization gives the result
    // a new **container**, never a new **owner** for the elements" — so the
    // result's slot holds a reference of its OWN (the shared-reference slot)
    // and gives it back, while the SOURCE's own reference is untouched and
    // the source's disposal still reclaims the element.
    //
    // This flag marks the tables whose value column IS paired: the
    // ToDictionary materialization of a `string`-element source sets it, and
    // `dict_val_giveback` then gives each value back itself, WHATEVER disposer
    // the caller passed — the paired slot's give-back (§28.11's shared-
    // reference row), the same rule the function-value column follows
    // (`dict_objval_paired`, #9543 lane C). Zero (calloc) for every table
    // whose values are borrows, scalars, boxes or function values.
    int8_t      str_vals_paired;
};

// fix #9376: one `Keys` view snapshot (see bz_dict_t::keys_views). `arr` is
// the `Array<K>` snapshot codegen built (the same snapshot the `d.Keys`
// expression produces); `str_elems` is non-zero when K is `string`, whose
// slots each hold the +1 reference the decode minted. `refs` counts its
// holders: the table (until the table is freed) and each lazy enumerator
// whose source it is (until that enumerator is disposed). The last holder to
// let go frees it, so neither can strand the other.
//
// `orphaned` is set when the TABLE lets go while another holder still has
// the view — only reachable when the table dies under a live enumeration
// (its binding reassigned under a stored query). §4.9 bounds the view's
// lifetime by the table's, so an element a consumer copied out of it without
// a reference of its own is valid exactly while the TABLE lives; once the
// table has gone first nobody can say when the last such copy dies, so the
// last holder then frees the snapshot but leaves its strings unreleased (the
// bounded pre-#9376 leak, never a dangling read).
struct bz_dict_keys_view_t {
    bz_dict_keys_view_t* next;
    void*                arr;
    int64_t              refs;
    int32_t              str_elems;
    int32_t              orphaned;
};

// The views are read and adopted from whichever thread reads `d.Keys`; one
// mutex keeps the list consistent (never destroyed, as bz_coown_mutex).
static std::mutex& bz_dict_keys_view_mutex() {
    alignas(std::mutex) static unsigned char buf[sizeof(std::mutex)];
    static std::mutex* m = new (buf) std::mutex();
    return *m;
}

static void bz_dict_free_keys_views(bz_dict_t* d);  // defined below

// fix #4499 (spec §4.6 / §8.3, v0.306): read one code point out of a stored
// string key's raw buffer at code-point index `i`, honouring the key's storage
// width. Mirrors bezel_runtime_strings.cpp's `bz_str_cp`, which reads the same
// layout off a full bz_string; this one takes the (data, width) pair because a
// table entry is raw bytes, not a string object.
static inline uint32_t bz_key_cp(const char* d, int8_t w, int64_t i) {
    if (w == 2) return ((const uint16_t*)d)[i];
    if (w == 4) return ((const uint32_t*)d)[i];
    return ((const uint8_t*)d)[i];
}

// fix #4499: hash the key's CODE-POINT SEQUENCE, not its storage bytes.
// §8.3 requires `a.Equals(b)` ⇒ equal hashes, and §4.6 makes equality the
// code-point sequence with the storage width "invisible at the language
// level" — so the hash may not depend on the width either. Mixing each code
// point as four bytes makes the value width-independent by construction.
// (The pre-fix `fnv1a` mixed the first `len` BYTES — for a width>1 key that is
// the first `len/width` code points only, which is the collision this fixes.)
static uint32_t fnv1a_cp(const char* s, int64_t cp_len, int8_t w) {
    uint32_t h = 2166136261u;
    // fix #6540 (spec §8.4 / §3.6, v0.338): `null` is a KEY of its own, not an
    // absent one — §3.6 admits `T?` as hashable through §8.4's null-safe
    // wrapper, which "hashes `null` to one fixed implementation-defined
    // value". Without this the loop below would return the offset basis for
    // `cp_len == 0`, which is also the hash of the EMPTY STRING — so `null`
    // and `""` would share every bucket. Equality (bz_key_eq) still decides
    // that correctly, so this is a probe-quality fix, not a correctness one;
    // it is here because the spec asks for a fixed value OF ITS OWN and one is
    // free.
    if (!s) return h ^ 0x9E3779B9u;
    for (int64_t i = 0; i < cp_len; i++) {
        uint32_t c = bz_key_cp(s, w, i);
        h = (h ^ (uint8_t)( c        & 0xFFu)) * 16777619u;
        h = (h ^ (uint8_t)((c >>  8) & 0xFFu)) * 16777619u;
        h = (h ^ (uint8_t)((c >> 16) & 0xFFu)) * 16777619u;
        h = (h ^ (uint8_t)((c >> 24) & 0xFFu)) * 16777619u;
    }
    return h;
}

// fix #4499: string-key equality is §4.6's code-point-sequence equality. Equal
// widths take the memcmp fast path (same encoding, so byte equality IS code
// point equality); mixed widths decode both sides, so a width-2 and a width-1
// spelling of the same code points still compare equal — §4.6's width
// invisibility, and the same policy bz_str_compare_cp (#4487) applies to
// ordering.
static bool bz_key_eq(const char* a, int64_t alen, int8_t aw,
                      const char* b, int64_t blen, int8_t bw) {
    // fix #6540 (spec §8.4 / §3.6, v0.338): `null` is a KEY, equal only to
    // itself (§8.4: `null = null` is true, `null = nonNull` is false). It is
    // marked by a zero storage WIDTH — a value no real `bz_string` carries
    // (§4.6 widths are 1/2/4) — and its stored buffer is a real 1-byte
    // allocation, so every free/copy/snapshot path below is unchanged. The
    // rule is tested FIRST: an absent key has length 0 and would otherwise
    // compare equal to the empty string through the memcmp fast path below.
    bool anull = (aw == 0), bnull = (bw == 0);
    if (anull || bnull) return anull && bnull;
    if (alen != blen) return false;
    if (!a || !b) return a == b;
    if (aw == bw) {
        size_t wb = (size_t)(aw > 0 ? aw : 1);
        return memcmp(a, b, (size_t)alen * wb) == 0;
    }
    for (int64_t i = 0; i < alen; i++)
        if (bz_key_cp(a, aw, i) != bz_key_cp(b, bw, i)) return false;
    return true;
}

// fix #4493 (stdlib §4.17 ordering is K's CompareTo; stdlib §9.6 ordinal,
// code-point-based; spec §4.6): ordinal code-point order over two key buffers,
// each read at its OWN storage width. Returns -1/0/+1 (sign is the contract,
// stdlib §2.8). Byte order and NUL-terminated strcmp are both wrong here: a
// width-2 buffer's low bytes do not order code points, and a zero high byte
// would end a strcmp early. Same relation as bz_str_compare_cp (#4487).
static int bz_key_cmp_cp(const char* a, int64_t alen, int8_t aw,
                         const char* b, int64_t blen, int8_t bw) {
    // fix #6540 (spec §8.4 / §3.6, v0.338): an ABSENT key (the zero-width
    // marker) orders before every present key, and equal to another absent
    // key. The spec does not rank `null` against a present key, so this is a
    // RECORDED interpretation rather than a derived one — chosen because the
    // alternative readings (treat it as "" or leave it unordered) either
    // contradict §8.4's `null = null` or leave `bz_dict_min_key_str` /
    // `bz_dict_max_key_str` with two keys they cannot rank.
    bool anull = (aw == 0), bnull = (bw == 0);
    if (anull || bnull) return anull == bnull ? 0 : (anull ? -1 : 1);
    if (!a) alen = 0;
    if (!b) blen = 0;
    int64_t n = alen < blen ? alen : blen;
    for (int64_t i = 0; i < n; i++) {
        uint32_t ca = bz_key_cp(a, aw > 0 ? aw : 1, i);
        uint32_t cb = bz_key_cp(b, bw > 0 ? bw : 1, i);
        if (ca != cb) return ca < cb ? -1 : 1;
    }
    if (alen == blen) return 0;
    return alen < blen ? -1 : 1;
}

// fix #4499 (Defect B): copy a string key's raw bytes with malloc+memcpy.
// The pre-fix `strndup(k, k_len)` was wrong twice over: `k` is a bz_string
// data buffer, which is NOT a C string, and `k_len` is a code-point count, not
// a byte count. For a key holding a genuine U+0000 code point (a legal `char`,
// §4.5) strndup's internal strnlen stopped at the embedded NUL and returned a
// SHORTER allocation while the caller still recorded the full `key_len` —
// every later length-bounded read of that entry (dict_find's memcmp) then read
// past the allocation. Measured pre-fix: AddressSanitizer heap-buffer-overflow,
// "0 bytes after 2-byte region", on `d["a\u0000b"] := 1;` twice over.
// One extra width-sized zero slot terminates the copy the way bz_string's own
// buffers are terminated, keeping the ordering scans below (#4493) memory-safe
// (the code-point comparator reads by length, so the slot is defensive only).
static char* bz_key_dup(const char* k, int64_t cp_len, int8_t w) {
    size_t wb = (size_t)(w > 0 ? w : 1);
    size_t n  = (size_t)cp_len * wb;
    char* p = (char*)malloc(n + wb);
    if (!p) bz_alloc_fail("Dictionary<K,V> string key copy");
    if (n && k) memcpy(p, k, n);
    memset(p + n, 0, wb);
    return p;
}

// issue #622 / stdlib §4.8: append a bucket index to the insertion-order array.
static void dict_order_append(bz_dict_t* d, int64_t slot) {
    if (d->order_count == d->order_cap) {
        int64_t new_cap = d->order_cap < 8 ? 8 : d->order_cap * 2;
        // fix #1762 finding R5: same realloc anti-pattern as bz_array_grow, and
        // the same §31.4 posture — the write below is unconditional, so a
        // non-terminating failure would append past the un-grown buffer.
        int64_t* tmp = (int64_t*)realloc(d->order, (size_t)new_cap * sizeof(int64_t));
        if (!tmp) bz_alloc_fail("collection growth (Dictionary insertion-order array)");
        d->order = tmp;
        d->order_cap = new_cap;
    }
    d->order[d->order_count++] = slot;
}

// issue #622 / stdlib §4.8: mark a bucket index as removed in the order array
// (set its entry to -1). Linear scan — dictionaries are typically small.
static void dict_order_remove(bz_dict_t* d, int64_t slot) {
    for (int64_t i = 0; i < d->order_count; i++) {
        if (d->order[i] == slot) {
            d->order[i] = -1;
            return;
        }
    }
}

// fix #4499: `klen` is a CODE-POINT count and `kw` the operand's storage width
// (§4.6); the pre-fix signature carried only `klen` and used it as a byte count
// in the memcmp, which is the truncation/collision defect. Equality is
// delegated to bz_key_eq (code-point equality, width-independent).
static int64_t dict_find(bz_dict_t* d, const char* k, int64_t klen, int8_t kw,
                         uint32_t h) {
    int64_t mask = d->capacity - 1;
    int64_t idx = h & mask;
    for (int64_t probe = 0; probe < d->capacity; probe++) {
        int64_t i = (idx + probe) & mask;
        bz_entry_t& e = d->buckets[i];
        if (!e.key && !e.deleted) return -(i + 1); // empty: not found, insert here
        if (e.deleted) continue;
        if (e.hash == h && bz_key_eq(e.key, e.key_len, e.key_w, k, klen, kw))
            return i; // found
    }
    return -1; // table full (shouldn't happen with load factor management)
}

static void dict_rehash(bz_dict_t* d) {
    int64_t old_cap = d->capacity;
    bz_entry_t* old = d->buckets;
    int64_t new_cap = old_cap < 8 ? 8 : old_cap * 2;
    // §31.4: a failed rehash allocation terminates. Checking here is what makes
    // #2239's ctor hardening actually reachable — without it, `capacity` is
    // advanced past a NULL `buckets` and the very next insert writes through
    // NULL, which is the crash #2239 set out to remove.
    d->buckets = (bz_entry_t*)calloc((size_t)new_cap, sizeof(bz_entry_t));
    if (!d->buckets) bz_alloc_fail("collection growth (Dictionary bucket array)");
    d->capacity = new_cap;
    d->count = 0;

    // issue #622 / stdlib §4.8: build a translation table old_slot → new_slot
    // so we can compact and remap the order array after re-inserting all entries.
    int64_t* slot_map = (int64_t*)malloc((size_t)old_cap * sizeof(int64_t));
    if (!slot_map) bz_alloc_fail("collection growth (Dictionary rehash slot map)");
    for (int64_t i = 0; i < old_cap; i++) slot_map[i] = -1;

    for (int64_t i = 0; i < old_cap; i++) {
        bz_entry_t& e = old[i];
        if (!e.key || e.deleted) continue;
        // Re-insert into new buckets, record new slot index.
        int64_t pos = e.hash & (new_cap - 1);
        for (int64_t p = 0; p < new_cap; p++) {
            int64_t j = (pos + p) & (new_cap - 1);
            if (!d->buckets[j].key) {
                d->buckets[j] = e;
                d->count++;
                slot_map[i] = j;
                break;
            }
        }
    }
    free(old);

    // Compact the order array: skip tombstones (-1 entries), translate surviving
    // old bucket indices to their new positions via slot_map.
    int64_t new_oc = 0;
    for (int64_t i = 0; i < d->order_count; i++) {
        int64_t old_slot = d->order[i];
        if (old_slot < 0) continue;                  // tombstone: skip
        int64_t new_slot = (old_slot < old_cap) ? slot_map[old_slot] : -1;
        if (new_slot >= 0)
            d->order[new_oc++] = new_slot;
    }
    d->order_count = new_oc;
    free(slot_map);
}

// ---------------------------------------------------------------------------
// #9543 lane A (§28.9 / §28.11, v0.361; stdlib §4.8, §4.17): the function
// VALUE slot of a `Dictionary` / `SortedDictionary` holds a reference.
//
// §28.9: a function-typed value's "lifetime is managed by the runtime without
// user involvement", so a function value READ out of a table must stay
// callable for as long as the reader holds it — whatever the table does next
// (`Remove`, `Clear`, an overwrite, its own death). The slot's reference is
// given back by ONE routine (`dict_fnval_giveback`), and that routine — not
// the list of read spellings the compiler knows — is what keeps a reader
// safe. Three facts make it so:
//
//   1. EVERY value leaves a `bz_dict_t` through one of four entry points
//      (`bz_dict_try_get_str` / `_gen`, `bz_dict_values_str` / `_gen`;
//      codegen never reads the struct, and the pop / drain entry points move
//      the value out with its reference). Those four record the hand-out on
//      the table (`fn_vals_lent`): the table has LENT a value, and a plain
//      copy of it may be anywhere.
//   2. A slot's reference is one of two kinds. A store of a fresh value moves
//      the producer's reference into the slot: a reference this function
//      value has always had (before the slot was paired it simply stayed
//      there for good). A store of any other value retains: an EXTRA
//      reference, counted on the cell (`bz_dict_fnval_take`).
//   3. Giving an EXTRA reference back leaves the cell with every reference it
//      would have had without the pairing, so it is always sound, lent or
//      not. Giving back one of the other kind is sound only while no plain
//      copy can exist: it is WITHHELD once the cell has been lent, and the
//      cell remembers that one was dropped (`owed`), after which a lent cell
//      keeps even its extra references.
//
// So a value that was lent keeps, at worst, a reference it kept before the
// slot was paired (a leak, never a use-after-free), and a value that was only
// ever stored from a live source is given back in full whatever was read.
//
// A reader that takes a reference of its own before anything else can run
// calls the `_tracked` twin of the entry point: the same read with no record.
// Which readers are tracked is a matter of PRECISION only — an untracked read
// route costs a leak of a fresh value, not memory safety.
//
// `bz_dict_fnval_release`, the disposer the compiler installs, is a NO-OP when
// called directly: the release happens in `dict_val_giveback`, behind the
// rule above, so a caller that runs the disposer over values it pulled out of
// a table itself cannot bypass it (it leaks instead).
// ---------------------------------------------------------------------------
extern "C" void bz_closure_retain(void* c);
extern "C" void bz_closure_release(void* c);
extern "C" void bz_dict_fnval_release(void* v) { (void)v; }

static inline void dict_lend_vals(bz_dict_t* d) {
    // A table may be read from several threads at once (§30): the store is
    // idempotent, and the load keeps a read-mostly table's header line clean.
    if (!__atomic_load_n(&d->fn_vals_lent, __ATOMIC_RELAXED))
        __atomic_store_n(&d->fn_vals_lent, (int8_t)1, __ATOMIC_RELAXED);
}

// A paired slot stores a value that is NOT a fresh producer's: the slot takes
// a reference of its own, and the cell counts it as an EXTRA one (saturating:
// an uncounted extra reference is merely treated as the other kind).
extern "C" void bz_dict_fnval_take(void* v) {
    uint8_t* c = (uint8_t*)bz_closure_base(v);
    if (!c) return;
    bz_closure_retain(c);
    // fix #10670 (§28.9 / §28.11, v0.361): a PAIRED store happened, so the
    // slot holds the pending scan keep's reference of its own (the call site
    // does not give it back).
    objfn_keep_held(c);
    uint32_t* xp = (uint32_t*)(c + BZ_CLOSURE_SLOT_EXTRA_OFFSET);
    uint32_t x = __atomic_load_n(xp, __ATOMIC_RELAXED);
    while (x < UINT32_MAX &&
           !__atomic_compare_exchange_n(xp, &x, x + 1, true,
                                        __ATOMIC_ACQ_REL, __ATOMIC_RELAXED)) {
    }
}

// Give one slot reference of the function value `v` back. `lent`: the slot
// belongs to a table that has lent a value (null table: a reference that was
// never in a table, `bz_dict_fnval_drop`).
static void dict_fnval_giveback(bool lent, void* v) {
    uint8_t* c = (uint8_t*)bz_closure_base(v);
    if (!c) return;
    uint8_t* lp = c + BZ_CLOSURE_SLOT_LENT_OFFSET;
    uint8_t* op = c + BZ_CLOSURE_SLOT_OWED_OFFSET;
    uint32_t* xp = (uint32_t*)(c + BZ_CLOSURE_SLOT_EXTRA_OFFSET);
    if (lent) __atomic_store_n(lp, (uint8_t)1, __ATOMIC_RELEASE);
    const bool cellLent = __atomic_load_n(lp, __ATOMIC_ACQUIRE) != 0;
    // A lent cell that has already lost a reference it used to keep: every
    // reference it still has may be the one a plain copy relies on.
    if (cellLent && __atomic_load_n(op, __ATOMIC_ACQUIRE)) return;
    // An extra reference: the cell is left as it would be without the pairing.
    uint32_t x = __atomic_load_n(xp, __ATOMIC_RELAXED);
    while (x > 0) {
        if (__atomic_compare_exchange_n(xp, &x, x - 1, true,
                                        __ATOMIC_ACQ_REL, __ATOMIC_RELAXED)) {
            bz_closure_release(c);
            return;
        }
    }
    // A reference the value has always had. A plain copy may rely on it.
    if (cellLent) return;
    __atomic_store_n(op, (uint8_t)1, __ATOMIC_RELEASE);
    bz_closure_release(c);
}


// A fresh producer's reference that a store did NOT put in a slot (`TryAdd`
// on a key that is present): dropped under the same rule as a slot's.
extern "C" void bz_dict_fnval_drop(void* v) { dict_fnval_giveback(false, v); }

// #9543 lane C (spec §28.9 / §8.1, v0.361): the Object-slot pairing of a
// stamped table (bz_dict_t::fn_obj_vals / fn_obj_keys). An Object KEY is the
// 8-byte pointer stored in the key copy.
static inline bool dict_vals_read_lent(bz_dict_t* d) {
    return __atomic_load_n(&d->fn_vals_lent, __ATOMIC_RELAXED) != 0 ||
           __atomic_load_n(&d->fn_pins, __ATOMIC_RELAXED) > 0;
}
static inline bool dict_keys_read_lent(bz_dict_t* d) {
    return __atomic_load_n(&d->fn_keys_lent, __ATOMIC_RELAXED) != 0 ||
           __atomic_load_n(&d->fn_pins, __ATOMIC_RELAXED) > 0;
}
static inline bool dict_objval_paired(const bz_dict_t* d, void* v) {
    return d && d->fn_obj_vals && v && bz_obj_is_fnval(v);
}
static inline void* dict_objkey_of(const bz_dict_t* d, const void* key) {
    if (!d || !d->fn_obj_keys || !key || d->key_size != 8) return nullptr;
    void* k = *(void* const*)key;
    return (k && bz_obj_is_fnval(k)) ? k : nullptr;
}
static inline void dict_objval_take(bz_dict_t* d, void* v) {
    if (dict_objval_paired(d, v)) bz_dict_fnval_take(v);
}
static inline void dict_objval_giveback(bz_dict_t* d, void* v) {
    if (dict_objval_paired(d, v)) dict_fnval_giveback(dict_vals_read_lent(d), v);
}
static inline void dict_objkey_take(bz_dict_t* d, const void* key) {
    if (void* k = dict_objkey_of(d, key)) bz_dict_fnval_take(k);
}
static inline void dict_objkey_giveback(bz_dict_t* d, const void* key,
                                        bool lent) {
    if (void* k = dict_objkey_of(d, key))
        dict_fnval_giveback(lent || dict_keys_read_lent(d), k);
}
static inline void dict_lend_keys(bz_dict_t* d) {
    if (d && d->fn_obj_keys &&
        !__atomic_load_n(&d->fn_keys_lent, __ATOMIC_RELAXED))
        __atomic_store_n(&d->fn_keys_lent, (int8_t)1, __ATOMIC_RELAXED);
}
// Stamp an EMPTY table (`vals`: its values are Object slots; `keys`: its
// 8-byte keys are). A table that already holds entries is left unstamped.
extern "C" void bz_dict_objfn_pair(void* dp, int32_t vals, int32_t keys) {
    auto* d = (bz_dict_t*)dp;
    if (!d || d->count != 0 || d->disposed) return;
    if (vals) d->fn_obj_vals = 1;
    if (keys && d->key_size == 8) d->fn_obj_keys = 1;
}
// A FRESH producer's function value `v` was just stored into stamped table
// `dp` as a value (`_val`) or a key (`_key`): the store counted an extra
// reference; the producer's own becomes the slot's. Nothing if nothing was
// counted, and nothing for an unstamped side (its store took nothing).
// A scan of table `dp` by a call site that holds `bz_objfn_scan_begin`'s
// reference: only a key-stamped table's probes are guarded (`dict_find_gen`),
// so a scan of any other table counts as a sighting (the call site keeps its
// reference: a leak, never a release).
extern "C" void bz_objfn_scan_dict_note(void* dp) {
    auto* d = (bz_dict_t*)dp;
    if (!d || !d->fn_obj_keys) ++bz_objfn_scan_seen;
}
extern "C" void bz_dict_objfn_adopt_val(void* dp, void* v) {
    if (dict_objval_paired((bz_dict_t*)dp, v)) seq_fnval_adopt(v);
    // fix #10670 (§28.9 / §28.11, v0.361): an UNPAIRED table's store took NO
    // reference of its own: the slot holds the CALLER's reference, so the
    // call site must not give it back.
    else objfn_keep_held(bz_closure_base(v));
}
extern "C" void bz_dict_objfn_adopt_key(void* dp, void* v) {
    auto* d = (bz_dict_t*)dp;
    if (d && d->fn_obj_keys && v && bz_obj_is_fnval(v)) seq_fnval_adopt(v);
    // fix #10670 (§28.9 / §28.11, v0.361): as above, an UNPAIRED table's
    // store took no reference of its own.
    else objfn_keep_held(bz_closure_base(v));
}
// The store of a closure LOCAL that releases its own reference at its scope
// end (`seq_fnval_relieved`): a stamped side re-counts the store's extra
// reference as one the value always had; an unstamped side took nothing, so
// the slot takes one here that it never gives back (a leak, never a release).
// The dictionary VALUE slot's twin (`Dictionary<K, F>`): the store of a
// closure local that releases its own reference at its scope end.
extern "C" void bz_dict_fnval_relieved(void* v) {
    if (v) seq_fnval_relieved(true, v);
}
extern "C" void bz_dict_objfn_relieved_val(void* dp, void* v) {
    auto* d = (bz_dict_t*)dp;
    if (!d || !v || !bz_obj_is_fnval(v)) return;
    seq_fnval_relieved(d->fn_obj_vals != 0, v);
}
extern "C" void bz_dict_objfn_relieved_key(void* dp, void* v) {
    auto* d = (bz_dict_t*)dp;
    if (!d || !v || !bz_obj_is_fnval(v)) return;
    seq_fnval_relieved(d->fn_obj_keys != 0, v);
}
extern "C" void bz_dict_objfn_pin(void* dp) {
    auto* d = (bz_dict_t*)dp;
    if (d && (d->fn_obj_vals || d->fn_obj_keys))
        __atomic_add_fetch(&d->fn_pins, 1, __ATOMIC_RELAXED);
}
extern "C" void bz_dict_objfn_unpin(void* dp) {
    auto* d = (bz_dict_t*)dp;
    if (d && (d->fn_obj_vals || d->fn_obj_keys) &&
        __atomic_load_n(&d->fn_pins, __ATOMIC_RELAXED) > 0)
        __atomic_sub_fetch(&d->fn_pins, 1, __ATOMIC_RELAXED);
}

// Let the value `v` of table `d` go: the function-value give-back when the
// disposer is `bz_dict_fnval_release`, every other disposer unchanged.
static inline void dict_val_giveback(bz_dict_t* d, void (*dispose_val)(void*),
                                     void* v) {
    // #9543 lane C: a stamped table's function-value occupant goes back by
    // the rule whatever disposer the caller passed (an `Object` value has
    // none); every other occupant keeps the caller's.
    if (dict_objval_paired(d, v)) {
        dict_objval_giveback(d, v);
        return;
    }
    // fix #10127 (spec §28.11 / §28.9, v0.361; stdlib §4.8 / §5): a table whose
    // value column is PAIRED (the flag `str_vals_paired`, set by the
    // ToDictionary materialization of a `string`-element source) holds a
    // reference of its OWN per stored value, so the give-back is the table's
    // own — WHATEVER disposer the caller passed. The caller's disposer is
    // suppressed, so the reference is given back exactly once: a `using var`
    // free (which passes the `stringElementReleaseThunk`) and a plain-`var`
    // free (which passes none, because the ToDictionary result's reclaim
    // carries no per-value disposer) both land here.
    if (d && d->str_vals_paired) {
        if (v) bz_string_release(v);
        return;
    }
    if (!dispose_val || !v) return;
    if (dispose_val == bz_dict_fnval_release) {
        dict_fnval_giveback(
            __atomic_load_n(&d->fn_vals_lent, __ATOMIC_RELAXED) != 0, v);
        return;
    }
    dispose_val(v);
}

// fix #2239 / stdlib §4.8 / spec §31.4: OOM-harden the string-key Dictionary
// ctor. Pre-fix called calloc(1, sizeof(bz_dict_t)) and calloc(8,
// sizeof(bz_entry_t)) without null-checking; a failed buckets allocation left
// d->buckets == nullptr and the first bz_dict_set_str dereferenced
// d->buckets[ins].key = ... to SIGSEGV.
//
// Returning NULL (the first cut of this fix) did not remove that crash — it
// moved it one line, to bz_dict_set_str's unchecked `d->count` read, because
// neither the codegen ctor site nor any bz_dict_* entry point checks for a
// null handle. §31.4 requires termination anyway, so terminate at the
// allocation itself, where the report can name what failed.
void* bz_dict_alloc(void) {
    auto* d = (bz_dict_t*)calloc(1, sizeof(bz_dict_t));
    if (!d) bz_alloc_fail("Dictionary<K,V> header");
    d->vtable = (void*)bz_dict_vtable;  // fix #8533
    d->kind = BZ_RUNTIME_KIND_DICT;  // fix #3026
    d->capacity = 8;
    d->buckets = (bz_entry_t*)calloc(8, sizeof(bz_entry_t));
    if (!d->buckets) bz_alloc_fail("Dictionary<K,V> bucket array");
    // issue #622: order array starts null; lazily grown on first insert.
    // order_count and order_cap are zero from calloc.
    return d;
}

void bz_dict_free(void* dp, void (*dispose_val)(void*)) {
    if (!dp) return;
    auto* d = (bz_dict_t*)dp;
    // §28.2 v0.135 / issue #627: in checked-disposal builds, bz_dict_mark_disposed
    // quarantines the header (disposed=1, buckets freed) without freeing the block.
    // A subsequent scope-end bz_dict_free must be a no-op — skip if already disposed.
    if (d->disposed) return;
    for (int64_t i = 0; i < d->capacity; i++) {
        bz_entry_t& e = d->buckets[i];
        if (e.key && !e.deleted) {
            dict_objkey_giveback(d, e.key, false);  // #9543 lane C
            free(e.key);
            dict_val_giveback(d, dispose_val, e.val);
        }
    }
    free(d->buckets);
    free(d->order);  // issue #622: release the insertion-order tracking array
    bz_dict_free_keys_views(d);  // fix #9376: the views die with the table
    free(d);
}

// §28.2 v0.135 / issue #627: checked-disposal-mode quarantine for bz_dict_t.
// Mirrors bz_array_mark_disposed: disposes values, frees the bucket/order
// arrays, marks disposed=1 on the header, but does NOT free the header block —
// keeping it alive so subsequent method-entry guards can read the disposed flag.
// Idempotent (safe to call twice). Deliberate memory leak in checked (debug)
// builds, consistent with the class-instance and array quarantine patterns.
void bz_dict_mark_disposed(void* dp, void (*dispose_val)(void*)) {
    if (!dp) return;
    auto* d = (bz_dict_t*)dp;
    if (d->disposed) return;  // idempotent
    for (int64_t i = 0; i < d->capacity; i++) {
        bz_entry_t& e = d->buckets[i];
        if (e.key && !e.deleted) {
            dict_objkey_giveback(d, e.key, false);  // #9543 lane C
            free(e.key);
            dict_val_giveback(d, dispose_val, e.val);
        }
    }
    free(d->buckets);
    d->buckets = nullptr;
    d->count = 0;
    free(d->order);
    d->order = nullptr;
    d->order_count = 0;
    d->disposed = 1;
    bz_dict_free_keys_views(d);  // fix #9376: the views die with the table
    // Do NOT free(d) — header stays alive for the disposed-flag guard.
}

// fix #9376 (stdlib §4.8 / §4.9, spec §28.9 / §28.11, v0.360): the `Keys`
// view a lazy LINQ chain reads.
//
// THE DEFECT. `d.Keys.Take(1)` (and Where/Select/Skip/Concat/GroupBy/...)
// built a FRESH `Array<K>` snapshot for the source — a header, a backing
// store and, for a string K, one +1 string per key — and wrapped it with the
// BORROWING `bz_lazy_from_array`. Nothing owned the snapshot, so every read
// leaked it (the 96-byte calloc is its `bz_array_t` header). Two earlier
// attempts made the LAZY the sole owner and released the strings at the
// pipeline's dispose, which turned the leak into use-after-frees: a drain
// retains its elements only AFTER the dispose (ToArray), and a GroupBy's
// groupings, a SelectMany or a Concat/Union branch pass the source's own
// strings through without taking a reference.
//
// THE RULE. stdlib §4.9 (and §4.8 by reference): the views "are owned by the
// collection and handed out as receiver-sourced borrows ... they stay valid
// while the collection lives". So the TABLE holds the snapshot for its whole
// life: every pointer any consumer copied out of it stays valid as long as
// §4.9 says the view does, whatever the consumer is. The enumerator built
// over the view ALSO holds it, until its dispose, so a table that dies first
// (its binding reassigned under a stored query) cannot free it under a live
// enumeration. Each holder releases exactly once, and the last frees the
// snapshot and its `string` Keys (§28.9).
//
// REUSE. A table that has not changed since its newest snapshot hands the
// same snapshot back, so reading `d.Keys` in a loop does not grow the list.
// "Not changed" is the structural-modification epoch AND the live / ordered
// populations, so a key-set change that some mutator failed to count as a
// modification still forces a fresh snapshot. A snapshot superseded by a
// mutation keeps the table's reference until the table is freed: an element
// a consumer copied out of it (a lent grouping, a ToArray result before its
// retain) stays valid exactly as long as §4.9 promises.

static void bz_dict_keys_view_unref_locked(bz_dict_keys_view_t* v,
                                           bz_dict_keys_view_t** dead) {
    if (--v->refs == 0) { v->next = *dead; *dead = v; }
}

static void bz_dict_keys_view_free_dead(bz_dict_keys_view_t* v) {
    while (v) {
        bz_dict_keys_view_t* next = v->next;
        bz_array_free(v->arr, (v->str_elems && !v->orphaned)
                                  ? bz_string_release : nullptr);
        free(v);
        v = next;
    }
}

// The table's newest view, with a reference taken for the caller, while the
// table is unchanged since it was taken; else null (the caller builds one).
extern "C" void* bz_dict_keys_view_acquire(void* dp) {
    auto* d = (bz_dict_t*)dp;
    if (!d) return nullptr;
    std::lock_guard<std::mutex> lk(bz_dict_keys_view_mutex());
    auto* v = (bz_dict_keys_view_t*)d->keys_views;
    if (!v || d->disposed) return nullptr;
    if (d->keys_view_mod != d->mod_count || d->keys_view_count != d->count ||
        d->keys_view_order != d->order_count)
        return nullptr;
    v->refs++;
    return v;
}

// Wrap a freshly built snapshot `arr` as a view: one reference for the
// caller and, unless the table is null or quarantined, one for the table
// `dp`, which also makes it the table's newest view.
extern "C" void* bz_dict_keys_view_adopt(void* dp, void* arr,
                                         int32_t str_elems) {
    auto* d = (bz_dict_t*)dp;
    auto* v = (bz_dict_keys_view_t*)calloc(1, sizeof(bz_dict_keys_view_t));
    if (!v) bz_alloc_fail("Dictionary<K,V> Keys view");
    v->arr = arr;
    v->str_elems = str_elems;
    v->refs = 1;
    if (!d) return v;
    std::lock_guard<std::mutex> lk(bz_dict_keys_view_mutex());
    if (d->disposed) return v;
    v->refs++;
    v->next = (bz_dict_keys_view_t*)d->keys_views;
    d->keys_views = v;
    d->keys_view_mod = d->mod_count;
    d->keys_view_count = d->count;
    d->keys_view_order = d->order_count;
    return v;
}

// The `Array<K>` snapshot a view wraps.
extern "C" void* bz_dict_keys_view_array(void* vp) {
    return vp ? ((bz_dict_keys_view_t*)vp)->arr : nullptr;
}

// Take one more reference on a view the caller already holds one on.
static void bz_dict_keys_view_retain(void* vp) {
    if (!vp) return;
    std::lock_guard<std::mutex> lk(bz_dict_keys_view_mutex());
    ((bz_dict_keys_view_t*)vp)->refs++;
}

// Drop the caller's reference (an enumerator's, at its dispose).
extern "C" void bz_dict_keys_view_release(void* vp) {
    if (!vp) return;
    bz_dict_keys_view_t* dead = nullptr;
    {
        std::lock_guard<std::mutex> lk(bz_dict_keys_view_mutex());
        bz_dict_keys_view_unref_locked((bz_dict_keys_view_t*)vp, &dead);
    }
    bz_dict_keys_view_free_dead(dead);
}

// Drop the table's reference on each of its views (the table is being freed
// or quarantined).
static void bz_dict_free_keys_views(bz_dict_t* d) {
    bz_dict_keys_view_t* dead = nullptr;
    {
        std::lock_guard<std::mutex> lk(bz_dict_keys_view_mutex());
        auto* v = (bz_dict_keys_view_t*)d->keys_views;
        d->keys_views = nullptr;
        while (v) {
            bz_dict_keys_view_t* next = v->next;
            if (v->refs > 1) v->orphaned = 1;  // another holder outlives us
            bz_dict_keys_view_unref_locked(v, &dead);
            v = next;
        }
    }
    bz_dict_keys_view_free_dead(dead);
}

// §28.2 v0.135 / issue #627: return non-zero if the dict has been disposed
// via bz_dict_mark_disposed (checked mode only).
int8_t bz_dict_is_disposed(void* dp) {
    if (!dp) return 0;
    return ((bz_dict_t*)dp)->disposed;
}

// fix #8533 (§28.5 / §28.11, v0.357): record what an erased disposal of this
// table must run (see the `dyn_*` fields) and its §8.5 name. Codegen emits
// one call per `new` / literal of a dict-backed built-in, where the concrete
// type is known, and — with `only_if_unset` — one after a CALL whose static
// result type is such a built-in, so a table the RUNTIME allocated
// (Environment.Variables, a lazy pipeline's ToDictionary, …) is recorded too
// while one already recorded at its construction is never overwritten (the
// #6891 shape, bz_array_stamp_if_unset). Null-safe, and a no-op on anything
// that is not a bz_dict_t (an array-backed Set).
extern "C" void bz_dict_set_dyn_disposers(void* dp,
                                          void (*dispose_val)(void*),
                                          void (*dispose_key)(void*),
                                          int8_t string_keys,
                                          void* type_name,
                                          int32_t only_if_unset) {
    if (!dp || !bz_word0_is(dp, (void*)bz_dict_vtable)) return;
    auto* d = (bz_dict_t*)dp;
    if (only_if_unset && d->dyn_stamped) return;
    d->dyn_value_disposer = dispose_val;
    d->dyn_key_disposer = dispose_key;
    d->dyn_string_keys = string_keys;
    d->type_name = type_name;
    d->dyn_stamped = 1;
}

// fix #8533 (§28.4 step 2 / §28.5, v0.357): bz_dict_vtable's Dispose slot —
// the CLASS-protocol Dispose of a dict-backed built-in, reached when the
// table is discharged through an `IDisposable` (or other erased) slot. It
// runs the typed free's own steps with the disposers recorded in the header
// and leaves the header for the caller's reclaim step (bz_dict_mark_disposed
// frees the buckets and the order array and keeps the block), exactly as
// bz_array_obj_dispose does for an array. Idempotent (§28.4): a second call
// finds `disposed` set.
extern "C" void bz_dict_obj_dispose(void* dp) {
    if (!dp) return;
    auto* d = (bz_dict_t*)dp;
    if (d->disposed) return;
    if (d->dyn_string_keys) bz_set_string_keys_release(dp);
    if (d->dyn_key_disposer) bz_set_coll_keys_dispose(dp, d->dyn_key_disposer);
    bz_dict_mark_disposed(dp, d->dyn_value_disposer);
}

// `bz_runtime_dispose`'s table arm: the steps of the slot above, and the block. A
// table without a record frees its buckets only.
static void bz_dict_free_recorded(void* dp) {
    auto* d = (bz_dict_t*)dp;
    if (!d->disposed) {
        if (d->dyn_string_keys) bz_set_string_keys_release(dp);
        if (d->dyn_key_disposer) bz_set_coll_keys_dispose(dp, d->dyn_key_disposer);
    }
    bz_dict_free(dp, d->dyn_value_disposer);
}

// bz_dict_vtable's ToString slot: §8.5's default, the qualified type name —
// the instantiation name stamped at construction, else the head alone (a
// table the runtime produced), as bz_array_obj_tostring does.
extern "C" void* bz_dict_obj_tostring(void* dp) {
    if (dp && ((bz_dict_t*)dp)->type_name) return ((bz_dict_t*)dp)->type_name;
    static const char name[] = "System.Collections.Generic.Dictionary";
    return bz_make_string(name, (int64_t)(sizeof(name) - 1));
}

bool bz_dict_try_get_str_tracked(void* dp, const char* k, int64_t k_len,
                                 int8_t k_w, void** out) {
    auto* d = (bz_dict_t*)dp;
    // fix #6540 (spec §8.4 / §3.6, v0.338): the pre-fix `|| !k` short-circuit
    // read a null KEY as "no such entry", which cannot tell `ContainsKey(null)`
    // after `Add(null, v)` from a lookup of a key that was never added. §8.4
    // makes `null = null` true, so a null key is a key: with the zero-width
    // marker in `k_w` it now hashes and compares like any other, and the
    // `bz_key_dup(nullptr, 0, w)` store in `bz_dict_set_str` needs no change
    // (its `if (n && k) memcpy` already skips the copy).
    if (!d) return false;
    uint32_t h = fnv1a_cp(k, k_len, k_w);
    int64_t idx = dict_find(d, k, k_len, k_w, h);
    if (idx < 0) return false;
    if (out) *out = d->buckets[idx].val;
    return true;
}

// #9543 lane A: the value read every codegen site calls. It records the
// hand-out (`dict_lend_vals`); `bz_dict_try_get_str_tracked` is the same read
// for a reader that takes a reference of its own (see `dict_val_giveback`).
bool bz_dict_try_get_str(void* dp, const char* k, int64_t k_len, int8_t k_w,
                         void** out) {
    if (!bz_dict_try_get_str_tracked(dp, k, k_len, k_w, out)) return false;
    if (out) dict_lend_vals((bz_dict_t*)dp);
    return true;
}

void bz_dict_set_str(void* dp, const char* k, int64_t k_len, int8_t k_w,
                     void* val) {
    auto* d = (bz_dict_t*)dp;
    // Rehash at 75% load
    if (d->count * 4 >= d->capacity * 3) dict_rehash(d);
    uint32_t h = fnv1a_cp(k, k_len, k_w);
    int64_t idx = dict_find(d, k, k_len, k_w, h);
    if (idx >= 0) {
        // Key already present: update value, no order change (§4.8).
        // fix #4606 / §29.12, v0.307: an element-level write to a present key
        // is NOT structural ("dict[existingKey] := v updating a present key
        // ... leaves the enumerator valid") — do not bump mod_count here.
        // #9543 lane C: a stamped table takes the new value's reference
        // first (a self-overwrite still holds it) and gives the old one back.
        void* prev = d->buckets[idx].val;
        dict_objval_take(d, val);
        d->buckets[idx].val = val;
        dict_objval_giveback(d, prev);
        return;
    }
    // Fresh insertion: record slot in insertion order (§4.8 / issue #622).
    int64_t ins = -(idx + 1);
    d->buckets[ins].key = bz_key_dup(k, k_len, k_w);   // fix #4499 (was strndup)
    d->buckets[ins].key_len = k_len;
    d->buckets[ins].key_w = k_w;                       // fix #4499
    dict_objval_take(d, val);  // #9543 lane C
    d->buckets[ins].val = val;
    d->buckets[ins].hash = h;
    d->buckets[ins].deleted = false;
    dict_order_append(d, ins);
    d->count++;
    d->mod_count++;  // §29.12 / #1232: structural mutation
}

// issue #388 / stdlib §4.9: OwningDictionary<string,V>'s `set(owned)` indexer.
// If `k` is already present, dispose the value stored under it before replacing
// it (exactly-once disposal of the displaced owner); a fresh key just inserts.
void bz_dict_set_str_disposing(void* dp, const char* k, int64_t k_len,
                               int8_t k_w, void* val,
                               void (*dispose_val)(void*)) {
    auto* d = (bz_dict_t*)dp;
    if (!d) return;
    uint32_t h = fnv1a_cp(k, k_len, k_w);
    int64_t idx = dict_find(d, k, k_len, k_w, h);
    if (idx >= 0) {
        // fix #4606 / §29.12, v0.307: value update of a present key is not
        // structural — no mod_count bump (see bz_dict_set_str above).
        dict_objval_take(d, val);  // #9543 lane C (before the give-back)
        dict_val_giveback(d, dispose_val, d->buckets[idx].val);
        d->buckets[idx].val = val;
        return;
    }
    bz_dict_set_str(dp, k, k_len, k_w, val);  // fresh key: bz_dict_set_str bumps mod_count
}

bool bz_dict_remove_str(void* dp, const char* k, int64_t k_len, int8_t k_w) {
    auto* d = (bz_dict_t*)dp;
    uint32_t h = fnv1a_cp(k, k_len, k_w);
    int64_t idx = dict_find(d, k, k_len, k_w, h);
    if (idx < 0) return false;
    dict_order_remove(d, idx);  // issue #622: untrack this slot from insertion order
    dict_objval_giveback(d, d->buckets[idx].val);  // #9543 lane C
    free(d->buckets[idx].key);
    d->buckets[idx].key = nullptr;
    d->buckets[idx].deleted = true;
    d->count--;
    d->mod_count++;  // §29.12 / #1232: structural mutation
    return true;
}

// issue M1 / stdlib §4.9: OwningDictionary<string,V>.Remove(key) must dispose
// the removed owned value (exactly-once disposal), then unlink the entry.
// Mirrors bz_dict_clear's per-entry dispose pattern. The non-owning
// Dictionary.Remove still calls bz_dict_remove_str (no disposer).
bool bz_dict_remove_str_disposing(void* dp, const char* k, int64_t k_len,
                                  int8_t k_w, void (*dispose_val)(void*)) {
    auto* d = (bz_dict_t*)dp;
    uint32_t h = fnv1a_cp(k, k_len, k_w);
    int64_t idx = dict_find(d, k, k_len, k_w, h);
    if (idx < 0) return false;
    dict_order_remove(d, idx);  // issue #622: untrack this slot from insertion order
    dict_val_giveback(d, dispose_val, d->buckets[idx].val);
    dict_objkey_giveback(d, d->buckets[idx].key, false);  // #9543 lane C
    free(d->buckets[idx].key);
    d->buckets[idx].key = nullptr;
    d->buckets[idx].val = nullptr;
    d->buckets[idx].deleted = true;
    d->count--;
    d->mod_count++;  // §29.12 / #1232: structural mutation
    return true;
}

bool bz_dict_contains_str(void* dp, const char* k, int64_t k_len, int8_t k_w) {
    return bz_dict_try_get_str(dp, k, k_len, k_w, nullptr);
}

int64_t bz_dict_count(void* dp) {
    return dp ? ((bz_dict_t*)dp)->count : 0;
}

// fix #4499: the snapshot hands back THREE parallel arrays — the raw key
// bytes, the code-point count, and the storage WIDTH — because a key's byte
// size is `len * width` and the width is not recoverable from the bytes
// (§4.6). Pre-fix the caller rebuilt every key as a width-1 string of `len`
// bytes, which is the same code-point-count-as-byte-count confusion the
// storage layer had; now `decodeDictStringKeyAt` reads the width back.
void bz_dict_keys_str(void* dp, char*** keys_out, int64_t** lens_out,
                      int8_t** widths_out, int64_t* n_out) {
    auto* d = (bz_dict_t*)dp;
    int64_t n = d ? d->count : 0;
    auto** keys = (char**)malloc((size_t)(n > 0 ? n : 1) * sizeof(char*));
    auto*  lens = (int64_t*)malloc((size_t)(n > 0 ? n : 1) * sizeof(int64_t));
    auto*  wids = (int8_t*)malloc((size_t)(n > 0 ? n : 1) * sizeof(int8_t));
    if (!keys || !lens || !wids) bz_alloc_fail("Dictionary<K,V> key snapshot");
    int64_t j = 0;
    if (d) {
        // issue #622 / stdlib §4.8: iterate in insertion order via order[].
        for (int64_t oi = 0; oi < d->order_count && j < n; oi++) {
            int64_t slot = d->order[oi];
            if (slot < 0) continue;  // tombstone from a remove
            bz_entry_t& e = d->buckets[slot];
            if (e.key && !e.deleted) {
                keys[j] = bz_key_dup(e.key, e.key_len, e.key_w);  // fix #4499
                lens[j] = e.key_len;
                // fix #6540 (§8.4 / §3.6): an ABSENT key is stored with width
                // 0 and must stay 0 here — normalising it to 1 would make the
                // snapshot's absent key indistinguishable from "" — and no
                // real key carries 0 (§4.6 widths are 1/2/4), so dropping the
                // `?: 1` guard changes nothing else. `decodeDictStringKeyAt`
                // reads the 0 back and rebuilds a null `bz_string*`.
                wids[j] = e.key_w;
                j++;
            }
        }
    }
    if (keys_out)   *keys_out   = keys; else free(keys);
    if (lens_out)   *lens_out   = lens; else free(lens);
    if (widths_out) *widths_out = wids; else free(wids);
    if (n_out)      *n_out      = j;
}

// Generic-key variants (issue #343, §4.8). Keys are raw byte blobs of
// `key_size` bytes; hashing and equality are delegated to the synthesized
// GetHashCode / Equals of the key type (§8.3 / §9.1 / §9.2) via the function
// pointers the codegen passes at allocation time. This makes records (and any
// value type with the equality contract) usable as Dictionary/Set keys.
//
// Storage reuses bz_entry_t: `key` holds a malloc'd copy of the key bytes and
// `key_len` holds key_size, so bz_dict_free / dict_rehash work unchanged.

// Find a generic key in the table. Returns the bucket index, or -(idx+1) for
// the empty insertion slot, or -1 if full. Mirrors dict_find but compares with
// the user-provided equality function (and matches the cached hash first).
static int64_t dict_find_gen(bz_dict_t* d, const void* k, uint32_t h) {
    int64_t mask = d->capacity - 1;
    int64_t idx = h & mask;
    for (int64_t probe = 0; probe < d->capacity; probe++) {
        int64_t i = (idx + probe) & mask;
        bz_entry_t& e = d->buckets[i];
        if (!e.key && !e.deleted) return -(i + 1); // empty: not found, insert here
        if (e.deleted) continue;
        if (e.hash != h) continue;
        // #9543 lane C (§28.9, v0.361): an Object-key table's `eq_fn` runs
        // the stored key's `Equals` with the probed key; a function-value
        // probe seen by a user `Equals` lends the key column first (see
        // bz_seq_objfn_scan_guard).
        if (d->fn_obj_keys &&
            objfn_user_eq_sees_fn(*(void* const*)e.key, *(void* const*)k, nullptr)) {
            ++bz_objfn_scan_seen;
            dict_lend_keys(d);
        }
        if (d->eq_fn(e.key, k))
            return i; // found
    }
    return -1; // table full (shouldn't happen with load factor management)
}

// fix #2239 / stdlib §4.8 / spec §31.4: OOM-harden the generic-key Dictionary
// ctor. Mirrors bz_dict_alloc above — terminate at the failed allocation rather
// than handing back a handle no caller null-checks.
void* bz_dict_alloc_generic(int64_t key_size,
                              uint64_t (*hash)(const void* key),
                              bool     (*eq)(const void* a, const void* b)) {
    auto* d = (bz_dict_t*)calloc(1, sizeof(bz_dict_t));
    if (!d) bz_alloc_fail("Dictionary<K,V> header");
    d->vtable = (void*)bz_dict_vtable;  // fix #8533
    d->kind = BZ_RUNTIME_KIND_DICT;  // fix #3026
    d->capacity = 8;
    d->buckets = (bz_entry_t*)calloc(8, sizeof(bz_entry_t));
    if (!d->buckets) bz_alloc_fail("Dictionary<K,V> bucket array");
    d->key_size = key_size > 0 ? key_size : 1;
    d->hash_fn = hash;
    d->eq_fn = eq;
    // issue #622: order array starts null; lazily grown on first insert.
    // order_count and order_cap are zero from calloc.
    return d;
}

bool bz_dict_try_get_gen_tracked(void* dp, const void* key, void** out) {
    auto* d = (bz_dict_t*)dp;
    if (!d || !key || d->key_size <= 0) return false;
    uint32_t h = (uint32_t)d->hash_fn(key);
    int64_t idx = dict_find_gen(d, key, h);
    if (idx < 0) return false;
    if (out) *out = d->buckets[idx].val;
    return true;
}

// #9543 lane A: the lending read (see bz_dict_try_get_str).
bool bz_dict_try_get_gen(void* dp, const void* key, void** out) {
    if (!bz_dict_try_get_gen_tracked(dp, key, out)) return false;
    if (out) dict_lend_vals((bz_dict_t*)dp);
    return true;
}

void bz_dict_set_gen(void* dp, const void* key, void* val) {
    auto* d = (bz_dict_t*)dp;
    if (!d || !key || d->key_size <= 0) return;
    // Rehash at 75% load (same policy as the string variant).
    if (d->count * 4 >= d->capacity * 3) dict_rehash(d);
    uint32_t h = (uint32_t)d->hash_fn(key);
    int64_t idx = dict_find_gen(d, key, h);
    if (idx >= 0) {
        // Key already present: update value, no order change (§4.8).
        // fix #4606 / §29.12, v0.307: element-level write to a present key is
        // not structural — do not bump mod_count here.
        // #9543 lane C: as bz_dict_set_str (the stored key stays).
        void* prev = d->buckets[idx].val;
        dict_objval_take(d, val);
        d->buckets[idx].val = val;
        dict_objval_giveback(d, prev);
        return;
    }
    // Fresh insertion: record slot in insertion order (§4.8 / issue #622).
    int64_t ins = -(idx + 1);
    char* kc = (char*)malloc((size_t)d->key_size);
    memcpy(kc, key, (size_t)d->key_size);
    dict_objkey_take(d, kc);   // #9543 lane C
    dict_objval_take(d, val);
    d->buckets[ins].key = kc;
    d->buckets[ins].key_len = d->key_size;
    d->buckets[ins].val = val;
    d->buckets[ins].hash = h;
    d->buckets[ins].deleted = false;
    dict_order_append(d, ins);
    d->count++;
    d->mod_count++;  // §29.12 / #1232: structural mutation
}

// issue #388 / stdlib §4.9: generic-key counterpart to
// bz_dict_set_str_disposing — dispose the value under `key` (if present) before
// replacing it; a fresh key just inserts.
void bz_dict_set_gen_disposing(void* dp, const void* key, void* val,
                               void (*dispose_val)(void*)) {
    auto* d = (bz_dict_t*)dp;
    if (!d || !key || d->key_size <= 0) return;
    uint32_t h = (uint32_t)d->hash_fn(key);
    int64_t idx = dict_find_gen(d, key, h);
    if (idx >= 0) {
        // fix #4606 / §29.12, v0.307: value update of a present key is not
        // structural — no mod_count bump (see bz_dict_set_gen above).
        dict_objval_take(d, val);  // #9543 lane C (before the give-back)
        dict_val_giveback(d, dispose_val, d->buckets[idx].val);
        d->buckets[idx].val = val;
        return;
    }
    bz_dict_set_gen(dp, key, val);        // fresh key: bz_dict_set_gen bumps mod_count
}

bool bz_dict_remove_gen(void* dp, const void* key) {
    auto* d = (bz_dict_t*)dp;
    if (!d || !key || d->key_size <= 0) return false;
    uint32_t h = (uint32_t)d->hash_fn(key);
    int64_t idx = dict_find_gen(d, key, h);
    if (idx < 0) return false;
    dict_order_remove(d, idx);  // issue #622: untrack this slot from insertion order
    dict_objval_giveback(d, d->buckets[idx].val);  // #9543 lane C
    dict_objkey_giveback(d, d->buckets[idx].key, false);
    free(d->buckets[idx].key);
    d->buckets[idx].key = nullptr;
    d->buckets[idx].deleted = true;
    d->count--;
    d->mod_count++;  // §29.12 / #1232: structural mutation
    return true;
}

// issue M1 / stdlib §4.9: OwningDictionary<K,V>.Remove(key) for generic keys —
// dispose the removed owned value (exactly-once), then unlink. Mirrors the
// string-key bz_dict_remove_str_disposing; the non-owning Dict uses
// bz_dict_remove_gen (no disposer).
bool bz_dict_remove_gen_disposing(void* dp, const void* key,
                                  void (*dispose_val)(void*)) {
    auto* d = (bz_dict_t*)dp;
    if (!d || !key || d->key_size <= 0) return false;
    uint32_t h = (uint32_t)d->hash_fn(key);
    int64_t idx = dict_find_gen(d, key, h);
    if (idx < 0) return false;
    dict_order_remove(d, idx);  // issue #622: untrack this slot from insertion order
    dict_val_giveback(d, dispose_val, d->buckets[idx].val);
    dict_objkey_giveback(d, d->buckets[idx].key, false);  // #9543 lane C
    free(d->buckets[idx].key);
    d->buckets[idx].key = nullptr;
    d->buckets[idx].val = nullptr;
    d->buckets[idx].deleted = true;
    d->count--;
    d->mod_count++;  // §29.12 / #1232: structural mutation
    return true;
}

bool bz_dict_contains_gen(void* dp, const void* key) {
    return bz_dict_try_get_gen(dp, key, nullptr);
}

// fix #643 / stdlib §4.9: PopValue(key) — retrieve the stored value pointer,
// unlink the entry WITHOUT disposing the value (ownership transfers to caller),
// and return true.  Returns false when the key is absent (callee raises).
// String-key variant.
bool bz_dict_pop_value_str(void* dp, const char* k, int64_t k_len, int8_t k_w,
                            void** out) {
    auto* d = (bz_dict_t*)dp;
    if (!d || !k) return false;
    uint32_t h = fnv1a_cp(k, k_len, k_w);
    int64_t idx = dict_find(d, k, k_len, k_w, h);
    if (idx < 0) return false;
    if (out) *out = d->buckets[idx].val;
    // #9543 lane C: the caller keeps a plain copy of the value -- its slot
    // goes back as a lent one; a key goes back by the rule.
    if (dict_objval_paired(d, d->buckets[idx].val))
        dict_fnval_giveback(true, d->buckets[idx].val);
    dict_objkey_giveback(d, d->buckets[idx].key, false);
    dict_order_remove(d, idx);
    free(d->buckets[idx].key);
    d->buckets[idx].key = nullptr;
    d->buckets[idx].val = nullptr;
    d->buckets[idx].deleted = true;
    d->count--;
    d->mod_count++;  // §29.12 / #1232: structural mutation
    return true;
}

// Generic-key variant.
bool bz_dict_pop_value_gen(void* dp, const void* key, void** out) {
    auto* d = (bz_dict_t*)dp;
    if (!d || !key || d->key_size <= 0) return false;
    uint32_t h = (uint32_t)d->hash_fn(key);
    int64_t idx = dict_find_gen(d, key, h);
    if (idx < 0) return false;
    if (out) *out = d->buckets[idx].val;
    // #9543 lane C: the caller keeps a plain copy of the value -- its slot
    // goes back as a lent one; a key goes back by the rule.
    if (dict_objval_paired(d, d->buckets[idx].val))
        dict_fnval_giveback(true, d->buckets[idx].val);
    dict_objkey_giveback(d, d->buckets[idx].key, false);
    dict_order_remove(d, idx);
    free(d->buckets[idx].key);
    d->buckets[idx].key = nullptr;
    d->buckets[idx].val = nullptr;
    d->buckets[idx].deleted = true;
    d->count--;
    d->mod_count++;  // §29.12 / #1232: structural mutation
    return true;
}

// stdlib §4.10 / §4.8: empty a hash table in place, keeping it allocated for
// reuse. Frees each live key's malloc'd copy and, if `dispose_val` is non-null,
// disposes each live value; then zeroes every bucket and resets the count. Used
// by Set<T>.Clear() / Dictionary<K,V>.Clear() over the generic table. The
// capacity, key_size, and hash/eq function pointers are preserved. For a
// dict-backed Set the value slots are non-owned sentinels, so callers pass null
// for `dispose_val`.
void bz_dict_clear(void* dp, void (*dispose_val)(void*)) {
    if (!dp) return;
    auto* d = (bz_dict_t*)dp;
    for (int64_t i = 0; i < d->capacity; i++) {
        bz_entry_t& e = d->buckets[i];
        if (e.key && !e.deleted) {
            dict_objkey_giveback(d, e.key, false);  // #9543 lane C
            free(e.key);
            dict_val_giveback(d, dispose_val, e.val);
        }
    }
    memset(d->buckets, 0, (size_t)d->capacity * sizeof(bz_entry_t));
    d->count = 0;
    // issue #622 / stdlib §4.8: Clear() resets insertion order (§4.8: "Clear()
    // resets the order"). Reuse the allocated order buffer but set count to 0.
    d->order_count = 0;
    d->mod_count++;  // §29.12 / #1232: structural mutation
}

// Enumerate the generic table's keys (issue #370, §4.8 Dictionary.Keys /
// §4.10 Set iteration). Returns a malloc'd array of `n` pointers, each a
// malloc'd copy of one live key's `key_size` bytes. Mirrors bz_dict_keys_str
// (which strdup's string keys) but copies the raw key blob instead, so it
// serves int/enum/string/record keys uniformly.
// issue #622 / stdlib §4.8: iteration is now in insertion order via order[].
// #9543 lane C: the reference-free read of a stamped table's keys (a reader
// that takes a reference of its own, or reads under a pin).
extern "C" void bz_dict_keys_gen_tracked(void* dp, void*** keys_out,
                                         int64_t* n_out);
void bz_dict_keys_gen(void* dp, void*** keys_out, int64_t* n_out) {
    dict_lend_keys((bz_dict_t*)dp);  // #9543 lane C: a lending read
    bz_dict_keys_gen_tracked(dp, keys_out, n_out);
}
extern "C" void bz_dict_keys_gen_tracked(void* dp, void*** keys_out,
                                         int64_t* n_out) {
    auto* d = (bz_dict_t*)dp;
    int64_t n = d ? d->count : 0;
    auto** keys = (void**)malloc((size_t)(n > 0 ? n : 1) * sizeof(void*));
    int64_t j = 0;
    if (d && d->key_size > 0) {
        // issue #622 / stdlib §4.8: iterate in insertion order via order[].
        for (int64_t oi = 0; oi < d->order_count && j < n; oi++) {
            int64_t slot = d->order[oi];
            if (slot < 0) continue;  // tombstone from a remove
            bz_entry_t& e = d->buckets[slot];
            if (e.key && !e.deleted) {
                void* kc = malloc((size_t)d->key_size);
                memcpy(kc, e.key, (size_t)d->key_size);
                keys[j++] = kc;
            }
        }
    }
    if (keys_out) *keys_out = keys; else free(keys);
    if (n_out)    *n_out    = j;
}

// issue #537 / stdlib §4.8: snapshot value arrays for `for var v in d.Values`.
// Both functions return a malloc'd void** array of `n` slot values (one per live
// entry).  The caller owns and must free() the array; the values themselves are
// owned by the dictionary and must NOT be freed by the caller.
//
// bz_dict_values_str — string-keyed table (key_size == 0).
// issue #622 / stdlib §4.8: values are returned in insertion order via order[].
void bz_dict_values_str(void* dp, void*** vals_out, int64_t* n_out) {
    if (dp) dict_lend_vals((bz_dict_t*)dp);   // #9543 lane A: a lending read
    bz_dict_values_str_tracked(dp, vals_out, n_out);
}
void bz_dict_values_str_tracked(void* dp, void*** vals_out, int64_t* n_out) {
    auto* d = (bz_dict_t*)dp;
    int64_t n = d ? d->count : 0;
    auto** vals = (void**)malloc((size_t)(n > 0 ? n : 1) * sizeof(void*));
    int64_t j = 0;
    if (d) {
        // issue #622 / stdlib §4.8: iterate in insertion order via order[].
        for (int64_t oi = 0; oi < d->order_count && j < n; oi++) {
            int64_t slot = d->order[oi];
            if (slot < 0) continue;  // tombstone from a remove
            bz_entry_t& e = d->buckets[slot];
            if (e.key && !e.deleted)
                vals[j++] = e.val;
        }
    }
    if (vals_out) *vals_out = vals; else free(vals);
    if (n_out)    *n_out    = j;
}

// bz_dict_values_gen — generic-key table (key_size > 0). Mirrors
// bz_dict_values_str; the key_size check guards against null/uninitialized dicts.
// issue #622 / stdlib §4.8: values are returned in insertion order via order[].
void bz_dict_values_gen(void* dp, void*** vals_out, int64_t* n_out) {
    if (dp) dict_lend_vals((bz_dict_t*)dp);   // #9543 lane A: a lending read
    bz_dict_values_gen_tracked(dp, vals_out, n_out);
}
void bz_dict_values_gen_tracked(void* dp, void*** vals_out, int64_t* n_out) {
    auto* d = (bz_dict_t*)dp;
    int64_t n = d ? d->count : 0;
    auto** vals = (void**)malloc((size_t)(n > 0 ? n : 1) * sizeof(void*));
    int64_t j = 0;
    if (d && d->key_size > 0) {
        // issue #622 / stdlib §4.8: iterate in insertion order via order[].
        for (int64_t oi = 0; oi < d->order_count && j < n; oi++) {
            int64_t slot = d->order[oi];
            if (slot < 0) continue;  // tombstone from a remove
            bz_entry_t& e = d->buckets[slot];
            if (e.key && !e.deleted)
                vals[j++] = e.val;
        }
    }
    if (vals_out) *vals_out = vals; else free(vals);
    if (n_out)    *n_out    = j;
}

// fix #8279 / stdlib §4.8 / §29.2: release an ERASED `DictionaryEntry<K,V>`
// SNAPSHOT — the array the erased `IReadOnlyCollection<DictionaryEntry<K,V>>`
// view materializes a dictionary backing into.
//
// The snapshot's slots are `{K, V}` STRUCTS. For a STRING key, field 0 holds
// the REBUILT `bz_string*` the snapshot OWNS (rc 1); `release_key` is that
// per-slot disposer (`bz_string_release`), applied to field 0 of every slot.
// `release_key` is NULL when the snapshot's keys are NOT owned by it — a
// generic key is decoded BY VALUE and owns nothing.
//
// `bz_array_free`'s per-element disposer cannot express this: it is a
// `void(*)(void*)` applied to the slot at STRIDE 8, which for the 16-byte
// `{bz_string*, V}` entry struct reaches neither field — the same limitation
// `wrapDictionaryEntryArrayAsIEnumerable`'s Dispose records. This is that
// walk, lifted to the array side, and it runs BEFORE the array is freed (the
// Keys are the array's CONTENTS, not the array's own buffer).
//
// The walk is the same shape as `bz_array_drop_all_str_dict_keys` (the
// #6550/#6560 discharge walk over a stamped array's own slots).
void bz_dict_entry_snapshot_free(void* arrp, int64_t esz,
                                 void (*release_key)(void*)) {
    if (!arrp) return;
    if (release_key && esz > 0) {
        int64_t n = bz_array_len(arrp);
        for (int64_t i = 0; i < n; i++) {
            char* slot = (char*)bz_array_ptr_at(arrp, i, esz);
            if (slot) release_key(*(void**)slot);
        }
    }
    bz_array_free(arrp, nullptr);
}

// fix #1426 / stdlib §4.17–§4.18: SortedDictionary<K,V> and SortedSet<T>
// ordered-key accessors and sorted-snapshot helpers.
//
// bz_dict_min_key_gen / bz_dict_max_key_gen — O(n) scan of a generic-key dict
// (key_size > 0) for the least or greatest key.  Returns a malloc'd copy of the
// winning key's bytes (key_size bytes), or NULL if the dict is empty or null.
// Caller must free the returned pointer.
// cmp(a, b): a, b are pointers to key_size bytes (the raw key bytes directly —
// NOT void** pointers to pointers) — matching buildSortedKeyComparator() in codegen.
// Empty-dict check is performed by codegen before calling (InvalidOperationException
// path), but these guard NULL/empty defensively anyway.

void* bz_dict_min_key_gen(void* dp,
                           int (*cmp)(const void* a, const void* b)) {
    auto* d = (bz_dict_t*)dp;
    dict_lend_keys(d);  // #9543 lane C: a key handed out
    if (!d || d->count == 0 || d->key_size <= 0) return nullptr;
    const void* best = nullptr;
    for (int64_t oi = 0; oi < d->order_count; oi++) {
        int64_t slot = d->order[oi];
        if (slot < 0) continue;
        bz_entry_t& e = d->buckets[slot];
        if (!e.key || e.deleted) continue;
        if (!best || cmp(e.key, best) < 0) best = e.key;
    }
    if (!best) return nullptr;
    void* out = malloc((size_t)d->key_size);
    memcpy(out, best, (size_t)d->key_size);
    return out;
}

void* bz_dict_max_key_gen(void* dp,
                           int (*cmp)(const void* a, const void* b)) {
    auto* d = (bz_dict_t*)dp;
    dict_lend_keys(d);  // #9543 lane C: a key handed out
    if (!d || d->count == 0 || d->key_size <= 0) return nullptr;
    const void* best = nullptr;
    for (int64_t oi = 0; oi < d->order_count; oi++) {
        int64_t slot = d->order[oi];
        if (slot < 0) continue;
        bz_entry_t& e = d->buckets[slot];
        if (!e.key || e.deleted) continue;
        if (!best || cmp(e.key, best) > 0) best = e.key;
    }
    if (!best) return nullptr;
    void* out = malloc((size_t)d->key_size);
    memcpy(out, best, (size_t)d->key_size);
    return out;
}

// bz_dict_min_key_str / bz_dict_max_key_str — O(n) scan of a string-key dict
// (key_size == 0) for the least or greatest key.
// Fills *out_data (a malloc'd copy of len*width bytes), *out_len (code points)
// and *out_w (storage width, fix #4499).  Returns false if empty.
// Caller must free(*out_data) after use.
// Ordinal code-point comparison per §9.6 / §4.17 (fix #4493: was strcmp).

bool bz_dict_min_key_str(void* dp, char** out_data, int64_t* out_len,
                         int8_t* out_w) {
    auto* d = (bz_dict_t*)dp;
    if (!d || d->count == 0) return false;
    const char* best = nullptr;
    int64_t best_len = 0;
    int8_t  best_w = 1;
    for (int64_t oi = 0; oi < d->order_count; oi++) {
        int64_t slot = d->order[oi];
        if (slot < 0) continue;
        bz_entry_t& e = d->buckets[slot];
        if (!e.key || e.deleted) continue;
        if (!best || bz_key_cmp_cp(e.key, e.key_len, e.key_w, best, best_len, best_w) < 0) {
            best = e.key; best_len = e.key_len; best_w = e.key_w ? e.key_w : 1;
        }
    }
    if (!best) return false;
    if (out_data) *out_data = bz_key_dup(best, best_len, best_w);  // fix #4499
    if (out_len)  *out_len  = best_len;
    if (out_w)    *out_w    = best_w;
    return true;
}

bool bz_dict_max_key_str(void* dp, char** out_data, int64_t* out_len,
                         int8_t* out_w) {
    auto* d = (bz_dict_t*)dp;
    if (!d || d->count == 0) return false;
    const char* best = nullptr;
    int64_t best_len = 0;
    int8_t  best_w = 1;
    for (int64_t oi = 0; oi < d->order_count; oi++) {
        int64_t slot = d->order[oi];
        if (slot < 0) continue;
        bz_entry_t& e = d->buckets[slot];
        if (!e.key || e.deleted) continue;
        if (!best || bz_key_cmp_cp(e.key, e.key_len, e.key_w, best, best_len, best_w) > 0) {
            best = e.key; best_len = e.key_len; best_w = e.key_w ? e.key_w : 1;
        }
    }
    if (!best) return false;
    if (out_data) *out_data = bz_key_dup(best, best_len, best_w);  // fix #4499
    if (out_len)  *out_len  = best_len;
    if (out_w)    *out_w    = best_w;
    return true;
}

// Sorted-snapshot helpers for SortedDictionary/SortedSet ordered iteration.
// O(n log n) per enumeration (hash-backing limitation).
// A real ordered rep (tree/skiplist) rides #545 (self-hosted collections).
// Each helper takes snapshot arrays produced by bz_dict_keys_gen /
// bz_dict_values_gen and reorders them IN PLACE.

struct BzKVSortCtxGen {
    void** keys;
    int (*cmp)(const void* a, const void* b);
};
static int bz_kv_idx_cmp_gen(const void* ia, const void* ib, void* c) {
    auto* ctx = (BzKVSortCtxGen*)c;
    int64_t i = *(const int64_t*)ia, j = *(const int64_t*)ib;
    // keys[i]/keys[j] are void* pointing to key bytes; pass them directly.
    return ctx->cmp(ctx->keys[i], ctx->keys[j]);
}
struct BzKVSortCtxStr { char** keys; int64_t* lens; int8_t* widths; };
// fix #4493 (stdlib §4.17 via §9.6): order string keys by code point, reading
// each key at its own storage width. The pre-fix byte-wise strcmp ordered by
// storage bytes and stopped at the first zero byte of a width>1 key.
// lens/widths are the snapshot's parallel spines; a null spine falls back to
// the width-1 reading (strlen for the length).
static int bz_kv_idx_cmp_str(const void* ia, const void* ib, void* c) {
    auto* ctx = (BzKVSortCtxStr*)c;
    int64_t i = *(const int64_t*)ia, j = *(const int64_t*)ib;
    const char* a = ctx->keys[i];
    const char* b = ctx->keys[j];
    int64_t alen = ctx->lens ? ctx->lens[i] : (a ? (int64_t)strlen(a) : 0);
    int64_t blen = ctx->lens ? ctx->lens[j] : (b ? (int64_t)strlen(b) : 0);
    int8_t  aw = ctx->widths ? ctx->widths[i] : 1;
    int8_t  bw = ctx->widths ? ctx->widths[j] : 1;
    return bz_key_cmp_cp(a, alen, aw, b, blen, bw);
}

// bz_sort_kv_gen: reorder keys[] and values[] together in ascending key order.
// keys[i] = void* (pointer to raw key bytes); values[i] = void* (stored value).
// cmp(a, b): a, b = direct pointers to key bytes (NOT void** of void*).
void bz_sort_kv_gen(void** keys, void** values, int64_t n,
                    int (*cmp)(const void* a, const void* b)) {
    if (n <= 1 || !keys || !cmp) return;
    int64_t* idx = (int64_t*)malloc((size_t)n * sizeof(int64_t));
    if (!idx) return;
    for (int64_t i = 0; i < n; i++) idx[i] = i;
    BzKVSortCtxGen ctx = {keys, cmp};
    qsort_r(idx, (size_t)n, sizeof(int64_t), bz_kv_idx_cmp_gen, &ctx);
    void** ks = (void**)malloc((size_t)n * sizeof(void*));
    void** vs = values ? (void**)malloc((size_t)n * sizeof(void*)) : nullptr;
    if (!ks) { free(idx); return; }
    for (int64_t i = 0; i < n; i++) {
        ks[i] = keys[idx[i]];
        if (vs) vs[i] = values[idx[i]];
    }
    memcpy(keys, ks, (size_t)n * sizeof(void*));
    if (vs) { memcpy(values, vs, (size_t)n * sizeof(void*)); free(vs); }
    free(ks); free(idx);
}

// bz_sort_kv_str: reorder char** keys + int64_t* lens + void** values together
// in ascending lexicographic string order (§9.6).
void bz_sort_kv_str(char** keys, int64_t* lens, int8_t* widths, void** values,
                    int64_t n) {
    if (n <= 1 || !keys) return;
    // fix #1762 finding R1 + spec §31.4: every scratch allocation here
    // terminates on failure. Returning early (the pre-fix and first-fix
    // behaviour) leaves the caller's keys/values SILENTLY UNSORTED — a wrong
    // answer with no diagnostic, which is the outcome §31.4 exists to prevent.
    int64_t* idx = (int64_t*)malloc((size_t)n * sizeof(int64_t));
    if (!idx) bz_alloc_fail("sort scratch (index array)");
    for (int64_t i = 0; i < n; i++) idx[i] = i;
    BzKVSortCtxStr ctx = {keys, lens, widths};
    qsort_r(idx, (size_t)n, sizeof(int64_t), bz_kv_idx_cmp_str, &ctx);
    char**   ks = (char**)malloc((size_t)n * sizeof(char*));
    if (!ks) bz_alloc_fail("sort scratch (key array)");
    int64_t* ls = lens   ? (int64_t*)malloc((size_t)n * sizeof(int64_t)) : nullptr;
    if (lens && !ls) bz_alloc_fail("sort scratch (length array)");
    // fix #4499: the WIDTH array is a third parallel spine and must be
    // permuted with the other two, or a key's bytes and its width come from
    // different entries after the sort.
    int8_t*  ws = widths ? (int8_t*)malloc((size_t)n * sizeof(int8_t)) : nullptr;
    if (widths && !ws) bz_alloc_fail("sort scratch (width array)");
    void**   vs = values ? (void**)malloc((size_t)n * sizeof(void*)) : nullptr;
    if (values && !vs) bz_alloc_fail("sort scratch (value array)");
    for (int64_t i = 0; i < n; i++) {
        ks[i] = keys[idx[i]];
        if (ls) ls[i] = lens[idx[i]];
        if (ws) ws[i] = widths[idx[i]];
        if (vs) vs[i] = values[idx[i]];
    }
    memcpy(keys, ks, (size_t)n * sizeof(char*));
    if (ls) { memcpy(lens, ls, (size_t)n * sizeof(int64_t)); free(ls); }
    if (ws) { memcpy(widths, ws, (size_t)n * sizeof(int8_t)); free(ws); }
    if (vs) { memcpy(values, vs, (size_t)n * sizeof(void*)); free(vs); }
    free(ks); free(idx);
}

// bz_sort_keys_gen: sort a void** key-bytes-pointer array in ascending order.
// Thin wrapper over bz_sort_kv_gen (values=null).
// Used for SortedSet<T> element iteration (§4.18).
void bz_sort_keys_gen(void** keys, int64_t n,
                      int (*cmp)(const void* a, const void* b)) {
    bz_sort_kv_gen(keys, nullptr, n, cmp);
}

// bz_sort_keys_str: sort char** key-data + int64_t* lens in ascending order.
// Thin wrapper over bz_sort_kv_str (values=null).
// Used for SortedDictionary<string,V>.Keys sorted iteration (§4.17).
void bz_sort_keys_str(char** keys, int64_t* lens, int8_t* widths, int64_t n) {
    bz_sort_kv_str(keys, lens, widths, nullptr, n);
}

// issue #628 / stdlib §4.9 v0.135: OwningDictionary<K,V>.Drain() per-entry pop.
//
// bz_dict_drain_next_str — string-keyed dict (key_size == 0).
// Pops the next live entry in insertion order from the dict: removes it from
// the bucket (marks deleted) and returns its raw key bytes and value pointer.
// The caller takes ownership of the value; the key bytes are a freshly malloc'd
// copy that the caller must free(). Returns true if an entry was popped; false
// if the dict is empty (drain complete).
//
// The dict's `order[]` array is consumed from the front: we scan forward from
// the current scan position (tracked by a caller-supplied cursor, starting at 0)
// for the first live slot, pop it, and return. Because the caller advances the
// cursor each call, the scan is amortized O(1) per live entry over the full drain.
// The cursor is purely a scan hint; the caller passes a pointer to an int64_t
// that starts at 0 and is updated here.
bool bz_dict_drain_next_str(void* dp, int64_t* cursor,
                             char** key_out, int64_t* key_len_out,
                             int8_t* key_w_out, void** val_out) {
    auto* d = (bz_dict_t*)dp;
    if (!d || d->count == 0) return false;
    // Advance cursor to the first live slot in the order array.
    while (*cursor < d->order_count) {
        int64_t slot = d->order[*cursor];
        (*cursor)++;
        if (slot < 0) continue;  // tombstone
        bz_entry_t& e = d->buckets[slot];
        if (!e.key || e.deleted) continue;  // already gone
        // Found a live entry: hand ownership of key+val to caller.
        // fix #4499: malloc+memcpy of `key_len * key_w` bytes; the width
        // rides along so the caller can rebuild the key at its true width.
        if (key_out)     *key_out     = bz_key_dup(e.key, e.key_len, e.key_w);
        if (key_len_out) *key_len_out = e.key_len;
        // fix #6540 (§8.4 / §3.6): the absent-key width-0 marker must survive
        // the drain — same reason as bz_dict_keys_str above.
        if (key_w_out)   *key_w_out   = e.key_w;
        if (val_out)     *val_out     = e.val;
        // #9543 lane C: the caller keeps a plain copy of the value.
        if (dict_objval_paired(d, e.val)) dict_fnval_giveback(true, e.val);
        // Remove from the bucket (mark deleted, free key storage, nil val).
        free(e.key);
        e.key     = nullptr;
        e.val     = nullptr;
        e.deleted = true;
        d->count--;
        return true;
    }
    return false;
}

// bz_dict_drain_next_gen — generic-keyed dict (key_size > 0).
// Mirrors bz_dict_drain_next_str; the key is returned as a malloc'd copy of the
// raw bytes (size = d->key_size). The caller must free() it when done.
bool bz_dict_drain_next_gen(void* dp, int64_t* cursor,
                             void** key_out, void** val_out) {
    auto* d = (bz_dict_t*)dp;
    if (!d || d->count == 0 || d->key_size <= 0) return false;
    while (*cursor < d->order_count) {
        int64_t slot = d->order[*cursor];
        (*cursor)++;
        if (slot < 0) continue;  // tombstone
        bz_entry_t& e = d->buckets[slot];
        if (!e.key || e.deleted) continue;
        // Pop: return copies of key bytes and the value pointer.
        if (key_out) {
            void* kc = malloc((size_t)d->key_size);
            memcpy(kc, e.key, (size_t)d->key_size);
            *key_out = kc;
        }
        if (val_out) *val_out = e.val;
        // #9543 lane C: the caller keeps plain copies of the key and value.
        if (dict_objval_paired(d, e.val)) dict_fnval_giveback(true, e.val);
        dict_objkey_giveback(d, e.key, key_out != nullptr);
        free(e.key);
        e.key     = nullptr;
        e.val     = nullptr;
        e.deleted = true;
        d->count--;
        return true;
    }
    return false;
}

// issue #639 / stdlib §4.5/§4.7/§4.11 v0.135: OwningArray<T> / OwningLinkedList<T>
// / OwningStack<T> / OwningQueue<T> .Drain() per-element pop.
//
// ---------------------------------------------------------------------------
// §29.12 / issue #1232: modification-epoch accessors.
// These are called by codegen at the START of a for-in loop (to capture the
// epoch) and at the start of EACH ITERATION (to check for mutations).
// A mismatch → codegen calls emitGuardThrow("InvalidOperationException").
// ---------------------------------------------------------------------------

int64_t bz_array_get_mod(void* arrp) {
    return arrp ? ((bz_array_t*)arrp)->mod_count : 0;
}

int64_t bz_dict_get_mod(void* dp) {
    return dp ? ((bz_dict_t*)dp)->mod_count : 0;
}

// bz_llist_get_mod is placed after the bz_llist_t struct definition below
// (forward reference — the struct is declared at that point in the file).

// ---------------------------------------------------------------------------
// bz_array_drain_next — pops index 0 (front-to-back).
// Used by OwningArray<T>.Drain() (front-to-back per §28.11 "iteration order")
// and OwningQueue<T>.Drain() (FIFO, also front-to-back).
// Returns true if an element was popped into *val_out; false when the array is
// empty (drain complete). The caller takes ownership of the popped pointer.
// The element slot is closed by bz_array_remove_at so count shrinks by 1.
bool bz_array_drain_next(void* arrp, void** val_out) {
    auto* arr = (bz_array_t*)arrp;
    if (!arr || arr->count == 0) return false;
    seq_lend(arr);  // #9543 lane B: a hand-out of a paired slot
    // Read the pointer-sized element at index 0 (class-typed element).
    void* elem = ((void**)arr->data)[0];
    if (val_out) *val_out = elem;
    // Remove the slot without disposal — ownership transferred to caller.
    bz_array_remove_at(arrp, 0, (int64_t)sizeof(void*));
    return true;
}

// bz_array_drain_next_lifo — pops the last element (LIFO / back-to-front).
// Used by OwningStack<T>.Drain() which pops in top-first order (the stack's
// Pop order), matching "iteration order" per §28.11.
bool bz_array_drain_next_lifo(void* arrp, void** val_out) {
    auto* arr = (bz_array_t*)arrp;
    if (!arr || arr->count == 0) return false;
    seq_lend(arr);  // #9543 lane B: a hand-out of a paired slot
    int64_t last = arr->count - 1;
    void* elem = ((void**)arr->data)[last];
    if (val_out) *val_out = elem;
    // fix #6560: this path shrinks `count` directly rather than delegating to
    // bz_array_remove_at, so it must discharge the popped slot itself or a
    // stamped array strands that Key. No-op for the OwningStack<T> family that
    // actually reaches here (never stamped).
    if (arr->str_key_esz > 0) bz_array_drop_str_dict_key(arrp, last, arr->str_key_esz);
    // Shrink count by 1 (the last element's slot needs no shift).
    arr->count = last;
    return true;
}

// issue #389 / stdlib §4.10: fold a snapshot of `other`'s elements into/against
// a dict-backed Set `self`. See the header for the `op` codes and the snapshot
// contract. Frees the snapshot before returning. UnionWith/ExceptWith iterate
// the snapshot and mutate self (no mutate-while-iterate hazard — the snapshot is
// a private copy). IntersectWith and the subset/superset queries first build a
// temporary membership table from the snapshot using self's own hash/eq/key_size
// (so equality follows T's contract, §8.3), then compare; IntersectWith also
// snapshots self's keys before removing, so it never mutates a table it iterates.
//
// fix #8309 (§37.8, §41.1, v0.390): `strs` is not 0 where the elements are
// strings: `self` takes a reference to each string it inserts and releases each
// string it removes. With 2 the snapshot holds a reference to each of its
// strings (bz_set_collect_strings), released here.
static int32_t set_algebra(void* selfp, void** keys, int64_t n, int32_t op,
                           int32_t strs) {
    auto* self = (bz_dict_t*)selfp;
    int32_t result = 0;
    auto stringOf = [](void* key) {
        void* s = nullptr;
        memcpy(&s, key, sizeof(void*));
        return s;
    };
    auto removeKey = strs ? bz_dict_remove_set_string : bz_dict_remove_gen;
    if (!self || self->key_size <= 0) { /* fall through to free */ }
    else if (op == 0) {                 // UnionWith
        for (int64_t i = 0; i < n; i++) {
            int64_t before = self->count;
            bz_dict_set_gen(self, keys[i], (void*)1);
            if (strs && self->count != before)
                if (void* s = stringOf(keys[i])) bz_string_retain(s);
        }
    } else if (op == 1) {               // ExceptWith
        for (int64_t i = 0; i < n; i++)
            removeKey(self, keys[i]);
    } else {                            // IntersectWith / IsSubsetOf / IsSupersetOf
        // Build a temp membership set from the snapshot, keyed like self.
        auto* other = (bz_dict_t*)bz_dict_alloc_generic(
            self->key_size, self->hash_fn, self->eq_fn);
        for (int64_t i = 0; i < n; i++)
            bz_dict_set_gen(other, keys[i], (void*)1);
        if (op == 2) {                  // IntersectWith: keep self ∩ other
            // Snapshot self's keys first, then remove every key not in `other`.
            void** selfKeys = nullptr; int64_t sn = 0;
            bz_dict_keys_gen(self, &selfKeys, &sn);
            for (int64_t i = 0; i < sn; i++) {
                if (!bz_dict_contains_gen(other, selfKeys[i]))
                    removeKey(self, selfKeys[i]);
                free(selfKeys[i]);
            }
            free(selfKeys);
        } else if (op == 3) {           // IsSubsetOf: every self element in other
            result = 1;
            void** selfKeys = nullptr; int64_t sn = 0;
            bz_dict_keys_gen(self, &selfKeys, &sn);
            for (int64_t i = 0; i < sn; i++) {
                if (!bz_dict_contains_gen(other, selfKeys[i])) result = 0;
                free(selfKeys[i]);
            }
            free(selfKeys);
        } else if (op == 4) {           // IsSupersetOf: every other element in self
            result = 1;
            for (int64_t i = 0; i < n; i++)
                if (!bz_dict_contains_gen(self, keys[i])) result = 0;
        }
        bz_dict_free(other, nullptr);   // sentinel values: nothing to dispose
    }
    for (int64_t i = 0; i < n; i++) {
        if (strs == 2)
            if (void* s = stringOf(keys[i])) bz_string_release(s);
        free(keys[i]);
    }
    free(keys);
    return result;
}

int32_t bz_set_algebra_gen(void* selfp, void** keys, int64_t n, int32_t op) {
    return set_algebra(selfp, keys, n, op, 0);
}

extern "C" int32_t bz_set_algebra_strings(void* selfp, void** keys, int64_t n,
                                          int32_t op, int32_t owned_keys) {
    return set_algebra(selfp, keys, n, op, owned_keys ? 2 : 1);
}

// issue #429 / §28.9 / §4.10: release every live string element's +1.
// A Set<string> stores each element as a bz_string* in the generic-key
// table's key slot (key_size == sizeof(void*)). This function reads the
// string pointer from each key's raw bytes and calls bz_string_release on
// it BEFORE bz_dict_free frees the key copy. Call this immediately before
// bz_dict_free(d, null) — after this call the RC accounting is discharged;
// the subsequent bz_dict_free reclaims the key copies and the table itself.
// null/empty-table safe; a no-op on a non-generic table.
void bz_set_string_keys_release(void* dp) {
    if (!dp) return;
    auto* d = (bz_dict_t*)dp;
    // narrow #6314 (§28.2, v0.357): a header quarantined by
    // bz_dict_mark_disposed has no bucket array left (and no keys to release);
    // the scope-end release of a set already disposed explicitly reaches here.
    if (d->disposed) return;
    if (d->key_size != (int64_t)sizeof(void*)) return;  // not a pointer-key set
    for (int64_t i = 0; i < d->capacity; i++) {
        bz_entry_t& e = d->buckets[i];
        if (e.key && !e.deleted) {
            void* strPtr;
            memcpy(&strPtr, e.key, sizeof(void*));
            if (strPtr) bz_string_release(strPtr);
        }
    }
}

// fix #4091 / §28.11 / §28.9: free each live element of a dict-backed
// `OwningSet<T>` whose T is a BORROWING built-in collection (Array / Stack /
// Queue / LinkedList / FrozenArray / Dictionary / SortedDictionary). The set
// stores each element as a void* in the generic-key table's key slot
// (key_size == sizeof(void*)); for each non-null live key this reads the
// pointer value and calls `dispose_coll` on it (the per-TypeRef thunk codegen
// builds in elementPolicyFor's #4054 borrowing-builtin arm, which calls the
// matching runtime free fn — bz_array_free / bz_llist_free / bz_dict_free —
// with NULL inner disposer). The borrow family does not own its elements, so
// the recursive element-axis is fixed at NULL; the dispose_coll thunk reclaims
// the inner collection's header + backing exactly once.
//
// Call this immediately before bz_dict_free(d, null) — after this call the
// inner collections have been freed; the subsequent bz_dict_free reclaims the
// key copies and the table itself. null/empty-table safe; a no-op on a
// non-generic table (key_size != sizeof(void*)). The dispose_coll argument may
// be null, in which case the helper is a no-op — the caller is responsible for
// never passing an OwningSet whose element type lacks a built-in collection
// disposer (codegen never sets dictKeyDisposer to null, by construction).
void bz_set_coll_keys_dispose(void* dp, void (*dispose_coll)(void*)) {
    if (!dp || !dispose_coll) return;
    auto* d = (bz_dict_t*)dp;
    // narrow #6314 (§28.2, v0.357): a quarantined header has no bucket array —
    // same reason as bz_set_string_keys_release above.
    if (d->disposed) return;
    if (d->key_size != (int64_t)sizeof(void*)) return;  // not a pointer-key set
    for (int64_t i = 0; i < d->capacity; i++) {
        bz_entry_t& e = d->buckets[i];
        if (e.key && !e.deleted) {
            void* collPtr;
            memcpy(&collPtr, e.key, sizeof(void*));
            if (collPtr) dispose_coll(collPtr);
        }
    }
}

// issue #429 / §28.9 / §4.10: like bz_dict_clear(d, null) but also releases
// each live element's string +1 before freeing the key copy. Used by
// Set<string>.Clear() so that cleared string elements are reclaimed (else
// they would leak). The table itself stays allocated and usable afterward,
// as with bz_dict_clear.
void bz_dict_clear_set_strings(void* dp) {
    if (!dp) return;
    auto* d = (bz_dict_t*)dp;
    if (d->key_size != (int64_t)sizeof(void*)) return;
    for (int64_t i = 0; i < d->capacity; i++) {
        bz_entry_t& e = d->buckets[i];
        if (e.key && !e.deleted) {
            // Release the string element (+1 discharge) before freeing key copy.
            void* strPtr;
            memcpy(&strPtr, e.key, sizeof(void*));
            if (strPtr) bz_string_release(strPtr);
            free(e.key);
            // value is a sentinel (1) — nothing to dispose
        }
    }
    memset(d->buckets, 0, (size_t)d->capacity * sizeof(bz_entry_t));
    d->count = 0;
    d->order_count = 0;  // issue #622: reset insertion-order tracking on Clear
    // fix #4623 / §29.12, v0.307: Clear() is a listed structural operation
    // ("Add, ..., Clear, ...") — this string-releasing twin of bz_dict_clear
    // must bump mod_count exactly as bz_dict_clear does, else a `for` over a
    // Set<string> that Clear()s the same set mid-iteration never raises
    // InvalidOperationException (a false negative — the enumerator keeps
    // walking a table that was just emptied underneath it).
    d->mod_count++;  // §29.12 / #4623: structural mutation
}

// issue #429 / §28.9 / §4.10: like bz_dict_remove_gen but releases the
// removed string element's +1 before freeing the key copy. Used by
// Set<string>.Remove() so that the removed element is reclaimed (else it
// would leak). Returns true iff the element was present and removed.
bool bz_dict_remove_set_string(void* dp, const void* key) {
    auto* d = (bz_dict_t*)dp;
    if (!d || !key || d->key_size <= 0) return false;
    uint32_t h = (uint32_t)d->hash_fn(key);
    int64_t idx = dict_find_gen(d, key, h);
    if (idx < 0) return false;
    dict_order_remove(d, idx);  // issue #622: untrack this slot from insertion order
    // Release the string element's +1 before freeing the key copy.
    if (d->buckets[idx].key) {
        void* strPtr;
        memcpy(&strPtr, d->buckets[idx].key, sizeof(void*));
        if (strPtr) bz_string_release(strPtr);
    }
    free(d->buckets[idx].key);
    d->buckets[idx].key = nullptr;
    d->buckets[idx].val = nullptr;
    d->buckets[idx].deleted = true;
    d->count--;
    // fix #4623 / §29.12, v0.307: Remove() is a listed structural operation
    // ("Add, ..., Remove, ..."), same as bz_dict_remove_gen (the non-string
    // twin this function otherwise mirrors) and bz_dict_remove_str — this
    // string-releasing Set<string> path was the one sibling that skipped the
    // bump, so a `for` over a Set<string> that Remove()s the same set
    // mid-iteration never raised InvalidOperationException (false negative).
    d->mod_count++;  // §29.12 / #4623: structural mutation
    return true;
}

// ---------------------------------------------------------------------------
// bz_llist_t — doubly-linked list (stdlib §4.6 / §4.7)
// ---------------------------------------------------------------------------

// Node layout: prev*, next*, then elem_size bytes of element value inline.
// The list header tracks head, tail, count, and the fixed elem_size used to
// allocate nodes (so remove/free don't need a separately-passed elem_size).
struct bz_llist_node_t {
    bz_llist_node_t* prev;
    bz_llist_node_t* next;
    // #869 / §28.11: monotonic insertion sequence, so OwningLinkedList disposal
    // can run in REVERSE-INSERTION order regardless of whether elements were
    // added at the head (AddFirst) or tail (AddLast) — the head/tail POSITION is
    // not insertion order once AddFirst/AddBefore are mixed in.
    int64_t          seq;
    // #9543 lane B: the list the node was allocated for, so a read of a
    // node's value (bz_llist_node_value_ptr) can record the hand-out on a
    // paired list. Runtime-internal: codegen never reads a node (every access
    // is a `bz_llist_*` call, and the element offset is this struct's size).
    struct bz_llist_t* owner;
    // element bytes follow immediately — flexible array trick via alloc
};

struct bz_llist_t {
    // fix #8533 (§8.2 / §28.5, v0.357): word 0 is the runtime-owned
    // `bz_llist_vtable` (bezel_runtime_refcounting.cpp), set by
    // bz_llist_alloc, so a list at an `IDisposable` slot is disposed through
    // the ordinary class dispatch. Codegen never reads this struct (every
    // access is a `bz_llist_*` call), so the word is runtime-internal.
    void*            vtable;
    bz_llist_node_t* head;
    bz_llist_node_t* tail;
    int64_t          count;
    int64_t          elem_size;
    int64_t          next_seq;  // #869: next insertion sequence to assign.
    // §29.12 / issue #1232: modification epoch. Bumped on every structural
    // mutation (AddFirst/Last/Before/After, Remove*, Pop*). Captured by
    // lowerLinkedListFor at loop start; checked per iteration.
    int64_t          mod_count;
    // fix #3026: kind tag (BZ_RUNTIME_KIND_LLIST) set by bz_llist_alloc;
    // reported by bz_runtime_kind. Since #8533 the list is IDENTIFIED by its
    // word-0 vtable, not by this field.
    int64_t          kind;
    // fix #6519 (§28.11 / stdlib §4.7, v0.338): the element disposer of an
    // OWNING list, recorded at CONSTRUCTION (bz_llist_set_elem_disposer) for
    // exactly the reason #2608 records it on bz_array_t — the concrete type is
    // known only at construction, and an erased free site (the owning
    // enumerable wrap, `bz_llist_free(list, NULL)`) cannot recover it from the
    // static type it was handed.
    //
    // NULL (calloc-zeroed) means "borrowing / no element disposal", i.e.
    // exactly the pre-#6519 behaviour, so an untagged list can never be
    // over-disposed by the consulting path.
    void (*elem_disposer)(void*);
    // fix #8533 (§28.5 / §28.11, v0.357): what disposing this list through an
    // ERASED slot (an `IDisposable`) must run per element, recorded at
    // CONSTRUCTION (bz_llist_set_dyn_disposer). It is a SEPARATE field from
    // `elem_disposer` on purpose: that one is set for an OWNING list only and
    // its NULL is read as "borrowing" by the owning-enumerable wrap
    // (bz_llist_free_owning_wrap), whereas this one also carries a BORROWING
    // list's own element release — `LinkedList<string>` co-owns a +1 per
    // element (§28.11) — which the typed free takes from the static type.
    // Consulted ONLY by bz_llist_obj_dispose. Null (calloc) for a list the
    // runtime itself produced.
    void (*dyn_disposer)(void*);
    // The §8.5 default rendering as the string LITERAL codegen emitted (rc
    // sentinel, never freed); null for a runtime-produced list.
    void* type_name;
    int8_t dyn_stamped;   // the two above were recorded
    // #9543 lane B: the function-value pairing of a `LinkedList<F>` — the
    // same three fields, with the same meaning, as `bz_array_t`'s (see
    // *the function VALUE slot of a `Queue<F>`*). Zero is unpaired.
    //
    // #10583 (§28.9 / §28.11, v0.361): the same field carries the OBJECT
    // pairing of a `LinkedList<Object>` (stamp value 2, the array-backed
    // family's `BZ_SEQ_OBJFN_PAIRED`): the payload lives in the NODE, not in
    // an array slot, so the array-backed stamp never reaches it and the
    // pairing has to be built for the node family. Like the array-backed one,
    // the occupant is only known at run time (a class instance, a string, a
    // box or a function value's object view), so every take and give-back
    // tests it (`bz_obj_is_fnval`).
    int8_t  fn_paired;
    int8_t  fn_lent;
    int32_t fn_pins;
};

// #10583 (§28.9 / §28.11, v0.361): the `Object`-typed ELEMENT slot of a
// linked list. The array-backed family's twin (lane C's stamp value 2,
// `BZ_SEQ_OBJFN_PAIRED`): only a function-value occupant holds a reference
// the slot can pair, so every take and give-back tests the occupant
// (`bz_obj_is_fnval`) and every other occupant is left exactly as on an
// unstamped list.
static const int8_t BZ_LLIST_OBJFN_PAIRED = 2;

static inline void llist_lend(bz_llist_t* l) {
    if (!l || !l->fn_paired) return;
    if (!__atomic_load_n(&l->fn_lent, __ATOMIC_RELAXED))
        __atomic_store_n(&l->fn_lent, (int8_t)1, __ATOMIC_RELAXED);
}
static inline bool llist_is_lent(const bz_llist_t* l) {
    return __atomic_load_n(&l->fn_lent, __ATOMIC_RELAXED) != 0 ||
           __atomic_load_n(&l->fn_pins, __ATOMIC_RELAXED) > 0;
}
static inline void* llist_node_fn(bz_llist_node_t* n);

// Allocate a node with elem_size bytes of value storage, stamping it with the
// list's next insertion sequence (#869).
static bz_llist_node_t* llist_node_alloc(bz_llist_t* l, int64_t elem_size,
                                         const void* elem) {
    auto* n = (bz_llist_node_t*)calloc(
        1, sizeof(bz_llist_node_t) + (size_t)elem_size);
    if (elem && elem_size > 0)
        memcpy((char*)n + sizeof(bz_llist_node_t), elem, (size_t)elem_size);
    n->owner = l;  // #9543 lane B
    // #9543 lane B: a paired list's slot takes a reference of its own.
    // #10583 (§28.9 / §28.11, v0.361): an `Object`-typed slot pairs only a
    // function-value occupant (the array-backed family's occupant test), so
    // every other occupant is stored exactly as on an unstamped list. The
    // lane-B row (a FUNCTION-typed slot) is unchanged.
    if (l->fn_paired && elem) {
        if (l->fn_paired == BZ_LLIST_OBJFN_PAIRED) {
            void* v = *(void* const*)elem;
            if (elem_size == 8 && bz_obj_is_fnval(v)) bz_dict_fnval_take(v);
        } else {
            bz_dict_fnval_take(*(void* const*)elem);
        }
    }
    n->seq = l->next_seq++;  // #869: monotonic insertion order
    l->mod_count++;  // §29.12 / #1232: structural mutation (covers all Add*)
    return n;
}

void* bz_llist_alloc(int64_t elem_size) {
    auto* l = (bz_llist_t*)calloc(1, sizeof(bz_llist_t));
    if (!l) bz_alloc_fail("LinkedList<T> header");
    l->vtable = (void*)bz_llist_vtable;  // fix #8533
    l->kind = BZ_RUNTIME_KIND_LLIST;  // fix #3026
    l->elem_size = elem_size;
    return l;
}

// fix #6519 (§28.11 / stdlib §4.7, v0.338): the bz_llist_t twin of
// #2608's `bz_array_set_elem_disposer`. Codegen emits this only for a
// concrete OWNING list (`new OwningLinkedList<T>()`) whose element policy
// yields a disposer thunk; a borrowing `LinkedList<T>` is never tagged and
// keeps the calloc-zeroed NULL. Idempotent, like the array twin, so a
// stamp-then-override sequence is supported.
void bz_llist_set_elem_disposer(void* listp, void (*dispose_elem)(void*)) {
    if (!listp) return;
    ((bz_llist_t*)listp)->elem_disposer = dispose_elem;
}

int64_t bz_llist_count(void* listp) {
    return listp ? ((bz_llist_t*)listp)->count : 0;
}

int64_t bz_llist_get_mod(void* listp) {
    return listp ? ((bz_llist_t*)listp)->mod_count : 0;
}

// fix #10841 (§29.12, v0.363): the epoch of an ERASED collection backing — the
// value behind an `IReadOnlyCollection<T>` / `IOwningCollection<T>` view,
// whose kind is known only at run time. The three backings are told apart by
// their word-0 vtable, exactly as bz_runtime_kind tells them apart, so nothing
// is read past word 0 of a block whose kind is not one of the three. Any other
// value (a user class behind the view) answers a constant 0, so the codegen's
// per-advance comparison never trips for it.
extern "C" int64_t bz_runtime_get_mod(void* p) {
    if (!p) return 0;
    if (bz_word0_is_array(p)) return ((bz_array_t*)p)->mod_count;
    if (bz_word0_is(p, (void*)bz_llist_vtable))
        return ((bz_llist_t*)p)->mod_count;
    if (bz_word0_is(p, (void*)bz_dict_vtable))
        return ((bz_dict_t*)p)->mod_count;
    return 0;
}

void* bz_llist_add_first(void* listp, const void* elem, int64_t elem_size) {
    auto* l = (bz_llist_t*)listp;
    if (!l) return nullptr;
    bz_llist_node_t* n = llist_node_alloc(l, elem_size, elem);
    n->next = l->head;
    n->prev = nullptr;
    if (l->head) l->head->prev = n;
    l->head = n;
    if (!l->tail) l->tail = n;
    l->count++;
    return n;
}

void* bz_llist_add_last(void* listp, const void* elem, int64_t elem_size) {
    auto* l = (bz_llist_t*)listp;
    if (!l) return nullptr;
    bz_llist_node_t* n = llist_node_alloc(l, elem_size, elem);
    n->prev = l->tail;
    n->next = nullptr;
    if (l->tail) l->tail->next = n;
    l->tail = n;
    if (!l->head) l->head = n;
    l->count++;
    return n;
}

void* bz_llist_add_before(void* listp, void* nodep, const void* elem,
                           int64_t elem_size) {
    auto* l = (bz_llist_t*)listp;
    auto* node = (bz_llist_node_t*)nodep;
    if (!l || !node) return nullptr;
    if (node == l->head) return bz_llist_add_first(listp, elem, elem_size);
    bz_llist_node_t* n = llist_node_alloc(l, elem_size, elem);
    n->next = node;
    n->prev = node->prev;
    if (node->prev) node->prev->next = n;
    node->prev = n;
    l->count++;
    return n;
}

void* bz_llist_add_after(void* listp, void* nodep, const void* elem,
                          int64_t elem_size) {
    auto* l = (bz_llist_t*)listp;
    auto* node = (bz_llist_node_t*)nodep;
    if (!l || !node) return nullptr;
    if (node == l->tail) return bz_llist_add_last(listp, elem, elem_size);
    bz_llist_node_t* n = llist_node_alloc(l, elem_size, elem);
    n->prev = node;
    n->next = node->next;
    if (node->next) node->next->prev = n;
    node->next = n;
    l->count++;
    return n;
}

// Internal: unlink and free `node`, calling dispose_elem if non-null.
static void llist_unlink(bz_llist_t* l, bz_llist_node_t* node,
                         void (*dispose_elem)(void*)) {
    if (node->prev) node->prev->next = node->next;
    else l->head = node->next;
    if (node->next) node->next->prev = node->prev;
    else l->tail = node->prev;
    l->count--;
    l->mod_count++;  // §29.12 / #1232: structural mutation (covers all Remove*/Pop*)
    if (l->fn_paired) {  // #9543 lane B: the slot goes back by the rule
        void* v = llist_node_fn(node);
        // #10583 (§28.9 / §28.11, v0.361): an `Object`-typed slot pairs only a
        // function-value occupant; every other occupant keeps the caller's
        // disposer. A paired function value's slot is NULLed, so a disposer
        // that runs over the remaining occupants cannot reach it.
        if (v && (l->fn_paired != BZ_LLIST_OBJFN_PAIRED ||
                  bz_obj_is_fnval(v))) {
            seq_slot_giveback(llist_is_lent(l), v);
            if (l->fn_paired == BZ_LLIST_OBJFN_PAIRED)
                *(void**)((char*)node + sizeof(bz_llist_node_t)) = nullptr;
        }
        if (l->fn_paired != BZ_LLIST_OBJFN_PAIRED) dispose_elem = nullptr;
    }
    if (dispose_elem) {
        void* vp = (char*)node + sizeof(bz_llist_node_t);
        // For OwningLinkedList<T: class>, element bytes hold a pointer; load it.
        void* obj = *(void**)vp;
        if (obj) dispose_elem(obj);
    }
    free(node);
}

void bz_llist_remove_first(void* listp, void (*dispose_elem)(void*)) {
    auto* l = (bz_llist_t*)listp;
    if (!l || !l->head) return;
    llist_unlink(l, l->head, dispose_elem);
}

void bz_llist_remove_last(void* listp, void (*dispose_elem)(void*)) {
    auto* l = (bz_llist_t*)listp;
    if (!l || !l->tail) return;
    llist_unlink(l, l->tail, dispose_elem);
}

void bz_llist_remove_node(void* listp, void* nodep,
                           void (*dispose_elem)(void*)) {
    auto* l = (bz_llist_t*)listp;
    auto* node = (bz_llist_node_t*)nodep;
    if (!l || !node) return;
    llist_unlink(l, node, dispose_elem);
}

// fix #642 / stdlib §4.7: PopFirst() / PopLast() — copy the first/last element
// into *out, transferring ownership to the caller, then unlink WITHOUT disposal.
// Unlike llist_unlink (which calls dispose_elem), these never invoke a disposer.
void bz_llist_pop_first(void* listp, void* out, int64_t elem_size) {
    auto* l = (bz_llist_t*)listp;
    if (!l || !l->head || !out) return;
    bz_llist_node_t* node = l->head;
    llist_lend(l);  // #9543 lane B: a hand-out of a paired slot
    // Copy the inline element bytes into the caller's output buffer.
    memcpy(out, (char*)node + sizeof(bz_llist_node_t), (size_t)elem_size);
    // Unlink without disposal (ownership transferred to caller).
    llist_unlink(l, node, /*dispose_elem=*/nullptr);
}

void bz_llist_pop_last(void* listp, void* out, int64_t elem_size) {
    auto* l = (bz_llist_t*)listp;
    if (!l || !l->tail || !out) return;
    bz_llist_node_t* node = l->tail;
    llist_lend(l);  // #9543 lane B: a hand-out of a paired slot
    memcpy(out, (char*)node + sizeof(bz_llist_node_t), (size_t)elem_size);
    llist_unlink(l, node, /*dispose_elem=*/nullptr);
}

// Find by memcmp equality on the inline element bytes.
// For class-typed elements (pointer-sized), elem points to a pointer; we
// compare the pointer value (reference identity, per §8.3 / §4.6).
void* bz_llist_find(void* listp, const void* elem, int64_t elem_size) {
    auto* l = (bz_llist_t*)listp;
    if (!l || !elem) return nullptr;
    for (bz_llist_node_t* n = l->head; n; n = n->next) {
        void* vp = (char*)n + sizeof(bz_llist_node_t);
        if (memcmp(vp, elem, (size_t)elem_size) == 0) return n;
    }
    return nullptr;
}

void* bz_llist_first_node(void* listp) {
    return listp ? ((bz_llist_t*)listp)->head : nullptr;
}

void* bz_llist_last_node(void* listp) {
    return listp ? ((bz_llist_t*)listp)->tail : nullptr;
}

void* bz_llist_node_value_ptr(void* nodep) {
    if (nodep) llist_lend(((bz_llist_node_t*)nodep)->owner);  // #9543 lane B
    return nodep ? (char*)nodep + sizeof(bz_llist_node_t) : nullptr;
}

// #9543 lane B: the same address for a reader that takes a reference of its
// own before anything else runs (codegen's `confirmFnSlotReadTaken`).
extern "C" void* bz_llist_node_value_ptr_tracked(void* nodep) {
    return nodep ? (char*)nodep + sizeof(bz_llist_node_t) : nullptr;
}

static inline void* llist_node_fn(bz_llist_node_t* n) {
    return *(void**)((char*)n + sizeof(bz_llist_node_t));
}

extern "C" void bz_llist_fnval_pair(void* listp) {
    auto* l = (bz_llist_t*)listp;
    if (!l || l->count != 0) return;  // only an EMPTY list is stamped
    l->fn_paired = 1;
}
// #10583 (§28.9 / §28.11, v0.361): the `Object`-typed element slot of a
// linked list — the node-backed twin of lane C's `bz_seq_objfn_pair`. The
// list is stamped while it is still EMPTY, and every take and give-back
// tests the occupant (`bz_obj_is_fnval`): a function value's object view
// holds a reference the slot can pair, every other occupant is left exactly
// as on an unstamped list.
extern "C" void bz_llist_objfn_pair(void* listp) {
    auto* l = (bz_llist_t*)listp;
    if (!l || l->count != 0) return;  // only an EMPTY list is stamped
    l->fn_paired = BZ_LLIST_OBJFN_PAIRED;
}
// The list twins of the queue entry points above (same contracts).
extern "C" void bz_llist_fnval_adopt(void* listp, void* v) {
    auto* l = (bz_llist_t*)listp;
    if (!l || !l->fn_paired || !v) return;
    seq_fnval_adopt(v);
}
extern "C" void bz_llist_fnval_relieved(void* listp, void* v) {
    auto* l = (bz_llist_t*)listp;
    if (!l || !v) return;
    seq_fnval_relieved(l->fn_paired != 0, v);
}

// #10583 (§28.9 / §28.11, v0.361): the hand-off halves of a store into a
// linked list's `Object`-typed element slot — the node-backed twins of
// `bz_seq_fnval_adopt` / `bz_seq_fnval_relieved`. A FRESH producer's
// reference becomes the slot's (the store took an extra one in the runtime);
// a bare closure LOCAL that releases its own at its scope end re-counts the
// slot's reference as one the value always had. Both test the OCCUPANT
// first: an `Object` slot may hold a class instance, a string or a box, and
// the cell arithmetic is the function value's alone.
extern "C" void bz_llist_objfn_adopt(void* listp, void* v) {
    auto* l = (bz_llist_t*)listp;
    if (!l || l->fn_paired != BZ_LLIST_OBJFN_PAIRED || !v) {
        // fix #10670 (§28.9 / §28.11, v0.361): an UNPAIRED list's store took
        // NO reference of its own: the slot holds the CALLER's reference, so
        // the call site must not give it back.
        if (v) objfn_keep_held(bz_closure_base(v));
        return;
    }
    if (!bz_obj_is_fnval(v)) return;  // not a function value: nothing to pair
    seq_fnval_adopt(v);
}
extern "C" void bz_llist_objfn_relieved(void* listp, void* v) {
    auto* l = (bz_llist_t*)listp;
    if (!l || l->fn_paired != BZ_LLIST_OBJFN_PAIRED || !v) return;
    if (!bz_obj_is_fnval(v)) return;  // not a function value: nothing to pair
    seq_fnval_relieved(/*paired=*/true, v);
}

void* bz_llist_node_next(void* nodep) {
    return nodep ? ((bz_llist_node_t*)nodep)->next : nullptr;
}

void* bz_llist_node_prev(void* nodep) {
    return nodep ? ((bz_llist_node_t*)nodep)->prev : nullptr;
}

// fix #6519 (§28.11 / stdlib §4.7, v0.338): the OWNING enumerable wrap's
// slot-1 free — the bz_llist_t twin of `bz_array_free_owning_wrap`. Same
// question, same answer, asked with the list's own header:
//
//   * `IEnumerable<T>` head — the wrap installs the BORROWING `Current`, so
//     iteration LENDS each element and the list still holds every one of them
//     at Dispose. The header disposer recorded at construction is
//     authoritative, and skipping it is #6519's leak: an `OwningLinkedList<Item>`
//     behind an `owned IEnumerable<Item>` field stranded both Items
//     (MEASURED 32 B / 2 allocs on base; 1,440,000 B / 90,000 allocs at 300×300).
//
//   * `IOwningEnumerable<T>` head — §29.1/§29.2 make slot 3 `TakeCurrent`, so
//     ownership LEAVES the list at each yield. `wrapLinkedListAsIEnumerable`
//     routes that head to the DRAINING wrap (`owningDrainWrapForHead` →
//     `wrapLinkedListAsIOwningEnumerator`), whose `bz_llist_drain_next` REMOVES
//     each node, so the header is a harmless no-op on an emptied list. But the
//     OWNING wrap (`wrapOwnedLinkedListAsIEnumerable`) does NOT drain —
//     MEASURED, zero `bz_llist_drain_next` calls in the IR of a callee-owned
//     `IOwningEnumerable<Item>` return, where the wrap used is
//     `bz$llenumown$ptr$Dispose` — so there the loop has already discharged
//     each element while the list still holds the pointer, and consulting the
//     header is a DOUBLE DISPOSE. The head is therefore passed as an explicit
//     flag rather than inferred; header-always over-disposes, no-header leaks,
//     and only the head separates them (the same measured argument #6439
//     records for the array-backed families).
//
// `fallback` is the element-type-derived disposer, used when the header
// carries none — the untagged-borrowing-list case, where it keeps the
// `LinkedList<string>` +1 release that the insert side's retain paired.
void bz_llist_free_owning_wrap(void* listp, void (*fallback)(void*),
                               int32_t consult_header) {
    if (!listp) return;
    auto* l = (bz_llist_t*)listp;
    void (*disp)(void*) = consult_header && l->elem_disposer
                              ? l->elem_disposer
                              : fallback;
    bz_llist_free(listp, disp);
}

// The CONTENTS half of bz_llist_free: dispose the elements, free the nodes
// and leave an EMPTY list — the header stays. Split out by fix #8533 so the
// class-protocol Dispose (bz_llist_obj_dispose) can run it without freeing a
// header its caller's reclaim step frees.
static void bz_llist_release_contents(bz_llist_t* l,
                                      void (*dispose_elem)(void*)) {
    if (l->fn_paired) {  // #9543 lane B: every slot goes back by the rule
        const bool lent = llist_is_lent(l);
        for (bz_llist_node_t* p = l->tail; p; p = p->prev) {
            void* v = llist_node_fn(p);
            if (!v) continue;
            // #10583 (§28.9 / §28.11, v0.361): an `Object`-typed slot pairs
            // only a function-value occupant; every other occupant keeps the
            // caller's disposer. A paired function value's slot is NULLed, so
            // the disposer below cannot reach it.
            if (l->fn_paired != BZ_LLIST_OBJFN_PAIRED ||
                bz_obj_is_fnval(v)) {
                seq_slot_giveback(lent, v);
                if (l->fn_paired == BZ_LLIST_OBJFN_PAIRED)
                    *(void**)((char*)p + sizeof(bz_llist_node_t)) = nullptr;
            }
        }
        if (l->fn_paired != BZ_LLIST_OBJFN_PAIRED) dispose_elem = nullptr;
    }
    // §28.11 (#869): dispose elements in REVERSE-INSERTION order — last-inserted
    // first. The positional tail→head walk only equals reverse-insertion when
    // every element was AddLast'd; once AddFirst/AddBefore are mixed in, the
    // head/tail position no longer tracks insertion order, so dispose by
    // DESCENDING insertion sequence (n->seq). Collect the live nodes, sort by
    // seq descending, dispose in that order, then free the nodes and the list.
    // dispose_elem is null for value-typed T (nothing to dispose), so the
    // collect+sort is skipped in that common case.
    if (dispose_elem && l->count > 0) {
        int64_t cap = l->count;
        bz_llist_node_t** arr =
            (bz_llist_node_t**)malloc((size_t)cap * sizeof(bz_llist_node_t*));
        if (arr) {
            int64_t i = 0;
            for (bz_llist_node_t* p = l->head; p && i < cap; p = p->next)
                arr[i++] = p;
            std::sort(arr, arr + i,
                      [](bz_llist_node_t* a, bz_llist_node_t* b) {
                          return a->seq > b->seq;  // descending = reverse-insertion
                      });
            for (int64_t k = 0; k < i; k++) {
                void* obj = *(void**)((char*)arr[k] + sizeof(bz_llist_node_t));
                if (obj) dispose_elem(obj);
            }
            free(arr);
        } else {
            // Allocation failed: fall back to the positional reverse walk (still
            // correct for the AddLast-only case; best effort otherwise).
            for (bz_llist_node_t* p = l->tail; p; p = p->prev) {
                void* obj = *(void**)((char*)p + sizeof(bz_llist_node_t));
                if (obj) dispose_elem(obj);
            }
        }
    }
    // Free all nodes (order irrelevant now).
    bz_llist_node_t* n = l->head;
    while (n) {
        bz_llist_node_t* nx = n->next;
        free(n);
        n = nx;
    }
    l->head = nullptr;
    l->tail = nullptr;
    l->count = 0;
}

void bz_llist_free(void* listp, void (*dispose_elem)(void*)) {
    auto* l = (bz_llist_t*)listp;
    if (!l) return;
    bz_llist_release_contents(l, dispose_elem);
    free(l);  // … and the list header.
}

// fix #8533 (§28.5 / §28.11, v0.357): record the element disposer an erased
// disposal of this list must run (see `dyn_disposer`) and its §8.5 name — at
// construction, and with `only_if_unset` after a call whose static result
// type is a linked list (see bz_dict_set_dyn_disposers). Null-safe.
extern "C" void bz_llist_set_dyn_disposer(void* listp,
                                          void (*dispose_elem)(void*),
                                          void* type_name,
                                          int32_t only_if_unset) {
    if (!listp || !bz_word0_is(listp, (void*)bz_llist_vtable)) return;
    auto* l = (bz_llist_t*)listp;
    if (only_if_unset && l->dyn_stamped) return;
    l->dyn_disposer = dispose_elem;
    l->type_name = type_name;
    l->dyn_stamped = 1;
}

// fix #8533 (§28.4 step 2 / §28.5, v0.357): bz_llist_vtable's Dispose slot —
// the CLASS-protocol Dispose of LinkedList / OwningLinkedList, reached when
// the list is discharged through an `IDisposable` (or other erased) slot:
// the elements are disposed (reverse-insertion, §28.11) with the disposer
// recorded in the header, the nodes freed, and the header left for the
// caller's reclaim step. Idempotent (§28.4): a second call finds it empty.
extern "C" void bz_llist_obj_dispose(void* listp) {
    auto* l = (bz_llist_t*)listp;
    if (!l) return;
    bz_llist_release_contents(l, l->dyn_disposer);
    l->mod_count++;  // §29.12: a structural mutation, as Clear is
}

// `bz_runtime_dispose`'s list arm. A recorded list carries its type's name.
static void bz_llist_free_recorded(void* listp, void (*dispose_elem)(void*)) {
    auto* l = (bz_llist_t*)listp;
    bz_llist_free(listp, l->type_name ? l->dyn_disposer : dispose_elem);
}

// bz_llist_vtable's ToString slot: §8.5's default, the qualified type name —
// the instantiation name stamped at construction, else the head alone.
extern "C" void* bz_llist_obj_tostring(void* listp) {
    if (listp && ((bz_llist_t*)listp)->type_name)
        return ((bz_llist_t*)listp)->type_name;
    static const char name[] = "System.Collections.Generic.LinkedList";
    return bz_make_string(name, (int64_t)(sizeof(name) - 1));
}

// #639 / stdlib §4.7 v0.135: OwningLinkedList<T>.Drain() per-element pop.
// Pops the head node (front-to-back / head-to-tail per §28.11 "iteration order").
// Returns the pointer stored inline in the head node into *val_out, then
// unlinks and frees the node WITHOUT disposal (ownership transferred to caller).
// Returns true if a node was popped; false if the list is empty.
bool bz_llist_drain_next(void* listp, void** val_out) {
    auto* l = (bz_llist_t*)listp;
    if (!l || !l->head) return false;
    bz_llist_node_t* node = l->head;
    llist_lend(l);  // #9543 lane B: a hand-out of a paired slot
    // Element bytes stored inline after the node header; for class-typed T this
    // is a single void* (the owned class pointer).
    void* elem = *(void**)((char*)node + sizeof(bz_llist_node_t));
    if (val_out) *val_out = elem;
    // Unlink without disposal — ownership transferred to caller.
    llist_unlink(l, node, /*dispose_elem=*/nullptr);
    return true;
}

// ---------------------------------------------------------------------------
// Random
// ---------------------------------------------------------------------------

// fix #8000 (§12.7 / §8.2, v0.355): the handle opens with its runtime type
// tag (bz_random_vtable) so `o is Random` at an `Object` carrier is answered;
// codegen never reads the state.
struct bz_rng_t {
    void* vtable;        // bz_random_vtable
    uint64_t state[2];   // xorshift128+
};

static uint64_t xorshift128_next(uint64_t* s) {
    uint64_t t = s[0];
    uint64_t const r = s[1];
    s[0] = r;
    t ^= t << 23;
    t ^= t >> 17;
    t ^= r ^ (r >> 26);
    s[1] = t;
    return t + r;
}

// per stdlib §2.7: Random(seed) ctor — allocate an xorshift128+ state.
// fix #2238 / stdlib §2.7 / spec §31.4: OOM-harden the malloc. The pre-fix code
// wrote through `r` without a null check after malloc(sizeof(bz_rng_t)),
// SIGSEGVing on the next store. Returning NULL instead did not help: every
// consumer (bz_random_next_int / next_double / next_bytes) dereferences the
// handle unchecked, so the crash simply moved one call later. §31.4 requires
// termination — do it here, where the report can say what failed.
void* bz_random_alloc(int64_t seed) {
    auto* r = (bz_rng_t*)malloc(sizeof(bz_rng_t));
    if (!r) bz_alloc_fail("Random state");
    r->vtable = (void*)bz_random_vtable;  // fix #8000 (§8.2): identity at allocation
    r->state[0] = (uint64_t)seed ^ 0xdeadbeef12345678ULL;
    r->state[1] = (uint64_t)seed * 6364136223846793005ULL + 1442695040888963407ULL;
    if (r->state[0] == 0) r->state[0] = 1;
    if (r->state[1] == 0) r->state[1] = 1;
    return r;
}

void bz_random_free(void* r) { free(r); }

int32_t bz_random_next_int(void* rp, int32_t lo, int32_t hi_exclusive) {
    auto* r = (bz_rng_t*)rp;
    uint64_t v = xorshift128_next(r->state);
    if (hi_exclusive <= lo) return lo;
    return lo + (int32_t)(v % (uint64_t)(hi_exclusive - lo));
}

double bz_random_next_double(void* rp) {
    auto* r = (bz_rng_t*)rp;
    uint64_t v = xorshift128_next(r->state);
    // Map to [0, 1)
    return (double)(v >> 11) * (1.0 / 9007199254740992.0);
}

void bz_random_next_bytes(void* rp, uint8_t* buf, int64_t len) {
    auto* r = (bz_rng_t*)rp;
    for (int64_t i = 0; i < len; i += 8) {
        uint64_t v = xorshift128_next(r->state);
        int64_t chunk = (len - i) < 8 ? (len - i) : 8;
        memcpy(buf + i, &v, (size_t)chunk);
    }
}

// per stdlib §2.7 / #1359: NextInt64 — full 64-bit unsigned xorshift128+ value
// cast to int64_t (signed). Maps the full 64-bit range to [Long.MinValue..Long.MaxValue].
int64_t bz_random_next_long(void* rp) {
    auto* r = (bz_rng_t*)rp;
    return (int64_t)xorshift128_next(r->state);
}

// per stdlib §2.7 / #1359: NextBoolean — test the low bit of a fresh PRNG word.
int32_t bz_random_next_bool(void* rp) {
    auto* r = (bz_rng_t*)rp;
    return (int32_t)(xorshift128_next(r->state) & 1ULL);
}

// ---------------------------------------------------------------------------
// StringBuilder helper
// ---------------------------------------------------------------------------

// The bz.string struct layout: {ptr data, i64 len, i8 width}

// bz_array_enum_t: vtable-backed array enumerator for IEnumerator<T> protocol.
// Vtable layout matches our iterator state machines: [td, Dispose, MoveNext, Current].
struct bz_array_enum_t {
    void* vtable;      // points to bz_array_enum_vtable
    void* arr;         // the underlying bz_array_t*
    int64_t idx;       // current index (-1 = before first)
    int64_t esz;       // element size in bytes
};

static int32_t bz_array_enum_movenext(bz_array_enum_t* e) {
    e->idx++;
    return (e->idx < bz_array_len(e->arr)) ? 1 : 0;
}
static void* bz_array_enum_current(bz_array_enum_t* e) {
    return bz_array_ptr_at(e->arr, e->idx, e->esz);
}
static void bz_array_enum_dispose(bz_array_enum_t* e) {
    free(e);
}

// Static vtable: [self-ptr, Dispose, MoveNext, get_Current]
static void* bz_array_enum_vtable[4] = {
    nullptr,  // slot 0: filled at startup (see bz_array_enum_alloc)
    (void*)bz_array_enum_dispose,
    (void*)bz_array_enum_movenext,
    (void*)bz_array_enum_current
};

void* bz_array_enum_alloc(void* arr, int64_t elem_size) {
    seq_lend((bz_array_t*)arr);  // #9543 lane B: an enumerator hands slots out
    auto* e = (bz_array_enum_t*)calloc(1, sizeof(bz_array_enum_t));
    bz_array_enum_vtable[0] = bz_array_enum_vtable;  // self-referential td
    e->vtable = bz_array_enum_vtable;
    e->arr = arr;
    e->idx = -1;
    e->esz = elem_size;
    return e;
}

// ---------------------------------------------------------------------------
// Lazy LINQ enumerators (stdlib §5: "All are lazy unless documented otherwise").
//
// Every LINQ operator returns a deferred enumerator that does no work until it
// is enumerated (by a for-loop or a materializer like ToArray). The enumerators
// share the iterator vtable protocol [td, Dispose, MoveNext, Current] used by
// the codegen iterator state machines (LlvmBackend_Iterators.cpp) and the array
// enumerator above:
//   slot 0 = type descriptor (self-pointer sentinel)
//   slot 1 = Dispose(self) -> void
//   slot 2 = MoveNext(self) -> int32 (1 = advanced, 0 = exhausted)
//   slot 3 = Current(self)  -> void* (pointer to the current element's bytes)
//
// Element data is type-erased (raw bytes of `esz` bytes). Closures (predicates,
// selectors, key functions) are invoked through codegen-emitted trampolines
// with fixed C signatures so the runtime stays element-type-agnostic:
//   predicate trampoline: int32_t f(void* closure, const void* elem_ptr)
//   selector  trampoline: void    f(void* closure, const void* elem_ptr, void* out_ptr)
//   key       trampoline: int64_t f(void* closure, const void* elem_ptr)
// A lazy operator over an Array<T> wraps the array via bz_lazy_from_array; over
// another lazy enumerator it stores the upstream enumerator pointer directly,
// so chains (`a.Where(..).Select(..).Take(n)`) compose without materializing.
// ---------------------------------------------------------------------------

typedef int32_t (*bz_pred_fn)(void* closure, const void* elem);
typedef void    (*bz_sel_fn)(void* closure, const void* elem, void* out);
// stdlib §5 Ordering (#8384): the two trampolines an ordered sequence ranks a
// key by. `bz_keycmp_fn` is the key type's own `IComparable<TKey>.CompareTo`
// over two KEY SLOTS (negative / zero / positive, stdlib §2.8); `bz_keydrop_fn`
// releases the reference one key slot holds (a `string` key — the key
// function's result is a +1 the sort owns, §28.9), and is null for a key that
// carries none.
typedef int32_t (*bz_keycmp_fn)(const void* a, const void* b);
typedef void    (*bz_keydrop_fn)(void* key);
// One sort key of an ordered sequence (`OrderBy` contributes the first,
// each `ThenBy` one more). The key function is the SELECTOR shape
// (`bz_sel_fn`): it writes the key's own `ksz` bytes, so a key of any type
// the stdlib §5 ordering operators admit is carried at its own width instead
// of being squeezed through an `int64_t`. Their bound is
// `where TKey: IComparable<TKey>`, the stdlib §2.8 interface.
struct bz_order_level_t {
    void*         closure;  // key closure (a BORROW: the node that introduced it owns it)
    bz_sel_fn     keysel;   // void(closure, elem, out): writes the key's ksz bytes
    int64_t       ksz;      // key size in bytes
    bz_keycmp_fn  cmp;      // CompareTo over two key slots
    bz_keydrop_fn drop;     // release one key slot (null = nothing to release)
    int32_t       desc;     // OrderByDescending / ThenByDescending
    // fix #9781: a RECORDED-ORDER level (keysel == null). Its key is the
    // drained source's tie-group `rank[i]` at source POSITION i — the order a
    // named `IOrderedEnumerable<T>` snapshot was sorted into (see
    // bz_array_t::order_ranks). A BORROW of the ARRAY source's buffer.
    const int64_t* rank;
    int64_t        nrank;
};
// Element equality trampoline (Distinct): content-aware comparison the runtime
// cannot do over type-erased bytes (e.g. string content equality vs. raw bytes).
typedef int32_t (*bz_eq_fn)(const void* a, const void* b);
// Element hash trampoline (Union/Intersect/Except membership dict): maps an
// element's raw bytes to a uint64 hash value for the generic dict backing.
typedef uint64_t (*bz_hash_fn)(const void* elem);
// SelectMany selector trampoline: maps one element to a fresh lazy enumerator
// (the inner IEnumerable<U>). Returns an opaque bz_lazy_t* the runtime drains.
typedef void* (*bz_flatsel_fn)(void* closure, const void* elem);
// Zip combine trampoline: pairs one element from each source into the output.
typedef void  (*bz_comb_fn)(void* closure, const void* a, const void* b,
                            void* out);

enum bz_lazy_kind {
    BZ_LAZY_ARRAY,     // source = bz_array_t*, iterate by index
    BZ_LAZY_WHERE,     // filter via predicate
    BZ_LAZY_SELECT,    // project via selector (esz = output element size)
    BZ_LAZY_TAKE,      // first `n` elements
    BZ_LAZY_SKIP,      // skip first `n` elements
    BZ_LAZY_DISTINCT,  // de-duplicate (raw-byte equality, order preserved)
    BZ_LAZY_ORDERBY,   // materialize-on-first-MoveNext: sorted snapshot
    BZ_LAZY_SET,       // dict-backed Set<T> source: owned key snapshot by index
    BZ_LAZY_CONCAT,    // §5 Combination: yield all of `up`, then all of `down`
    BZ_LAZY_TAKEWHILE, // §5 Slicing: prefix while predicate holds, then stop
    BZ_LAZY_SKIPWHILE, // §5 Slicing: drop leading run satisfying predicate
    BZ_LAZY_SELECTMANY,// §5 Projection: flatten (T)->IEnumerable<U>
    BZ_LAZY_ZIP,       // §5 Combination: pair `up` and `down` via combine
    // stdlib §5 Set-like lazy operators (added milestone):
    BZ_LAZY_UNION,     // §5 Set-like: unique elements from `up` ∪ `down`
    BZ_LAZY_INTERSECT, // §5 Set-like: elements from `up` that are in `down`
    BZ_LAZY_EXCEPT,    // §5 Set-like: elements from `up` not in `down`
    // stdlib §5 Ordering secondary key:
    BZ_LAZY_THENBY,    // §5 Ordering: composite (primary, secondary) sort
    // stdlib §5 Lazy Reverse:
    BZ_LAZY_REVERSE,   // §5 Ordering: materialize then yield backwards
    // per §4.6/§4.7 + §5 fix #450:
    BZ_LAZY_LLIST,     // source = bz_llist_t*, walk nodes head-to-tail
    // issue #775 / §16.3: a `Range<T>` source — a counted sequence from
    // idx(start)→n(end) by up_esz(step), inclusive/exclusive per phase bit0.
    BZ_LAZY_RANGE,
    // F5 #4694 (stdlib §5 "`GroupBy` semantics", spec §29.11, v0.360): a
    // STORED `GroupBy(key)` — deferred until its first MoveNext, which drains
    // `up` into the groups array (bz_groupby_to_array) and then iterates it like
    // ARRAY. See bz_lazy_groupby below for the field use and the shell's owner.
    BZ_LAZY_GROUPBY,
};

struct bz_lazy_t {
    void*   vtable;     // shared bz_lazy_vtable
    int32_t kind;
    int64_t esz;        // element size in bytes (output size for SELECT)
    // Source: either an upstream lazy enumerator (`up`) or an array (`arr`).
    bz_lazy_t* up;      // upstream enumerator (null for ARRAY)
    bz_lazy_t* down;    // second source (CONCAT/ZIP/UNION/INTERSECT/EXCEPT)
    void*   arr;        // bz_array_t* (ARRAY kind)
    int64_t idx;        // ARRAY: current index; TAKE/SKIP: count consumed
    int64_t n;          // TAKE/SKIP threshold
    // Closure + trampoline (WHERE/SELECT/ORDERBY).
    void*   closure;
    bz_pred_fn pred;
    bz_sel_fn  sel;
    bz_eq_fn   eqfn;    // DISTINCT/UNION/INTERSECT/EXCEPT: element equality
    bz_hash_fn hashfn;  // UNION/INTERSECT/EXCEPT: element hash (membership dict)
    bz_flatsel_fn flatsel;  // SELECTMANY: element -> inner lazy enumerator
    bz_comb_fn comb;        // ZIP: (a, b) -> out
    int64_t up_esz;     // ZIP: byte stride of the `up`/left element
    int64_t down_esz;   // ZIP: byte stride of the `down`/right element
    // Scratch storage for the current element bytes (Current returns cur).
    void*   cur;        // malloc'd, esz bytes
    // DISTINCT: a dynamic array of seen elements.
    void*   seen;       // bz_array_t* of element bytes (DISTINCT) OR
                        // bz_dict_t* (UNION/INTERSECT/EXCEPT: elements seen so far)
    // ORDERBY/THENBY/REVERSE: materialized + sorted snapshot, iterated by index.
    // UNION/INTERSECT/EXCEPT: pre-built dict of `down` elements (membership test).
    void*   sorted;     // bz_array_t* (ORDERBY/THENBY/REVERSE) or bz_dict_t*
    int32_t skipped;    // SKIP/SKIPWHILE: have we already dropped the prefix?
    int32_t materialized;
    int32_t phase;      // CONCAT: 0 = draining `up`, 1 = draining `down`
                        // UNION: 0 = draining `up` (unique), 1 = from `other_keys`
    int32_t stopped;    // TAKEWHILE: predicate has failed; sequence ended
    bz_lazy_t* inner;   // SELECTMANY: current inner enumerator (null = none)
    // #422 / §28.9 / §28.3: when the operator's closure was produced INLINE (a
    // lambda literal — a +1 transient this enumerator owns), codegen sets
    // own_closure := 1 so bz_lazy_dispose releases it; a closure arriving via a
    // variable/field is a BORROW (own_closure stays 0 from calloc) and is never
    // freed here. Mirrors the GetOrAdd factoryIsInlineLambda guard.
    int32_t own_closure;
    // THENBY: the key closure this node introduced, and whether it owns it.
    void*      closure2;   // this ThenBy's key closure
    int32_t    own_closure2; // its ownership (same convention as own_closure)
    // ORDERBY/THENBY (#8384): the sort keys, most significant first. An
    // ORDERBY node has one; a THENBY node has its upstream's levels followed
    // by its own. malloc'd, freed at dispose; the closures inside are borrows
    // (each is owned by the node that introduced it, which this node keeps
    // alive through `up`).
    bz_order_level_t* levels;
    int32_t           nlevels;
    // UNION phase-1 iteration: pointer to the `down`-side key array snapshot.
    // Built from the `sorted` (other_dict) when `up` is exhausted.
    void**  other_keys;   // malloc'd array of element pointers for UNION phase 1
    int64_t other_n;      // count of other_keys
    // issue #995 / stdlib §5: ARRAY-kind ownership. A normal `bz_lazy_from_array`
    // BORROWS its array (the array is owned by the Array<T> local and freed
    // elsewhere — own_arr == 0). When the array is a FRESH temporary the lazy
    // source owns — e.g. materialized from a vtable-backed IEnumerable<T> via
    // bz_lazy_from_owned_array — own_arr == 1, so bz_lazy_dispose frees it (with a
    // null disposer: the snapshot borrows its elements, it owns no element). This
    // makes the materialize-then-enumerate bridge leak-free for both the terminal
    // (bz_lazy_to_array) and the operator-chain (Where/Select/…) consumers.
    int32_t own_arr;
    // stdlib §5 (#1914): when the owned ARRAY (own_arr == 1) is a fresh
    // `Array<IGrouping>` from bz_groupby_to_array, its SLOTS are bz_grouping_t*
    // pointers this lazy source also owns — bz_lazy_dispose must free each
    // grouping (bz_groupby_free_groups) BEFORE freeing the outer array. Set only
    // by bz_lazy_from_owned_grouping_array (the bare for-in GroupBy path); 0 (the
    // borrowing bz_lazy_from_array / element-borrowing bz_lazy_from_owned_array
    // paths) leaves the slots untouched. Disjoint from own_closure/seen/sorted.
    int32_t arr_is_groupings;
    // #2544 (stdlib §4.8/§4.12; spec §29.1, v0.236): when the owned ARRAY
    // (own_arr == 1) is a FRESH materialisation of a string-keyed
    // Dictionary<string,V> from the Calls3 LINQ source path
    // (lowerToLazyLinqSource Dictionary case), each slot is a {bz_string*, V}
    // STRUCT whose Key field is a +1 rebuilt string (initStringRc -> rc=1).
    // bz_lazy_dispose must walk the array and bz_string_release each Key at
    // struct offset 0 BEFORE bz_array_free. Set only by
    // bz_lazy_from_owned_str_dict_array; 0 (the plain bz_lazy_from_array /
    // bz_lazy_from_owned_array / bz_lazy_from_owned_grouping_array paths)
    // leaves the slots untouched. Disjoint from arr_is_groupings.
    int32_t arr_str_keys;
    // #6380 (§28.3 *unbound owned temporaries*, §28.9, stdlib §4.4–§4.11 /
    // §4.17–§4.18, v0.338): the SOURCE this lazy wraps when that source is an
    // UNBOUND fresh `owned` collection temporary — an `owned`-returning producer
    // (or a fresh materializer call) used directly as a LINQ receiver, which no
    // name, field or parameter owns and which therefore nothing else will free.
    // `own_src_kind` is 0 (no owned source), 1 `bz_array_t*`, 2 `bz_llist_t*`,
    // 3 `bz_dict_t*` — the SAME three-way backing classification
    // freeUnboundOwnedBorrowingArrayTemp dispatches on, so one unwritten
    // temporary is reclaimed by exactly one runtime free no matter which LINQ
    // consumer drains the pipeline. DISJOINT from `own_arr` (the SNAPSHOT this
    // source built and owns, freed with a null element disposer above); a
    // `bz_lazy_t` may hold both — a Dictionary receiver owns both its own table
    // and the entry array materialized from it. Set only by bz_lazy_own_source,
    // which codegen calls under the unbound-temporary gate — or, kind 4 (fix
    // #9376), this source's reference on a Dictionary's `Keys` view
    // (bz_dict_keys_view_t, released by bz_dict_keys_view_release).
    int32_t own_src_kind;
    void*   owned_src;
    // fix-forward #9376 (stdlib §4.9, spec §28.9, v0.360): the `Keys` views
    // of the sub-enumerators this node disposed BEFORE its own dispose (a
    // SELECTMANY's exhausted inner enumerators; a UNION/INTERSECT/EXCEPT's
    // `down`, drained at construction), one reference each, released by
    // bz_lazy_release_parts. Those nodes keep borrowed copies of the
    // sub-enumerator's slots (the `other` dict, Union's `other_keys`), and
    // so does any materialising consumer downstream (an OrderBy buffer, a
    // GroupBy grouping), so the view must outlive the sub-enumerator: if its
    // table dies first, the view is orphaned and its strings are kept.
    // Null until the first such disposal (see bz_lazy_dispose_keeping_views).
    std::vector<void*>* held_views;
    // fix #9781 (stdlib §5 `IOrderedEnumerable<T>`, v0.360): ORDERBY/THENBY
    // only. When `want_ranks` is set (bz_lazy_to_array_ordered), the sort also
    // records each sorted element's tie-group under all of its keys into
    // `out_ranks` (`out_nranks` entries), which the drain hands to the
    // snapshot array; whatever is not handed over is freed at dispose.
    int32_t  want_ranks;
    int64_t* out_ranks;
    int64_t  out_nranks;
    // fix #7170 / #7215 (§28.3 *Calls mint* clause 7, *Bare-type-parameter
    // returns* callee-side clause 1, K1.6, stdlib §5, §28.9, v0.361): a
    // SELECT/ZIP whose callback produces a runtime-managed `string`. Every
    // value the callback writes into `cur` is a +1 reference (a lambda body
    // normalizes its string return to +1), and stdlib §5 attaches no
    // ownership to it at a runtime-managed substitution — so reclaiming it is
    // the runtime's job (§28.9). `own_results` is set by bz_lazy_own_results;
    // each produced string is recorded in `results` and released ONCE when
    // the node is disposed, however much of the sequence was consumed. The
    // values must outlive every element copy a downstream node or a drain
    // holds, and those all die with the pipeline (a drained snapshot takes
    // its own references first: bz_lazy_coown_pooled_strings).
    // `str_results` is the "the elements this node YIELDS are pooled
    // strings" fact a drain reads: set on the pooled node, inherited by the
    // element-preserving operators above it.
    int32_t  own_results;
    int32_t  str_results;
    std::vector<void*>* results;
    // fix #7215 / narrow #6626: a GROUPBY node whose key is `string`
    // (bz_lazy_groupby_str_keys): its groupings own their keys.
    int32_t  str_keys;
    // fix #8309: `src_strs`: the source collection this node owns holds a
    // reference to each of its strings (bz_lazy_source_strings). `own_strs`:
    // the drain takes its own reference to every string it keeps, so this
    // node gives its source's references back (bz_lazy_drain_owns_strings).
    // `held_srcs`: sources of disposed sub-enumerators, as `held_views`.
    int32_t  src_strs;
    int32_t  own_strs;
    std::vector<bz_lazy_t*>* held_srcs;
};

// Advance the upstream enumerator and return a pointer to its current element,
// or null when exhausted.
static const void* bz_lazy_up_next(bz_lazy_t* up) {
    typedef int32_t (*mn_t)(void*);
    typedef void*   (*cur_t)(void*);
    void** vt = (void**)up->vtable;
    if (!((mn_t)vt[2])(up)) return nullptr;
    return ((cur_t)vt[3])(up);
}

extern "C" void bz_closure_release(void* c);  // defined below; released on dispose
extern "C" void bz_groupby_free_groups(void* groups_arr);  // defined below (#1914)
static void bz_lazy_release_str_dict_keys(void* arr, int64_t esz);  // #2544, defined below

static int32_t bz_lazy_movenext(bz_lazy_t* e);
static void*   bz_lazy_current(bz_lazy_t* e) { return e->cur; }
static void    bz_lazy_dispose(bz_lazy_t* e);
// fix #8309: what the free of this node's own source does with its elements.
static void (*bz_lazy_source_disposer(const bz_lazy_t* e))(void*) {
    return e->src_strs && e->own_strs ? bz_string_release : nullptr;
}
// Release everything a lazy node holds EXCEPT the node struct itself.
// bz_lazy_dispose frees the struct after it; a stored GroupBy node (F5 #4694)
// defers that free to its binding's scope-end owner (bz_lazy_groupby_owner).
static void    bz_lazy_release_parts(bz_lazy_t* e) {
    if (!e) return;
    if (e->up) bz_lazy_dispose(e->up);
    if (e->down) bz_lazy_dispose(e->down);   // CONCAT/ZIP second source
    // LLIST uses `inner` as a bz_llist_node_t* borrow (not an owned enumerator).
    if (e->inner && e->kind != BZ_LAZY_LLIST) bz_lazy_dispose(e->inner);  // SELECTMANY
    if (e->cur) free(e->cur);
    // DISTINCT uses `seen` as a bz_array_t*; UNION/INTERSECT/EXCEPT use it as a
    // bz_dict_t* (membership dict). Both are heap-allocated and must be freed.
    if (e->seen) {
        if (e->kind == BZ_LAZY_UNION || e->kind == BZ_LAZY_INTERSECT ||
            e->kind == BZ_LAZY_EXCEPT)
            bz_dict_free(e->seen, nullptr);  // seen dict
        else
            bz_array_free(e->seen, nullptr);
    }
    // `sorted` is bz_array_t* for ORDERBY/THENBY/REVERSE/SET, bz_dict_t* for
    // UNION/INTERSECT/EXCEPT (the `other` membership dict).
    if (e->sorted) {
        if (e->kind == BZ_LAZY_UNION || e->kind == BZ_LAZY_INTERSECT ||
            e->kind == BZ_LAZY_EXCEPT)
            bz_dict_free(e->sorted, nullptr);  // other dict
        else
            bz_array_free(e->sorted, nullptr);
    }
    // UNION phase-1 other_keys snapshot (if built).
    if (e->other_keys) {
        for (int64_t i = 0; i < e->other_n; i++) free(e->other_keys[i]);
        free(e->other_keys);
    }
    // issue #995 / stdlib §5: free a fresh temporary ARRAY this lazy source OWNS
    // (own_arr set by bz_lazy_from_owned_array — e.g. a snapshot materialized from
    // a vtable-backed IEnumerable<T>). A borrowed array (own_arr == 0, the normal
    // bz_lazy_from_array path) is left untouched. The snapshot owns no elements, so
    // the disposer is null (no element disposal) — sound, no double-free.
    // #1914: when the owned array is a fresh Array<IGrouping> (arr_is_groupings),
    // this lazy source also owns each grouping — free them (element array + key
    // data + group object) BEFORE the outer array. bz_groupby_free_groups runs
    // exactly once (dispose is once per enumerator), so no double-free.
    // #2544: when the owned array is a fresh Dictionary<string,V> materialisation
    // (arr_str_keys), each slot is a {bz_string*, V} struct and the Key at offset
    // 0 is a +1 rebuilt string — walk the array and bz_string_release each Key
    // BEFORE bz_array_free. bz_string_release is null-safe; the array element
    // disposer is null because the {K, V} struct layout is fixed (not pointer-elem).
    if (e->own_arr && e->arr) {
        if (e->arr_is_groupings) bz_groupby_free_groups(e->arr);
        if (e->arr_str_keys) bz_lazy_release_str_dict_keys(e->arr, e->esz);
        // A node with a source of its own besides has only a copy here.
        bz_array_free(e->arr, e->own_src_kind ? nullptr
                                              : bz_lazy_source_disposer(e));
    }
    // #6380 (§28.3 K8, §28.9): reclaim the UNBOUND fresh `owned` collection
    // temporary this source WRAPS, if codegen marked it owned
    // (bz_lazy_own_source). Nothing else holds that value — it was produced by a
    // call and consumed directly as a receiver — so leaving it to dispose is the
    // only place it can be freed. Disposal runs exactly once per enumerator
    // (every consumer drains then disposes: bz_lazy_to_array / bz_lazy_to_dict /
    // the for-loop), so this is a single release, never a double free.
    //
    // NULL element disposer, and that is the SAFE direction rather than a
    // shortcut: this source's ELEMENTS are borrows (every family named here is a
    // borrowing collection, stdlib §3/§5 — the producer owns its elements, not
    // this receiver), so releasing them here would be a use-after-free for any
    // result that aliased a slot. The cost is that an `Array<string>` source
    // leaves its per-element co-owned +1 unreleased — a bounded per-element leak
    // on a shape that leaked the whole array before this path existed.
    // fix #8309: the strings are released when the drain that ends here took
    // its own references (bz_lazy_source_disposer).
    //
    // Free AFTER the `own_arr` snapshot above: a Dictionary receiver owns both
    // its own table and the entry array materialized from it, and the entry
    // array's slots are COPIES of the table's key/value bytes, so releasing the
    // copy first cannot dangle the table (which the runtime free below owns).
    //
    // fix #9376: kind 4 is not a temporary but this source's reference on a
    // table's `Keys` view (bz_dict_keys_view_t); dropping it frees the view
    // only when the table has already let go of it.
    if (e->own_src_kind && e->owned_src) {
        auto* disposer = bz_lazy_source_disposer(e);
        if (e->own_src_kind == 2)      bz_llist_free(e->owned_src, disposer);
        else if (e->own_src_kind == 3) {
            if (disposer) bz_set_string_keys_release(e->owned_src);
            bz_dict_free(e->owned_src, nullptr);
        }
        else if (e->own_src_kind == 4) bz_dict_keys_view_release(e->owned_src);
        else                           bz_array_free(e->owned_src, disposer);
        e->owned_src = nullptr;
        e->own_src_kind = 0;
    }
    // fix-forward #9376: the references bz_lazy_dispose_keeping_views took,
    // dropped AFTER every sub-enumerator above, so the slots this node and its
    // consumers copied stay valid for this node's whole life.
    if (e->held_views) {
        for (void* v : *e->held_views) bz_dict_keys_view_release(v);
        delete e->held_views;
        e->held_views = nullptr;
    }
    if (e->held_srcs) {
        for (bz_lazy_t* src : *e->held_srcs) bz_lazy_dispose(src);
        delete e->held_srcs;
        e->held_srcs = nullptr;
    }
    // #422 / §28.9 / §28.3: release the operator's closure ONLY when it was an
    // inline lambda we own (own_closure set by codegen). The closure BORROWS its
    // captures, so this frees only the cell + env, never a capture — sound, no
    // double-dispose. A borrowed (variable-form) closure has own_closure == 0 and
    // is left untouched. Dispose runs exactly once per enumerator (cascaded from
    // the for-loop / ToArray drain), so this is a single release, no double-free.
    // fix #7170 / #7215 (§28.9, v0.361): the strings this node's callback
    // produced, released once each, after every sub-enumerator above (whose
    // element copies may point at them) is gone.
    if (e->results) {
        for (void* v : *e->results) bz_string_release(v);
        delete e->results;
        e->results = nullptr;
    }
    if (e->own_closure && e->closure) bz_closure_release(e->closure);
    // THENBY secondary closure release (same ownership convention).
    if (e->own_closure2 && e->closure2) bz_closure_release(e->closure2);
    free(e->levels);  // ORDERBY/THENBY sort keys (the closures are borrows)
    free(e->out_ranks);  // fix #9781: an unclaimed recorded order
}

static void bz_lazy_dispose(bz_lazy_t* e) {
    if (!e) return;
    // F5 #4694 (§29.11, v0.360): a stored GroupBy node is disposed by whichever
    // consumer spends it (a for-in's loop-end Dispose, a terminal's drain, a
    // chained operator's cascade, an argument wrapper's Dispose) AND its struct
    // is owned by the binding's scope-end owner. The first disposal releases
    // the parts and marks the node spent (`stopped`); any later one is a no-op;
    // only the owner frees the struct. So every consumer shape discharges the
    // frame exactly once without having to null the binding's slot.
    if (e->kind == BZ_LAZY_GROUPBY && (e->phase & 1)) {
        if (!e->stopped) {
            e->stopped = 1;
            bz_lazy_release_parts(e);
        }
        return;
    }
    bz_lazy_release_parts(e);
    free(e);
}

static void* bz_lazy_vtable[4] = {
    nullptr,
    (void*)bz_lazy_dispose,
    (void*)bz_lazy_movenext,
    (void*)bz_lazy_current,
};

static bz_lazy_t* bz_lazy_new(int32_t kind, int64_t esz) {
    auto* e = (bz_lazy_t*)calloc(1, sizeof(bz_lazy_t));
    bz_lazy_vtable[0] = bz_lazy_vtable;  // self-referential td sentinel
    e->vtable = bz_lazy_vtable;
    e->kind = kind;
    e->esz = esz;
    e->idx = 0;
    // fix #7160 (stdlib §5, v0.343): the element slot is ZEROED, not merely
    // allocated.  A projection whose result type is narrower than the
    // element type the consumer reads (the bare method-reference spelling,
    // where sema still types the result as the source element type) writes
    // only its own width into the slot, and the consumer then reads the
    // remaining bytes — with a plain malloc those bytes are uninitialized
    // heap.  The slot is reused for every element and the producer always
    // writes the same width, so zeroing it once keeps the tail deterministic.
    if (esz > 0) e->cur = calloc(1, (size_t)esz);
    return e;
}

extern "C" void* bz_lazy_from_array(void* arr, int64_t esz) {
    seq_lend((bz_array_t*)arr);  // #9543 lane B: a pipeline reads the slots
    auto* e = bz_lazy_new(BZ_LAZY_ARRAY, esz);
    e->arr = arr;
    return e;
}

// issue #995 / stdlib §5 / §29.11: wrap a FRESH temporary array as a lazy ARRAY
// source that OWNS the array (own_arr := 1 → bz_lazy_dispose frees it with a null
// disposer, the snapshot owning no element). Used by the vtable-backed
// IEnumerable<T> bridge (materializeVtableIEnumerableToArray): the source object's
// elements are snapshotted into a fresh array by driving the iterator vtable once,
// and that array has no other owner — so it is freed when the lazy pipeline (a
// terminal's bz_lazy_to_array drain, or a Where/Select/… for-in) disposes.
extern "C" void* bz_lazy_from_owned_array(void* arr, int64_t esz) {
    auto* e = bz_lazy_new(BZ_LAZY_ARRAY, esz);
    e->arr = arr;
    e->own_arr = 1;
    return e;
}

// stdlib §5 (#1914): wrap a FRESH `Array<IGrouping>` (bz_array_t* of
// bz_grouping_t* pointers, from bz_groupby_to_array) as a lazy ARRAY source that
// OWNS the array AND every grouping inside it (own_arr := 1, arr_is_groupings :=
// 1 → bz_lazy_dispose runs bz_groupby_free_groups then frees the outer array).
// Used by the bare `for var g in seq.GroupBy(sel)` path: the groups temporary
// has no other owner, the loop consumes each grouping during iteration, and the
// lazy is disposed only after the loop drains — so freeing the groups at dispose
// is exactly-once and never a use-after-free.
extern "C" void* bz_lazy_from_owned_grouping_array(void* arr, int64_t esz) {
    auto* e = bz_lazy_new(BZ_LAZY_ARRAY, esz);
    e->arr = arr;
    e->own_arr = 1;
    e->arr_is_groupings = 1;
    return e;
}

// #2544 (stdlib §4.8/§4.12; spec §29.1, v0.236): walk a fresh Dictionary<string,V>
// materialisation ({bz_string*, V} struct array) and bz_string_release each Key
// at struct offset 0. Used by bz_lazy_dispose when arr_str_keys is set. The Key
// strings were +1 rebuilt by codegen's lowerToLazyLinqSource Dictionary case
// (initStringRc → rc=1) and would otherwise leak — bz_array_free's element
// disposer is `void(*)(void*)` cast on each slot, which is for pointer-element
// arrays only, never reaching the rebuilt string at struct offset 0. The array's
// element stride is `esz` bytes ({bz_string*, V} struct, normally 16 on 64-bit
// with 8-byte align). bz_string_release is null-safe per §8.6.
static void bz_lazy_release_str_dict_keys(void* arr, int64_t esz) {
    if (!arr || esz <= 0) return;
    int64_t n = bz_array_len(arr);
    for (int64_t i = 0; i < n; i++) {
        char* slot = (char*)bz_array_ptr_at(arr, i, esz);
        if (slot) bz_string_release(*(void**)slot);
    }
}

// #2544 (stdlib §4.8/§4.12; spec §29.1, v0.236): wrap a FRESH
// Dictionary<string,V> materialisation (bz_array_t* of {bz_string*, V} structs)
// as a lazy ARRAY source that OWNS the array AND each rebuilt string Key
// (own_arr := 1, arr_str_keys := 1 → bz_lazy_dispose walks the array and
// bz_string_release each Key at offset 0 before bz_array_free). Sibling of
// bz_lazy_from_owned_grouping_array (#1914). Used by the Calls3 LINQ source
// path (lowerToLazyLinqSource Dictionary case) when the dictionary is
// string-keyed. The Values are copied by value into the slot — NOT retrained
// copies — so they need no disposal here; the source dictionary still owns
// its values.
extern "C" void* bz_lazy_from_owned_str_dict_array(void* arr, int64_t esz) {
    auto* e = bz_lazy_new(BZ_LAZY_ARRAY, esz);
    e->arr = arr;
    e->own_arr = 1;
    e->arr_str_keys = 1;
    return e;
}

// A query over a snapshot `arr` of strings that holds one reference on each: the
// strings live as long as the query (§37.8), and an array made from it takes
// references of its own (`bz_lazy_yields_pooled_strings`).
extern "C" void* bz_lazy_from_owned_strings(void* arr) {
    auto* e = (bz_lazy_t*)bz_lazy_from_owned_str_dict_array(arr, sizeof(void*));
    e->str_results = 1;
    return e;
}

// #422 / §28.9 / §28.3: mark a freshly-built lazy enumerator as the OWNER of its
// operator closure, so bz_lazy_dispose releases it (frees the +1 inline-lambda
// cell + env once the pipeline is disposed). Codegen calls this immediately
// after a lazy-operator constructor ONLY when the closure argument is an inline
// lambda literal — never for a borrowed (variable-form) closure. Returns the
// enumerator so the call can be threaded inline at the lowering site. Null-safe.
extern "C" void* bz_lazy_own_closure(void* lazy) {
    if (lazy) ((bz_lazy_t*)lazy)->own_closure = 1;
    return lazy;
}

// fix #7170 / #7215 (§28.3 *Calls mint* clause 7, *Bare-type-parameter
// returns* callee-side clause 1, K1.6, stdlib §5, §28.9, v0.361): mark a
// freshly-built SELECT/ZIP whose callback produces a `string` as the owner of
// every string it produces. Codegen calls this right after bz_lazy_select /
// bz_lazy_zip when the projected element type is `string`: the callback's
// string result is a +1 reference (the closure-call convention), and at a
// runtime-managed substitution stdlib §5 attaches no ownership to it, so the
// node reclaims it at its dispose (bz_lazy_release_parts). Returns the
// enumerator for inline threading. Null-safe.
extern "C" void* bz_lazy_own_results(void* lazy) {
    auto* e = (bz_lazy_t*)lazy;
    if (e && (e->kind == BZ_LAZY_SELECT || e->kind == BZ_LAZY_ZIP) &&
        e->esz >= (int64_t)sizeof(void*)) {
        e->own_results = 1;
        e->str_results = 1;
    }
    return lazy;
}

// fix #7170 / #7215: record the string the callback just wrote into `cur`.
static void bz_lazy_record_result(bz_lazy_t* e) {
    void* v = *(void**)e->cur;
    if (!v) return;  // a null `string?` result holds no reference
    if (!e->results) e->results = new std::vector<void*>();
    e->results->push_back(v);
}

// fix #7170 / #7215: does `e` YIELD strings some node of its chain owns
// (`results`)? True for the owning SELECT/ZIP, and for the operators that
// pass their upstream's elements through unchanged. A drain that copies such
// elements into a snapshot that outlives the pipeline must take its own
// references first (bz_lazy_coown_pooled_strings).
static bool bz_lazy_yields_pooled_strings(const bz_lazy_t* e) {
    for (; e; e = e->up) {
        if (e->str_results) return true;
        switch (e->kind) {
        case BZ_LAZY_WHERE: case BZ_LAZY_TAKE: case BZ_LAZY_SKIP:
        case BZ_LAZY_DISTINCT: case BZ_LAZY_ORDERBY: case BZ_LAZY_THENBY:
        case BZ_LAZY_REVERSE: case BZ_LAZY_TAKEWHILE: case BZ_LAZY_SKIPWHILE:
        case BZ_LAZY_UNION: case BZ_LAZY_INTERSECT: case BZ_LAZY_EXCEPT:
            break;
        case BZ_LAZY_CONCAT:
            if (bz_lazy_yields_pooled_strings(e->down)) return true;
            break;
        default:
            return false;  // a projection / source: its own elements
        }
    }
    return false;
}

// fix #7170 / #7215: move every string `child`'s chain owns onto `parent`
// (SELECTMANY: the inner sequence is disposed when it is exhausted, but the
// elements it yielded may still be held by a downstream copy). `parent` then
// releases them at its own dispose.
static void bz_lazy_adopt_results(bz_lazy_t* parent, bz_lazy_t* child) {
    for (bz_lazy_t* c = child; c; c = c->up) {
        if (c->results && !c->results->empty()) {
            if (!parent->results) parent->results = new std::vector<void*>();
            parent->results->insert(parent->results->end(),
                                    c->results->begin(), c->results->end());
            c->results->clear();
        }
        // #11073: and the strings that a copied source of the chain holds
        // (bz_lazy_from_owned_strings): a set operation ends its second source
        // as soon as it has copied the slots.
        if (c->own_arr && c->arr && c->arr_str_keys) {
            if (!parent->results) parent->results = new std::vector<void*>();
            const int64_t n = bz_array_len(c->arr);
            for (int64_t i = 0; i < n; ++i)
                if (char* slot = (char*)bz_array_ptr_at(c->arr, i, c->esz))
                    parent->results->push_back(*(void**)slot);
            c->arr_str_keys = 0;
        }
        if (c->down) bz_lazy_adopt_results(parent, c->down);
        if (c->inner && c->kind == BZ_LAZY_SELECTMANY)
            bz_lazy_adopt_results(parent, c->inner);
    }
}

// fix #8309 (§37.3, §37.8, v0.390): the source `lazy` owns (bz_lazy_own_source,
// bz_lazy_from_owned_array) holds a reference to each of its strings. Most
// terminals hand out an element that only this reference keeps alive, so the
// source's free leaves it; a drain that takes its own gives it back.
extern "C" void* bz_lazy_source_strings(void* lazy) {
    if (lazy) ((bz_lazy_t*)lazy)->src_strs = 1;
    return lazy;
}

// fix #8309: called before a drain that takes its own reference to every string
// it keeps: every source of the pipeline gives its references back.
static void bz_lazy_drain_owns_strings(bz_lazy_t* e) {
    for (; e; e = e->up) {
        e->own_strs = 1;
        if (e->held_srcs)
            for (bz_lazy_t* src : *e->held_srcs) src->own_strs = 1;
        if (e->down) bz_lazy_drain_owns_strings(e->down);
    }
}

// fix #8309: `child` ends before `parent`, and copies of its strings may still
// be in use downstream: its sources move to `parent`, which ends them.
static void bz_lazy_adopt_sources(bz_lazy_t* parent, bz_lazy_t* child) {
    for (bz_lazy_t* c = child; c; c = c->up) {
        if (c->src_strs) {
            bz_lazy_t* src = bz_lazy_new(c->kind, 0);
            src->arr = c->arr;
            src->own_arr = c->own_arr;
            src->owned_src = c->owned_src;
            src->own_src_kind = c->own_src_kind;
            src->src_strs = 1;
            src->own_strs = parent->own_strs;
            c->own_arr = c->own_src_kind = c->src_strs = 0;
            if (!parent->held_srcs)
                parent->held_srcs = new std::vector<bz_lazy_t*>();
            parent->held_srcs->push_back(src);
        }
        if (c->held_srcs) {
            if (!parent->held_srcs)
                parent->held_srcs = new std::vector<bz_lazy_t*>();
            parent->held_srcs->insert(parent->held_srcs->end(),
                                      c->held_srcs->begin(),
                                      c->held_srcs->end());
            c->held_srcs->clear();
        }
        if (c->down) bz_lazy_adopt_sources(parent, c->down);
    }
}

// fix #7170 / #7215 (§28.9, v0.361): a drain of `e` into the snapshot `arr`
// that outlives the pipeline. When `e` yields strings its chain owns, the
// dispose that follows the drain releases them, so the snapshot takes its own
// reference on every element FIRST — the same co-ownership stamp a snapshot of
// `DictionaryEntry<string, V>` takes on its Keys (bz_array_own_str_dict_keys,
// #6550), released by bz_array_free / bz_array_mark_disposed and kept in step
// by every slot mutation. Whatever reference the consumer takes on top (the
// `ToArray` intercept's bz_array_retain_strings) is its own and is given back
// by its own release, so the two never cancel.
static void bz_lazy_coown_pooled_strings(void* arr, const bz_lazy_t* e,
                                         int64_t esz) {
    if (esz == (int64_t)sizeof(void*) && bz_lazy_yields_pooled_strings(e))
        bz_array_own_str_dict_keys(arr, esz);
}

// stdlib §5 Ordering: ThenBy secondary-closure ownership. Mirrors
// bz_lazy_own_closure for the secondary sort key closure stored in closure2.
// Called by codegen immediately after bz_lazy_thenby_key when the secondary key
// argument was an inline lambda literal (own_closure2 := 1 → released at
// bz_lazy_dispose). Returns the enumerator for inline threading. Null-safe.
extern "C" void* bz_lazy_own_closure2(void* lazy) {
    if (lazy) ((bz_lazy_t*)lazy)->own_closure2 = 1;
    return lazy;
}

// #9543 (§28.9, v0.361): every enumerator that stores an
// operator closure holds its own +1 (uniform +1 slots, #9543).
extern "C" void* bz_lazy_own_closure_retain(void* lazy) {
    auto* e = (bz_lazy_t*)lazy;
    if (e && !e->own_closure && e->closure) {
        bz_closure_retain(e->closure);
        e->own_closure = 1;
    }
    return lazy;
}
extern "C" void* bz_lazy_own_closure2_retain(void* lazy) {
    auto* e = (bz_lazy_t*)lazy;
    if (e && !e->own_closure2 && e->closure2) {
        bz_closure_retain(e->closure2);
        e->own_closure2 = 1;
    }
    return lazy;
}

// issue #389 / stdlib §5 / §4.10: a dict-backed Set<T> as a lazy source. Snapshot
// the set's element keys (bz_dict_keys_gen returns malloc'd esz-byte blobs) into
// a fresh owned bz_array_t iterated by index, then free the snapshot pointers.
// The array is stored in `sorted` so bz_lazy_dispose frees it (the set itself is
// not owned by the enumerator). Set elements are value-semantic, so copying the
// raw key bytes into the snapshot array is the correct (and only) representation.
extern "C" void* bz_lazy_from_set(void* set, int64_t esz) {
    auto* e = bz_lazy_new(BZ_LAZY_SET, esz);
    e->sorted = bz_array_alloc(esz, 8);
    void** keys = nullptr; int64_t n = 0;
    bz_dict_keys_gen(set, &keys, &n);
    for (int64_t i = 0; i < n; i++) {
        bz_array_add(e->sorted, keys[i], esz);
        free(keys[i]);
    }
    free(keys);
    return e;
}

// #6380 (§28.3 K8 / §28.9 / stdlib §4.4–§4.11 / §4.17–§4.18, v0.338): mark the
// SOURCE this lazy enumerator wraps as OWNED, so bz_lazy_dispose reclaims it.
// Codegen calls this only for a source no name owns — an `owned`-returning
// producer call, or a fresh materializer call, used DIRECTLY as a LINQ receiver
// (the same population freeUnboundOwnedBorrowingArrayTemp gates on) — so the
// transfer is sound: nothing else holds the value, and the lazy's lifetime is
// exactly the enumeration that still reads it.
//
// `kind` names the source's backing (1 `bz_array_t*`, 2 `bz_llist_t*`,
// 3 `bz_dict_t*`) so dispose can pick the matching runtime free. A second call
// on an already-owned source is a no-op rather than an overwrite: two different
// frees of one temporary is exactly the double free this path must not create.
// Returns `lazy` so the caller can inline it into the wrap expression.
extern "C" void* bz_lazy_own_source(void* lazy, void* src, int32_t kind) {
    auto* e = (bz_lazy_t*)lazy;
    if (!e || !src) return lazy;
    if (kind < 1 || kind > 4) return lazy;  // 4: fix #9376 Keys view ref
    if (e->own_src_kind) return lazy;
    e->owned_src = src;
    e->own_src_kind = kind;
    return lazy;
}

// per §4.6/§4.7 + §5 fix #450: wrap a bz_llist_t* as a lazy source that walks
extern "C" void* bz_lazy_from_llist(void* llist, int64_t esz) {
    llist_lend((bz_llist_t*)llist);  // #9543 lane B: a pipeline reads the slots
    auto* e = bz_lazy_new(BZ_LAZY_LLIST, esz);
    e->arr = llist;     // bz_llist_t*
    e->inner = nullptr; // current node, null = not yet started
    e->materialized = 0;// 0 = not yet advanced to head
    return e;
}

// issue #775 / §16.3: wrap a `Range<T>` value (the codegen { i64 start, i64 end,
// i64 step, i8 flags } struct) as a lazy IEnumerable<T> source so SelectMany and
// the receiver-position LINQ operators (Count/Where/Select/…) can enumerate it.
// `esz` is T's byte width; the i64 working value is truncated to its low esz
// bytes on store (little-endian), matching the for-in counted-loop semantics.
// flags bit0 = IsEndInclusive, bit1 = startOpen, bit2 = endOpen (§16.3 layout).
// Open-ended ranges have no bounded enumeration: the receiver lowering raises
// InvalidOperationException before calling this, and as a safe fallback for any
// other path the enumerator is marked empty (movenext yields nothing).
//
// fix #8637 (§16.3, v0.357): flags bit4 = the element type T is
// UNSIGNED (byte / ushort / uint / ulong). §16.3's `Start: T?` / `End: T?` are
// T values and the enumeration compares them in T's ORDERING, so the source
// has to know T's signedness to read the bounds: the %bz.range slot holds each
// endpoint SIGN-EXTENDED (the struct's uniform convention), so an unsigned T
// above the signed midpoint of its width (`byte 200`, `ulong` above 2^63) is
// stored as a negative i64 and a signed reading of it orders the range wrongly
// (`byte 0..200` read signed is `0 .. -56` — an EMPTY range). The bit is set
// by the range's CONSTRUCTION (the RangeExpr lowering), so every consumer of
// the struct — the range->IEnumerable wrap, the LINQ receiver path and the
// SelectMany trampoline — reads the same signedness.
extern "C" void* bz_lazy_from_range(int64_t start, int64_t end, int64_t step,
                                    int8_t flags, int64_t esz) {
    auto* e = bz_lazy_new(BZ_LAZY_RANGE, esz);
    e->idx = start;       // current working value
    e->n = end;           // end bound
    e->up_esz = step;     // signed stride (§16.4; sign decides direction)
    e->phase = (int32_t)(uint8_t)flags;
    if (((uint8_t)flags & 0x6u) != 0) e->stopped = 1;  // open-ended → empty
    return e;
}

// fix #8637 (§16.3, v0.357): restore the element type T's MATHEMATICAL
// value from a %bz.range endpoint slot. The slot holds the endpoint
// SIGN-EXTENDED (the struct's uniform convention), so the value is truncated to
// T's own width and re-widened by T's signedness: an unsigned `byte 200` is
// 200 (not -56) and an unsigned `ulong` above 2^63 keeps its 64 bits.
static int64_t bz_range_widen(int64_t v, int64_t esz, bool uns) {
    if (esz <= 0 || esz >= 8) return v;   // 64-bit T: the bits ARE the value
    int bits = (int)(esz * 8);
    uint64_t mask = ((uint64_t)1 << bits) - 1;
    uint64_t b = (uint64_t)v & mask;
    if (uns) return (int64_t)b;           // zero-extended
    uint64_t sign = (uint64_t)1 << (bits - 1);
    if (b & sign) b |= ~mask;             // sign-extended
    return (int64_t)b;
}

// fix #8637 (§16.3, v0.357): "Iteration stops silently, raising no
// OverflowException, before the first value that would pass the range's
// endpoint or fall outside T's representable range, whichever comes first."
// This is the runtime mirror of the counted-loop lowering's `emitRangeAdvance`
// (LlvmBackend_Stmts.cpp), so the lazy enumeration and the `for`-loop
// optimization of §16.5 cannot disagree. Without it a range whose advance
// leaves T's range WRAPS (a `long` range stepping past long.MaxValue wrapped
// to a negative value and the enumeration never ended).
static bool bz_range_next_fits(int64_t cur, int64_t step, int64_t esz, bool uns) {
    __int128 base = uns ? (__int128)(uint64_t)cur : (__int128)cur;
    __int128 next = base + (__int128)step;
    if (esz >= 8) {
        if (uns) return next >= 0 && next <= (__int128)UINT64_MAX;
        return next >= (__int128)INT64_MIN && next <= (__int128)INT64_MAX;
    }
    int bits = (int)(esz * 8);
    if (uns) {
        __int128 hi = (((__int128)1) << bits) - 1;
        return next >= 0 && next <= hi;
    }
    __int128 hi = (((__int128)1) << (bits - 1)) - 1;
    __int128 lo = -(((__int128)1) << (bits - 1));
    return next >= lo && next <= hi;
}

// ---------------------------------------------------------------------------
// §5 (#651): GroupBy — bz_grouping_t wraps one group's key + element array.
// bz_groupby_to_array(lazy, val_esz, key_esz, key_fn, closure) materializes
// the source pipeline and groups elements by key, using memcmp for key equality
// (value-type keys of known byte size).  Returns a bz_array_t* of
// bz_grouping_t* pointers (each pointer is one group's heap object).
//
// The key function has the same `bz_sel_fn` signature as Select's selector:
//   void key_fn(void* closure, const void* elem, void* key_out)
// It writes `key_esz` bytes of the computed key into `key_out`.
//
// bz_grouping_count(g): number of elements in group g.
// bz_grouping_key(g, out): copies the key bytes into `out`.
// bz_grouping_elements(g): returns the bz_array_t* for indexed access.
// bz_grouping_free(g): disposes the element array and frees the group object.
// ---------------------------------------------------------------------------
struct bz_grouping_t {
    void*    elements;  // bz_array_t*
    int64_t  key_esz;
    void*    key_data;  // malloc'd key_esz bytes
    // fix #9376 (stdlib §4.9 / §5, spec §28.9, v0.360): the Dictionary `Keys`
    // views (bz_dict_keys_view_t) this grouping's elements were copied out
    // of, one reference each. A grouping's elements are BORROWED copies of the
    // source's slots (no reference taken), and the grouping outlives the
    // source enumerator its drain disposed, so it keeps those views alive
    // itself rather than relying on the enumerator. Null for every other
    // source.
    void**   pins;
    int32_t  npins;
    // fix #7215 / narrow #6626 (stdlib §5, spec §28.9, v0.361): the key is a
    // runtime-managed `string` this grouping holds one reference on — the +1
    // its key selector produced (the closure-call convention). Released by
    // bz_grouping_free.
    int32_t  own_key_str;
};

static bz_grouping_t* bz_grouping_alloc(int64_t val_esz, int64_t key_esz,
                                         const void* key) {
    auto* g = (bz_grouping_t*)calloc(1, sizeof(bz_grouping_t));
    g->elements = bz_array_alloc(val_esz, 4);
    g->key_esz  = key_esz;
    g->key_data = malloc((size_t)key_esz);
    memcpy(g->key_data, key, (size_t)key_esz);
    return g;
}

extern "C" int64_t bz_grouping_count(void* grp) {
    if (!grp) return 0;
    return bz_array_len(((bz_grouping_t*)grp)->elements);
}

// Copy the key bytes into `out` (caller allocates `key_esz` bytes).
extern "C" void bz_grouping_key(void* grp, void* out) {
    if (!grp || !out) return;
    auto* g = (bz_grouping_t*)grp;
    memcpy(out, g->key_data, (size_t)g->key_esz);
}

// Returns the bz_array_t* of elements so the caller can index into it.
extern "C" void* bz_grouping_elements(void* grp) {
    return grp ? ((bz_grouping_t*)grp)->elements : nullptr;
}

extern "C" void bz_grouping_free(void* grp) {
    if (!grp) return;
    auto* g = (bz_grouping_t*)grp;
    bz_array_free(g->elements, nullptr);
    if (g->own_key_str && g->key_data) {  // fix #7215 / narrow #6626
        void* ks = nullptr;
        memcpy(&ks, g->key_data, sizeof(void*));
        if (ks) bz_string_release(ks);
    }
    free(g->key_data);
    for (int32_t i = 0; i < g->npins; ++i)  // fix #9376
        bz_dict_keys_view_release(g->pins[i]);
    free(g->pins);
    free(g);
}

// fix #9376: collect the `Keys` views (bz_lazy_own_source kind 4) an
// enumerator tree reads: through its `up` / `down` sources, a SELECTMANY's
// current inner enumerator, and the views a node kept from the
// sub-enumerators it already disposed (held_views, fix-forward #9376).
static void bz_lazy_collect_keys_views(bz_lazy_t* e,
                                       std::vector<void*>& out) {
    for (; e; e = e->up) {
        if (e->own_src_kind == 4 && e->owned_src) out.push_back(e->owned_src);
        if (e->held_views)
            out.insert(out.end(), e->held_views->begin(), e->held_views->end());
        if (e->down) bz_lazy_collect_keys_views(e->down, out);
        if (e->inner && e->kind == BZ_LAZY_SELECTMANY)
            bz_lazy_collect_keys_views(e->inner, out);
    }
}

// fix-forward #9376 (stdlib §4.9, spec §28.9, v0.360): dispose a
// sub-enumerator `child` that `parent` has finished with while `parent`
// itself stays live, moving every `Keys` view the child read onto `parent`
// (one reference each, released by `parent`'s own dispose). The disposal
// drops the child's reference, but `parent` (and whatever it feeds) may
// still hold borrowed copies of the child's slots: SELECTMANY's consumer
// buffered them (OrderBy, GroupBy, Distinct), and UNION/INTERSECT/EXCEPT
// keep `down`'s elements in their `other` dict. Without this, a table freed
// while those copies are live (`outer.Clear()` inside the `for`) released the
// strings underneath them. A repeat of the newest held view (the same table
// read once per outer element) is not retained twice.
static void bz_lazy_dispose_keeping_views(bz_lazy_t* parent, bz_lazy_t* child) {
    if (!child) return;
    std::vector<void*> views;
    bz_lazy_collect_keys_views(child, views);
    for (void* v : views) {
        if (!parent->held_views) parent->held_views = new std::vector<void*>();
        if (!parent->held_views->empty() && parent->held_views->back() == v)
            continue;
        bz_dict_keys_view_retain(v);
        parent->held_views->push_back(v);
    }
    // fix #7170 / #7215: the inner sequence's produced strings live on in
    // `parent`, like its views.
    if (bz_lazy_yields_pooled_strings(child)) parent->str_results = 1;
    bz_lazy_adopt_results(parent, child);
    if (parent->own_strs) bz_lazy_adopt_sources(parent, child);  // fix #8309
    bz_lazy_dispose(child);
}

// bz_groupby_to_array: materialize a lazy source, group by key, return an
// Array<bz_grouping_t*>.  Caller owns the returned array and each grouping
// inside it; call bz_groupby_free_groups to release all groupings, then
// bz_array_free for the outer array.
static void* bz_groupby_to_array_impl(void* lazy, int64_t val_esz,
                                      int64_t key_esz,
                                      void* closure, void* key_fn_ptr,
                                      void* key_eq_ptr, bool str_keys) {
    typedef void (*key_fn_t)(void*, const void*, void*);
    // #6532 / stdlib §5 GroupBy: keys are compared by the key type's value
    // equality (the same trampoline Distinct uses), not by raw bytes — a string
    // key is a pointer, so memcmp split equal strings with distinct pointers.
    auto  key_eq = (bz_eq_fn)key_eq_ptr;
    auto  key_fn = (key_fn_t)key_fn_ptr;
    auto* e = (bz_lazy_t*)lazy;
    // Outer array holds bz_grouping_t* pointers.
    void* groups = bz_array_alloc(sizeof(void*), 4);
    void* key_buf = malloc((size_t)key_esz);
    // Closure over the groups array to find/create a group by key.
    auto find_or_create = [&](const void* key) -> bz_grouping_t* {
        auto* garr = (bz_array_t*)groups;
        for (int64_t i = 0; i < garr->count; ++i) {
            void** slot = (void**)((char*)garr->data + i * sizeof(void*));
            auto* g = (bz_grouping_t*)(*slot);
            if (key_eq ? key_eq(g->key_data, key) != 0
                       : memcmp(g->key_data, key, (size_t)key_esz) == 0) return g;
        }
        auto* g = bz_grouping_alloc(val_esz, key_esz, key);
        // fix #7215 / narrow #6626: the first key of each group is kept, so the
        // grouping takes over the +1 its selector produced.
        g->own_key_str = str_keys ? 1 : 0;
        bz_array_add(groups, &g, sizeof(void*));
        return g;
    };
    void** vt = (void**)e->vtable;
    typedef int32_t (*mn_t)(void*);
    typedef void*   (*cur_t)(void*);
    while (((mn_t)vt[2])(e)) {
        const void* elem = ((cur_t)vt[3])(e);
        key_fn(closure, elem, key_buf);
        int64_t ngroups = ((bz_array_t*)groups)->count;
        bz_grouping_t* g = find_or_create(key_buf);
        // fix #7215 / narrow #6626 (stdlib §5, spec §28.9, v0.361): a string
        // key equal to an existing group's is not stored, so the +1 the key
        // selector produced for it is given back here.
        if (str_keys && ((bz_array_t*)groups)->count == ngroups) {
            void* ks = nullptr;
            memcpy(&ks, key_buf, sizeof(void*));
            if (ks) bz_string_release(ks);
        }
        bz_array_add(g->elements, elem, val_esz);
    }
    // fix #7170 / #7215 (§28.9, v0.361): the groupings' elements are copies of
    // strings the pipeline's SELECT/ZIP owns, and the dispose below releases
    // them, so each grouping's element array takes its own references first
    // (the co-ownership stamp bz_array_free gives back).
    if (val_esz == (int64_t)sizeof(void*) && bz_lazy_yields_pooled_strings(e)) {
        auto* garr = (bz_array_t*)groups;
        for (int64_t i = 0; i < garr->count; ++i) {
            auto* g = *(bz_grouping_t**)((char*)garr->data + i * sizeof(void*));
            bz_array_own_str_dict_keys(g->elements, val_esz);
        }
    }
    // fix #9376: every grouping pins the Keys views its elements were copied
    // out of. Collected AFTER the drain (fix-forward #9376), so a view read by
    // a SELECTMANY inner enumerator the drain created and disposed (now held
    // on that SELECTMANY node) is pinned too, then the drain's dispose below
    // drops the enumerator's references.
    std::vector<void*> kviews;
    bz_lazy_collect_keys_views(e, kviews);
    if (!kviews.empty()) {
        auto* garr = (bz_array_t*)groups;
        for (int64_t i = 0; i < garr->count; ++i) {
            auto* g = *(bz_grouping_t**)((char*)garr->data + i * sizeof(void*));
            g->pins = (void**)malloc(kviews.size() * sizeof(void*));
            if (!g->pins) bz_alloc_fail("IGrouping view pins");
            for (void* v : kviews) {
                bz_dict_keys_view_retain(v);
                g->pins[g->npins++] = v;
            }
        }
    }
    bz_lazy_dispose(e);
    free(key_buf);
    return groups;
}

extern "C" void* bz_groupby_to_array(void* lazy, int64_t val_esz,
                                      int64_t key_esz,
                                      void* closure, void* key_fn_ptr,
                                      void* key_eq_ptr) {
    return bz_groupby_to_array_impl(lazy, val_esz, key_esz, closure,
                                    key_fn_ptr, key_eq_ptr, false);
}

// fix #7215 / narrow #6626 (stdlib §5, spec §28.9, v0.361): the `string`-key
// form. Codegen calls this when TKey is a non-nullable `string`.
extern "C" void* bz_groupby_to_array_str_keys(void* lazy, int64_t val_esz,
                                               int64_t key_esz,
                                               void* closure, void* key_fn_ptr,
                                               void* key_eq_ptr) {
    return bz_groupby_to_array_impl(lazy, val_esz, key_esz, closure,
                                    key_fn_ptr, key_eq_ptr, true);
}

// Release all groupings inside a groups array (produced by bz_groupby_to_array).
// After this call, the outer array itself must be freed with bz_array_free(...,null).
extern "C" void bz_groupby_free_groups(void* groups_arr) {
    auto* garr = (bz_array_t*)groups_arr;
    if (!garr) return;
    for (int64_t i = 0; i < garr->count; ++i) {
        void** slot = (void**)((char*)garr->data + i * sizeof(void*));
        bz_grouping_free(*slot);
    }
}

// #1930 / stdlib §5 / §28.9: release every grouping inside a groups array EXCEPT
// the one whose pointer equals `keep` — used when a bare `GroupBy(sel)` is drained
// by an element-RETURNING terminal (First/Single/Last/ElementAt/*OrNull/no-seed
// Aggregate) whose result IS one of the grouping pointers. The returned grouping
// (`keep`) must stay live (the caller now holds it — freeing it would dangle the
// result: use-after-free); its SIBLING groups are unreachable and are reclaimed
// here. After this call the outer array spine must be freed with
// bz_array_free(..., null) — the spine holds only the pointers, not the grouping
// objects, so freeing it does not touch the surviving `keep`. `keep` may be null
// (an *OrNull empty result): no grouping matches, so every grouping is freed
// (correct — nothing is returned to keep alive).
extern "C" void bz_groupby_free_groups_except(void* groups_arr, void* keep) {
    auto* garr = (bz_array_t*)groups_arr;
    if (!garr) return;
    for (int64_t i = 0; i < garr->count; ++i) {
        void** slot = (void**)((char*)garr->data + i * sizeof(void*));
        if (*slot != keep) bz_grouping_free(*slot);
    }
}

extern "C" void* bz_lazy_where(void* up, void* closure, void* pred) {
    auto* u = (bz_lazy_t*)up;
    auto* e = bz_lazy_new(BZ_LAZY_WHERE, u->esz);
    e->up = u;
    e->closure = closure;
    e->pred = (bz_pred_fn)pred;
    return e;
}

extern "C" void* bz_lazy_select(void* up, int64_t out_esz,
                                void* closure, void* sel) {
    auto* u = (bz_lazy_t*)up;
    auto* e = bz_lazy_new(BZ_LAZY_SELECT, out_esz);
    e->up = u;
    e->closure = closure;
    e->sel = (bz_sel_fn)sel;
    return e;
}

extern "C" void* bz_lazy_take(void* up, int64_t n) {
    auto* u = (bz_lazy_t*)up;
    auto* e = bz_lazy_new(BZ_LAZY_TAKE, u->esz);
    e->up = u;
    e->n = n;
    return e;
}

extern "C" void* bz_lazy_skip(void* up, int64_t n) {
    auto* u = (bz_lazy_t*)up;
    auto* e = bz_lazy_new(BZ_LAZY_SKIP, u->esz);
    e->up = u;
    e->n = n;
    return e;
}

extern "C" void* bz_lazy_distinct(void* up, void* eqfn) {
    auto* u = (bz_lazy_t*)up;
    auto* e = bz_lazy_new(BZ_LAZY_DISTINCT, u->esz);
    e->up = u;
    e->eqfn = (bz_eq_fn)eqfn;
    e->seen = bz_array_alloc(u->esz, 8);
    return e;
}

// stdlib §5 Ordering (#8384): OrderBy / OrderByDescending. `keysel` writes the
// element's key (`ksz` bytes) into a key slot, `cmp` is the key type's
// `CompareTo` over two key slots and `drop` (nullable) releases one key slot.
// The sort itself runs at the first MoveNext (bz_lazy_ordered_materialize).
extern "C" void* bz_lazy_orderby_key(void* up, void* closure, void* keysel,
                                     int64_t ksz, void* cmp, void* drop,
                                     int32_t descending) {
    auto* u = (bz_lazy_t*)up;
    auto* e = bz_lazy_new(BZ_LAZY_ORDERBY, u->esz);
    e->up = u;
    e->closure = closure;
    e->levels = (bz_order_level_t*)calloc(1, sizeof(bz_order_level_t));
    e->nlevels = 1;
    e->levels[0].closure = closure;
    e->levels[0].keysel = (bz_sel_fn)keysel;
    e->levels[0].ksz = ksz;
    e->levels[0].cmp = (bz_keycmp_fn)cmp;
    e->levels[0].drop = (bz_keydrop_fn)drop;
    e->levels[0].desc = descending;
    return e;
}

// stdlib §5 Combination: Concat yields all of `up`, then all of `down`. Both
// have the same element size (same T). Element bytes are copied through `cur`.
extern "C" void* bz_lazy_concat(void* up, void* down) {
    auto* u = (bz_lazy_t*)up;
    auto* e = bz_lazy_new(BZ_LAZY_CONCAT, u->esz);
    e->up = u;
    e->down = (bz_lazy_t*)down;
    e->phase = 0;
    return e;
}

// stdlib §5 Slicing: TakeWhile yields the prefix while `pred` holds, then ends
// the sequence permanently (later passing elements are NOT yielded).
extern "C" void* bz_lazy_takewhile(void* up, void* closure, void* pred) {
    auto* u = (bz_lazy_t*)up;
    auto* e = bz_lazy_new(BZ_LAZY_TAKEWHILE, u->esz);
    e->up = u;
    e->closure = closure;
    e->pred = (bz_pred_fn)pred;
    return e;
}

// stdlib §5 Slicing: SkipWhile drops the leading run satisfying `pred`, then
// yields the remainder verbatim (including elements that satisfy `pred`).
extern "C" void* bz_lazy_skipwhile(void* up, void* closure, void* pred) {
    auto* u = (bz_lazy_t*)up;
    auto* e = bz_lazy_new(BZ_LAZY_SKIPWHILE, u->esz);
    e->up = u;
    e->closure = closure;
    e->pred = (bz_pred_fn)pred;
    return e;
}

// stdlib §5 Projection: SelectMany flattens. `out_esz` is the inner element U's
// byte size. The selector trampoline returns a fresh inner lazy enumerator per
// upstream element; the runtime drains each before pulling the next upstream.
extern "C" void* bz_lazy_selectmany(void* up, int64_t out_esz,
                                    void* closure, void* sel) {
    auto* u = (bz_lazy_t*)up;
    auto* e = bz_lazy_new(BZ_LAZY_SELECTMANY, out_esz);
    e->up = u;
    e->closure = closure;
    e->flatsel = (bz_flatsel_fn)sel;
    e->inner = nullptr;
    return e;
}

// stdlib §5 Combination: Zip pairs `up` (left) and `down` (right) positionally,
// applying `comb` to produce one `out_esz`-byte output per pair. Ends when
// either source is exhausted (result length = min of the two).
extern "C" void* bz_lazy_zip(void* up, void* down, int64_t out_esz,
                             void* closure, void* comb) {
    auto* u = (bz_lazy_t*)up;
    auto* d = (bz_lazy_t*)down;
    auto* e = bz_lazy_new(BZ_LAZY_ZIP, out_esz);
    e->up = u;
    e->down = d;
    e->closure = closure;
    e->comb = (bz_comb_fn)comb;
    e->up_esz = u->esz;
    e->down_esz = d->esz;
    return e;
}

// stdlib §5 Set-like (lazy): Union/Intersect/Except with deduplication.
// `down` is the `other` IEnumerable<T> lazy source, pre-built by the caller.
// `hashfn` and `eqfn` are element-wise hash/equality trampolines (matching the
// generic-dict contract). At construction time, `down` is drained into `sorted`
// (the `other` membership dict) and disposed; `seen` is the dedup dict for `up`.
//
// Union:     yield unique elements from `up`, then elements from `down` not yet
//            seen. Phase 0 = draining `up` (insert into seen, yield if new).
//            Phase 1 = iterate other_keys snapshot and yield those not in seen.
// Intersect: yield unique elements from `up` that appear in the `other` dict.
// Except:    yield unique elements from `up` that do NOT appear in the `other` dict.
//
// Each needs a unique `seen` dict to prevent repeats on the self side. `sorted`
// holds the pre-built `other` dict (Intersect/Except) or the full other-dict
// (Union phase 1). `other_keys` / `other_n` are used by Union phase-1 iteration.
static void bz_lazy_setop_build_other(bz_lazy_t* e, bz_lazy_t* down) {
    // Materialize `down` into the `other` membership dict (`sorted`).
    e->sorted = bz_dict_alloc_generic(e->esz,
        (uint64_t(*)(const void*))e->hashfn,
        (bool(*)(const void*, const void*))e->eqfn);
    // Drain `down` into the other dict.
    const void* p;
    while ((p = bz_lazy_up_next(down)) != nullptr)
        bz_dict_set_gen(e->sorted, p, (void*)1);
    // fix-forward #9376: the `other` dict keeps `down`'s slots; keep its views.
    bz_lazy_adopt_sources(e, down);  // fix #8309: and its string sources
    bz_lazy_dispose_keeping_views(e, down);
    // Build the `seen` dedup dict (same hash/eq).
    e->seen = bz_dict_alloc_generic(e->esz,
        (uint64_t(*)(const void*))e->hashfn,
        (bool(*)(const void*, const void*))e->eqfn);
}

extern "C" void* bz_lazy_union(void* up, void* down, void* hashfn, void* eqfn) {
    auto* u = (bz_lazy_t*)up;
    auto* e = bz_lazy_new(BZ_LAZY_UNION, u->esz);
    e->up = u;
    e->hashfn = (bz_hash_fn)hashfn;
    e->eqfn   = (bz_eq_fn)eqfn;
    bz_lazy_setop_build_other(e, (bz_lazy_t*)down);
    e->phase = 0;
    return e;
}

extern "C" void* bz_lazy_intersect(void* up, void* down, void* hashfn, void* eqfn) {
    auto* u = (bz_lazy_t*)up;
    auto* e = bz_lazy_new(BZ_LAZY_INTERSECT, u->esz);
    e->up = u;
    e->hashfn = (bz_hash_fn)hashfn;
    e->eqfn   = (bz_eq_fn)eqfn;
    bz_lazy_setop_build_other(e, (bz_lazy_t*)down);
    return e;
}

extern "C" void* bz_lazy_except(void* up, void* down, void* hashfn, void* eqfn) {
    auto* u = (bz_lazy_t*)up;
    auto* e = bz_lazy_new(BZ_LAZY_EXCEPT, u->esz);
    e->up = u;
    e->hashfn = (bz_hash_fn)hashfn;
    e->eqfn   = (bz_eq_fn)eqfn;
    bz_lazy_setop_build_other(e, (bz_lazy_t*)down);
    return e;
}

// stdlib §5 Ordering: ThenBy / ThenByDescending — one more sort key on an
// ordered sequence. The node's keys are its upstream's (the OrderBy's, and
// every earlier ThenBy's) followed by its own, so a chain of any length ranks
// by ALL of its keys in the order they were written (#8384: the previous
// two-slot form kept only the first and the last key of a three-key chain).
// An upstream that is not an ordered node contributes no key.
// fix #9781: the recorded-order level's CompareTo — tie-groups are int64.
static int32_t bz_order_rank_cmp(const void* a, const void* b) {
    int64_t x, y;
    memcpy(&x, a, sizeof x);
    memcpy(&y, b, sizeof y);
    return x < y ? -1 : (x > y ? 1 : 0);
}

extern "C" void* bz_lazy_thenby_key(void* up, void* closure2, void* keysel2,
                                    int64_t ksz2, void* cmp2, void* drop2,
                                    int32_t descending2) {
    auto* u = (bz_lazy_t*)up;
    auto* e = bz_lazy_new(BZ_LAZY_THENBY, u->esz);
    e->up = u;
    e->closure2 = closure2;
    int32_t un = (u->kind == BZ_LAZY_ORDERBY || u->kind == BZ_LAZY_THENBY)
                     ? u->nlevels : 0;
    // fix #9781 (stdlib §5 `IOrderedEnumerable<T>` / `ThenBy`, v0.360): an
    // upstream that is the SNAPSHOT of a named `IOrderedEnumerable<T>` (an
    // ARRAY source whose array recorded its query's order) contributes that
    // order as its one key, so this key only breaks the query's ties.
    const bz_array_t* ua =
        (u->kind == BZ_LAZY_ARRAY) ? (const bz_array_t*)u->arr : nullptr;
    const bool ranked = ua && ua->order_ranks && ua->order_nranks == ua->count;
    if (ranked) un = 1;
    e->levels = (bz_order_level_t*)calloc((size_t)un + 1,
                                          sizeof(bz_order_level_t));
    if (ranked) {
        bz_order_level_t* r = &e->levels[0];
        r->rank = ua->order_ranks;
        r->nrank = ua->order_nranks;
        r->ksz = (int64_t)sizeof(int64_t);
        r->cmp = bz_order_rank_cmp;
    } else if (un > 0)
        memcpy(e->levels, u->levels, (size_t)un * sizeof(bz_order_level_t));
    e->nlevels = un + 1;
    bz_order_level_t* lv = &e->levels[un];
    lv->closure = closure2;
    lv->keysel = (bz_sel_fn)keysel2;
    lv->ksz = ksz2;
    lv->cmp = (bz_keycmp_fn)cmp2;
    lv->drop = (bz_keydrop_fn)drop2;
    lv->desc = descending2;
    return e;
}

// stdlib §5 Ordering: Reverse — materialize the upstream sequence, then yield
// elements backwards. Per §5: "Reverse(): IEnumerable<T>".
extern "C" void* bz_lazy_reverse(void* up) {
    auto* u = (bz_lazy_t*)up;
    auto* e = bz_lazy_new(BZ_LAZY_REVERSE, u->esz);
    e->up = u;
    return e;
}

// stdlib §5 Ordering (#8384): rank two elements (by index) of an ordered
// sequence over ALL of its keys, most significant first. `keys[l]` is level
// l's key buffer (one `ksz`-byte slot per element). A descending level
// reverses the SIGN of its `CompareTo`, never the tie rule, so equal keys
// stay in source order in both directions (stdlib §4.4 *Sorting contract*
// (1)). Once an exception is pending (a key's `CompareTo` raised) no further
// user code is called: every later pair ranks equal, the sort runs to its end
// as an ordinary permutation, and the caller sees the exception.
static int bz_lazy_order_compare(const bz_lazy_t* e, char* const* keys,
                                 int64_t a, int64_t b) {
    for (int32_t l = 0; l < e->nlevels; ++l) {
        if (bz_exc) return 0;
        const bz_order_level_t* lv = &e->levels[l];
        int32_t c = lv->cmp(keys[l] + a * lv->ksz, keys[l] + b * lv->ksz);
        if (c == 0) continue;
        int sign = c < 0 ? -1 : 1;
        return lv->desc ? -sign : sign;
    }
    return 0;
}

// ORDERBY / THENBY: drain the source into a snapshot, evaluate every key ONCE
// per element, then stable-sort the snapshot by the keys' own `CompareTo`
// (stdlib §5: `where TKey: IComparable<TKey>`; stdlib §4.4 *Sorting
// contract* (1): the four ordering operators are stable).
//
// The sort is a bottom-up merge over an index permutation: bounded by
// construction, so an inconsistent `CompareTo` yields "an unspecified
// permutation of the original elements — memory-safe, no element lost or
// duplicated" (*Sorting contract* (2)), which an unguarded insertion would
// not.
static void bz_lazy_ordered_materialize(bz_lazy_t* e) {
    // A ThenBy chain sorts ONCE, from the sequence its OrderBy was given: a
    // stable sort of that sequence by (k1, …, kn) is the order the chain
    // denotes, so the chain's own upstream nodes — every earlier ThenBy and
    // the OrderBy that started it, whose keys this node's `levels` already
    // carry — need not each sort (and each key function runs once per
    // element, not once per node). The walk stops AT that OrderBy's input:
    // an ordered sequence feeding a fresh `OrderBy` (`xs.OrderBy(a).OrderBy(b)`)
    // is an ordinary source whose order the new sort's ties must keep (stdlib
    // §4.4 *Sorting contract* (1)), so an OrderBy node always drains its own
    // upstream. An upstream that has already been enumerated is drained as it
    // stands.
    bz_lazy_t* src = e->up;
    if (e->kind == BZ_LAZY_THENBY) {
        while (src && (src->kind == BZ_LAZY_ORDERBY || src->kind == BZ_LAZY_THENBY) &&
               src->levels && !src->materialized && src->up) {
            const bool chainHead = src->kind == BZ_LAZY_ORDERBY;
            src = src->up;
            if (chainHead) break;
        }
    }
    e->sorted = bz_array_alloc(e->esz, 8);
    const void* p;
    while ((p = bz_lazy_up_next(src)) != nullptr)
        bz_array_add(e->sorted, p, e->esz);
    auto* arr = (bz_array_t*)e->sorted;
    int64_t cnt = arr->count;
    e->idx = 0;
    e->materialized = 1;
    if (cnt < 2 || e->nlevels <= 0 || bz_exc) return;

    // Evaluate the keys. A key function that raises leaves its slot zeroed
    // (never a half-written reference for `drop` to release) and ends the
    // evaluation; the elements then stay in source order.
    char** keys = (char**)calloc((size_t)e->nlevels, sizeof(char*));
    bool ok = true;
    for (int32_t l = 0; l < e->nlevels && ok; ++l) {
        const bz_order_level_t* lv = &e->levels[l];
        size_t ksz = (size_t)lv->ksz;
        keys[l] = (char*)calloc((size_t)cnt, ksz ? ksz : 1);
        for (int64_t i = 0; i < cnt; ++i) {
            char* slot = keys[l] + i * lv->ksz;
            if (lv->rank) {
                // fix #9781: a recorded-order level reads the source's
                // tie-group at this POSITION (`src` is the snapshot whose
                // order it records); no user code runs.
                int64_t r = i < lv->nrank ? lv->rank[i] : INT64_MAX;
                memcpy(slot, &r, sizeof r);
                continue;
            }
            lv->keysel(lv->closure, (char*)arr->data + i * e->esz, slot);
            if (bz_exc) {
                memset(slot, 0, ksz);
                ok = false;
                break;
            }
        }
    }

    if (ok) {
        auto* idx = (int64_t*)malloc((size_t)cnt * sizeof(int64_t));
        auto* tmp = (int64_t*)malloc((size_t)cnt * sizeof(int64_t));
        for (int64_t i = 0; i < cnt; ++i) idx[i] = i;
        for (int64_t w = 1; w < cnt; w *= 2) {
            for (int64_t lo = 0; lo < cnt; lo += 2 * w) {
                int64_t mid = lo + w < cnt ? lo + w : cnt;
                int64_t hi = lo + 2 * w < cnt ? lo + 2 * w : cnt;
                int64_t i = lo, j = mid, k = lo;
                // Take the RIGHT run's head only when it ranks strictly
                // before the left's: equal keys keep their source order.
                while (i < mid && j < hi)
                    tmp[k++] = bz_lazy_order_compare(e, keys, idx[j], idx[i]) < 0
                                   ? idx[j++] : idx[i++];
                while (i < mid) tmp[k++] = idx[i++];
                while (j < hi) tmp[k++] = idx[j++];
            }
            memcpy(idx, tmp, (size_t)cnt * sizeof(int64_t));
        }
        // Apply the permutation to the snapshot.
        char* out = (char*)malloc((size_t)cnt * (size_t)e->esz);
        for (int64_t i = 0; i < cnt; ++i)
            memcpy(out + i * e->esz, (char*)arr->data + idx[i] * e->esz,
                   (size_t)e->esz);
        memcpy(arr->data, out, (size_t)cnt * (size_t)e->esz);
        free(out);
        // fix #9781: record the order for a drain into a named
        // `IOrderedEnumerable<T>` — sorted element i's tie-group under ALL of
        // this node's keys (a new group starts wherever two neighbours are not
        // equal under them), so a later `ThenBy` over the snapshot can break
        // exactly these ties and no others.
        if (e->want_ranks && !bz_exc) {
            free(e->out_ranks);
            e->out_ranks = (int64_t*)malloc((size_t)cnt * sizeof(int64_t));
            e->out_nranks = cnt;
            e->out_ranks[0] = 0;
            for (int64_t i = 1; i < cnt; ++i)
                e->out_ranks[i] = e->out_ranks[i - 1] +
                    (bz_lazy_order_compare(e, keys, idx[i - 1], idx[i]) != 0
                         ? 1 : 0);
        }
        free(tmp);
        free(idx);
    }

    // The keys are the sort's own: release what each slot holds, then the
    // buffers. A zeroed slot (never evaluated) releases nothing.
    for (int32_t l = 0; l < e->nlevels; ++l) {
        const bz_order_level_t* lv = &e->levels[l];
        if (keys[l] && lv->drop)
            for (int64_t i = 0; i < cnt; ++i) lv->drop(keys[l] + i * lv->ksz);
        free(keys[l]);
    }
    free(keys);
}

// §16.3 (v0.183, #1586): the runtime-side mirror of codegen's
// emitCharRangeStep (LlvmBackend_Stmts.cpp) — used by BZ_LAZY_RANGE below
// when the enumerator was flagged char-stepping (phase bit3, set by
// lowerToLazyEnumerator / buildSelectManyTrampoline's rangeInner path). See
// emitCharRangeStep's comment for the dense-index-bijection derivation;
// `cur` is assumed already a valid (non-surrogate) char code point.
// ---------------------------------------------------------------------------
// F5 #4694 (stdlib §5 "`GroupBy` semantics (single-consumption scoping)", spec
// §29.11, v0.360): a STORED `GroupBy(key)` result.
//
//   stdlib §5: "`GroupBy` is lazy until first enumeration. At that point it
//   materializes the entire source ... before yielding any group."
//
// The node keeps the source enumerator (`up`) and the key selector (`closure` +
// `sel` trampoline, `eqfn` key equality; `up_esz` = element size, `down_esz` =
// key size) until its first MoveNext, which runs bz_groupby_to_array — the same
// grouping the unstored `GroupBy` uses, so group order (first occurrence of the
// key) and element order (source order) are the same — and then yields the
// bz_grouping_t* pointers in order. Each group is a fully materialized array, so
// it is re-enumerable and stays valid after the outer sequence advances.
//
// Ownership:
//   * `own_closure` — the key closure was an inline +1 lambda, released with the
//     node (bz_lazy_release_parts).
//   * `arr_is_groupings` — the node owns the groupings it built and frees them
//     at its disposal. A consumer that may hand a grouping pointer OUT of the
//     drain (a chained operator, a predicate terminal) first calls
//     bz_lazy_groupby_borrow, which leaves the groupings to leak (the safe
//     direction, the same one the unstored chain takes).
//   * `skipped` — set by bz_lazy_groupby_borrow (the groupings are borrowed).
//   * `phase` bit 0 — the node STRUCT is owned by the binding's scope-end owner
//     (bz_lazy_groupby_owner), see bz_lazy_dispose. Set only when `scope_owned`:
//     the compiler proved every use of the binding is a consumption inside its
//     own scope. Otherwise (the binding may be returned, moved, captured or
//     stored) the node is an ordinary lazy node whose consumer frees it, in
//     whatever frame that consumer runs. Either way the groupings follow the
//     consumer: a `for` keeps them owned by the node (each one is read only
//     during the loop), a terminal takes them (bz_lazy_groupby_take), a chained
//     operator or a kept snapshot (the RETURN drain) borrows them
//     (bz_lazy_groupby_borrow).
//   * `stopped` — the node's parts are released (it was spent).
// ---------------------------------------------------------------------------
extern "C" void* bz_lazy_groupby(void* up, int64_t val_esz, int64_t key_esz,
                                 void* closure, void* key_fn, void* key_eq,
                                 int32_t own_closure, int32_t scope_owned) {
    auto* e = bz_lazy_new(BZ_LAZY_GROUPBY, (int64_t)sizeof(void*));
    e->up = (bz_lazy_t*)up;
    e->up_esz = val_esz;
    e->down_esz = key_esz;
    e->closure = closure;
    e->sel = (bz_sel_fn)key_fn;
    e->eqfn = (bz_eq_fn)key_eq;
    e->own_closure = own_closure;
    e->phase = scope_owned ? 1 : 0;
    return e;
}

static void bz_lazy_groupby_materialize(bz_lazy_t* e) {
    if (e->materialized) return;
    e->materialized = 1;
    bz_lazy_t* src = e->up;
    e->up = nullptr;  // bz_groupby_to_array drains AND disposes the source
    e->arr = src ? bz_groupby_to_array_impl(src, e->up_esz, e->down_esz,
                                            e->closure, (void*)e->sel,
                                            (void*)e->eqfn, e->str_keys != 0)
                 : bz_array_alloc(sizeof(void*), 4);
    e->own_arr = 1;
    e->arr_is_groupings = e->skipped ? 0 : 1;
    e->idx = 0;
}

// The groupings may outlive the drain: never free them with the node.
// fix #7215 / narrow #6626: mark a deferred GROUPBY node's key as `string`
// (see bz_groupby_to_array_str_keys). Returns the node for inline threading.
extern "C" void* bz_lazy_groupby_str_keys(void* p) {
    auto* e = (bz_lazy_t*)p;
    if (e && e->kind == BZ_LAZY_GROUPBY) e->str_keys = 1;
    return p;
}

extern "C" void bz_lazy_groupby_borrow(void* p) {
    auto* e = (bz_lazy_t*)p;
    if (!e || e->kind != BZ_LAZY_GROUPBY) return;
    e->skipped = 1;
    e->arr_is_groupings = 0;
}

// A terminal that reclaims the groups itself (the #1924 scalar / #1930 element
// paths): materialize, hand the groups array (and every grouping in it) to the
// caller, and spend the node. A spent node yields an empty array.
extern "C" void* bz_lazy_groupby_take(void* p) {
    auto* e = (bz_lazy_t*)p;
    if (!e || e->kind != BZ_LAZY_GROUPBY || e->stopped)
        return bz_array_alloc(sizeof(void*), 4);
    bz_lazy_groupby_materialize(e);
    void* groups = e->arr;
    e->arr = nullptr;
    e->own_arr = 0;
    e->arr_is_groupings = 0;
    bz_lazy_dispose(e);
    return groups;
}

// The binding's scope-end owner of a stored GroupBy node's STRUCT: an object in
// the §29.7 iterator-vtable shape ([1] = Dispose, which frees the object), so
// the ordinary scope-end `iterEnumDispose` entry discharges it. Its Dispose
// releases the node's parts if no consumer spent it (a never-enumerated
// binding), then frees the node struct and itself.
struct bz_lazy_groupby_owner_t {
    void*      vtable;
    bz_lazy_t* node;
};
static void bz_lazy_groupby_owner_dispose(void* p) {
    auto* o = (bz_lazy_groupby_owner_t*)p;
    if (!o) return;
    if (bz_lazy_t* e = o->node) {
        if (!e->stopped) bz_lazy_release_parts(e);
        free(e);
    }
    free(o);
}
static void* bz_lazy_groupby_owner_vtable[4] = {
    nullptr, (void*)bz_lazy_groupby_owner_dispose, nullptr, nullptr,
};
extern "C" void* bz_lazy_groupby_owner(void* node) {
    auto* o = (bz_lazy_groupby_owner_t*)calloc(1, sizeof(bz_lazy_groupby_owner_t));
    bz_lazy_groupby_owner_vtable[0] = bz_lazy_groupby_owner_vtable;
    o->vtable = bz_lazy_groupby_owner_vtable;
    o->node = (bz_lazy_t*)node;
    return o;
}

static int64_t bz_char_range_step(int64_t cur, int64_t step) {
    int64_t d = (cur >= 0xD800) ? (cur - 0x800) : cur;
    int64_t d2 = d + step;
    return (d2 >= 0xD800) ? (d2 + 0x800) : d2;
}

static int32_t bz_lazy_movenext(bz_lazy_t* e) {
    switch (e->kind) {
    case BZ_LAZY_GROUPBY: {  // F5 #4694: materialize on the first MoveNext
        if (e->stopped) return 0;
        bz_lazy_groupby_materialize(e);
        if (e->idx >= bz_array_len(e->arr)) return 0;
        memcpy(e->cur, bz_array_ptr_at(e->arr, e->idx, e->esz), (size_t)e->esz);
        e->idx++;
        return 1;
    }
    case BZ_LAZY_ARRAY: {
        if (e->idx >= bz_array_len(e->arr)) return 0;
        memcpy(e->cur, bz_array_ptr_at(e->arr, e->idx, e->esz), (size_t)e->esz);
        e->idx++;
        return 1;
    }
    // issue #775 / §16.3: counted iteration of a Range<T>. The direction is the
    // sign of the step; inclusive/exclusive of the upper bound is phase bit0.
    // This mirrors the for-in counted-loop semantics (a zero step yields nothing
    // rather than looping forever; open-ended ranges were marked e->stopped).
    //
    // fix #8637 (§16.3, §16.5, v0.357): the bounds are read in the ELEMENT
    // TYPE's ordering, and the advance stops before the first value that
    // would leave T's representable range:
    //   * the bounds arrive in the %bz.range slot's SIGN-EXTENDED convention,
    //     so they are restored to T's mathematical value (bz_range_widen);
    //   * the comparison uses T's signedness (phase bit4 = unsigned T): an
    //     unsigned T compares UNSIGNED, so `byte 0..200` is 201 values and a
    //     `ulong` range above 2^63 is not empty (the signed reading of it
    //     ordered the range backwards);
    //   * the advance is range-checked (bz_range_next_fits), so a range whose
    //     step leaves T's range stops instead of wrapping and repeating.
    case BZ_LAZY_RANGE: {
        if (e->stopped) return 0;
        int64_t step = e->up_esz;
        if (step == 0) return 0;
        bool incl = (e->phase & 1) != 0;
        bool isChar = (e->phase & 0x8) != 0;
        bool uns = (e->phase & 0x10) != 0;
        int64_t esz = e->esz;
        int64_t cur = bz_range_widen(e->idx, esz, uns);
        int64_t end = bz_range_widen(e->n, esz, uns);
        bool inRange;
        if (uns) {
            uint64_t ucur = (uint64_t)cur, uend = (uint64_t)end;
            inRange = (step < 0) ? (incl ? ucur >= uend : ucur > uend)
                                 : (incl ? ucur <= uend : ucur < uend);
        } else {
            inRange = (step < 0) ? (incl ? cur >= end : cur > end)
                                 : (incl ? cur <= end : cur < end);
        }
        if (!inRange) return 0;
        memcpy(e->cur, &cur, (size_t)e->esz);  // low esz bytes = truncation to T
        // §16.3 (v0.183, #1586): phase bit3 flags a Range<char> — step across
        // the UTF-16 surrogate gap instead of plain arithmetic.
        if (isChar) {
            e->idx = bz_char_range_step(cur, step);
            return 1;
        }
        // §16.3: the next value must still lie in T's representable range;
        // otherwise the enumeration stops here (silently, no OverflowException).
        if (!bz_range_next_fits(cur, step, esz, uns)) {
            e->stopped = 1;
            return 1;
        }
        e->idx = (int64_t)((uint64_t)cur + (uint64_t)step);
        return 1;
    }
    case BZ_LAZY_WHERE: {
        const void* p;
        while ((p = bz_lazy_up_next(e->up)) != nullptr) {
            if (e->pred(e->closure, p)) {
                memcpy(e->cur, p, (size_t)e->esz);
                return 1;
            }
        }
        return 0;
    }
    case BZ_LAZY_SELECT: {
        const void* p = bz_lazy_up_next(e->up);
        if (!p) return 0;
        e->sel(e->closure, p, e->cur);  // selector writes esz output bytes
        if (e->own_results) bz_lazy_record_result(e);  // fix #7170
        return 1;
    }
    case BZ_LAZY_TAKE: {
        if (e->idx >= e->n) return 0;
        const void* p = bz_lazy_up_next(e->up);
        if (!p) return 0;
        memcpy(e->cur, p, (size_t)e->esz);
        e->idx++;
        return 1;
    }
    case BZ_LAZY_SKIP: {
        if (!e->skipped) {
            const void* p;
            while (e->idx < e->n && (p = bz_lazy_up_next(e->up)) != nullptr)
                e->idx++;
            e->skipped = 1;
        }
        const void* p = bz_lazy_up_next(e->up);
        if (!p) return 0;
        memcpy(e->cur, p, (size_t)e->esz);
        return 1;
    }
    case BZ_LAZY_DISTINCT: {
        const void* p;
        auto* seen = (bz_array_t*)e->seen;
        while ((p = bz_lazy_up_next(e->up)) != nullptr) {
            int dup = 0;
            for (int64_t i = 0; i < seen->count; ++i) {
                const void* s = (char*)seen->data + i * e->esz;
                int same = e->eqfn ? e->eqfn(s, p)
                                   : (memcmp(s, p, (size_t)e->esz) == 0);
                if (same) { dup = 1; break; }
            }
            if (!dup) {
                bz_array_add(e->seen, p, e->esz);
                memcpy(e->cur, p, (size_t)e->esz);
                return 1;
            }
        }
        return 0;
    }
    case BZ_LAZY_ORDERBY: {
        if (!e->materialized) bz_lazy_ordered_materialize(e);
        auto* arr = (bz_array_t*)e->sorted;
        if (e->idx >= arr->count) return 0;
        memcpy(e->cur, bz_array_ptr_at(e->sorted, e->idx, e->esz), (size_t)e->esz);
        e->idx++;
        return 1;
    }
    case BZ_LAZY_SET: {
        // issue #389: iterate the owned key snapshot (built in bz_lazy_from_set).
        auto* arr = (bz_array_t*)e->sorted;
        if (e->idx >= arr->count) return 0;
        memcpy(e->cur, bz_array_ptr_at(e->sorted, e->idx, e->esz), (size_t)e->esz);
        e->idx++;
        return 1;
    }
    case BZ_LAZY_CONCAT: {
        // §5 Combination: drain `up` (phase 0), then `down` (phase 1).
        if (e->phase == 0) {
            const void* p = bz_lazy_up_next(e->up);
            if (p) { memcpy(e->cur, p, (size_t)e->esz); return 1; }
            e->phase = 1;  // fall through to the second source
        }
        const void* p = bz_lazy_up_next(e->down);
        if (!p) return 0;
        memcpy(e->cur, p, (size_t)e->esz);
        return 1;
    }
    case BZ_LAZY_TAKEWHILE: {
        // §5 Slicing: yield while the predicate holds; the first failure ends
        // the sequence (subsequent MoveNext calls return 0).
        if (e->stopped) return 0;
        const void* p = bz_lazy_up_next(e->up);
        if (!p) { e->stopped = 1; return 0; }
        if (!e->pred(e->closure, p)) { e->stopped = 1; return 0; }
        memcpy(e->cur, p, (size_t)e->esz);
        return 1;
    }
    case BZ_LAZY_SKIPWHILE: {
        // §5 Slicing: on first MoveNext, drop the leading run satisfying the
        // predicate and yield the first element that fails it; thereafter yield
        // every remaining element verbatim.
        if (!e->skipped) {
            const void* p;
            while ((p = bz_lazy_up_next(e->up)) != nullptr) {
                if (!e->pred(e->closure, p)) {
                    e->skipped = 1;
                    memcpy(e->cur, p, (size_t)e->esz);  // first non-skipped elem
                    return 1;
                }
            }
            e->skipped = 1;  // upstream exhausted entirely within the skip run
            return 0;
        }
        const void* p = bz_lazy_up_next(e->up);
        if (!p) return 0;
        memcpy(e->cur, p, (size_t)e->esz);
        return 1;
    }
    case BZ_LAZY_SELECTMANY: {
        // §5 Projection: pull from the current inner enumerator; when it is
        // exhausted, advance the upstream to obtain the next inner sequence.
        for (;;) {
            if (e->inner) {
                const void* p = bz_lazy_up_next(e->inner);
                if (p) { memcpy(e->cur, p, (size_t)e->esz); return 1; }
                // inner drained — release it, keeping the Keys views its
                // already-yielded slots came from (fix-forward #9376).
                bz_lazy_dispose_keeping_views(e, e->inner);
                e->inner = nullptr;
            }
            const void* up_elem = bz_lazy_up_next(e->up);
            if (!up_elem) return 0;          // upstream exhausted
            e->inner = (bz_lazy_t*)e->flatsel(e->closure, up_elem);
            if (!e->inner) return 0;          // defensive: null inner sequence
        }
    }
    case BZ_LAZY_ZIP: {
        // §5 Combination: advance both sources; stop at the shorter. Each source
        // owns its own `cur`, so read the left/right element pointers directly.
        const void* a = bz_lazy_up_next(e->up);
        if (!a) return 0;
        const void* b = bz_lazy_up_next(e->down);
        if (!b) return 0;
        e->comb(e->closure, a, b, e->cur);  // writes esz output bytes
        if (e->own_results) bz_lazy_record_result(e);  // fix #7215
        return 1;
    }
    case BZ_LAZY_UNION: {
        // §5 Set-like: yield unique elements from `up`, then unique elements from
        // `down` (those not already yielded from `up`).
        // Phase 0: drain `up`, yielding elements not yet in `seen` dict.
        if (e->phase == 0) {
            const void* p;
            while ((p = bz_lazy_up_next(e->up)) != nullptr) {
                if (!bz_dict_contains_gen(e->seen, p)) {
                    bz_dict_set_gen(e->seen, p, (void*)1);
                    memcpy(e->cur, p, (size_t)e->esz);
                    return 1;
                }
            }
            // `up` exhausted. Build the other_keys snapshot from `sorted` (other dict).
            bz_dict_keys_gen(e->sorted, &e->other_keys, &e->other_n);
            e->idx = 0;
            e->phase = 1;
        }
        // Phase 1: iterate other_keys snapshot, yield elements not in `seen`.
        while (e->idx < e->other_n) {
            const void* k = e->other_keys[e->idx++];
            if (!bz_dict_contains_gen(e->seen, k)) {
                bz_dict_set_gen(e->seen, k, (void*)1);
                memcpy(e->cur, k, (size_t)e->esz);
                return 1;
            }
        }
        return 0;
    }
    case BZ_LAZY_INTERSECT: {
        // §5 Set-like: yield unique elements from `up` that appear in `other` dict.
        const void* p;
        while ((p = bz_lazy_up_next(e->up)) != nullptr) {
            if (bz_dict_contains_gen(e->sorted, p) &&
                !bz_dict_contains_gen(e->seen, p)) {
                bz_dict_set_gen(e->seen, p, (void*)1);
                memcpy(e->cur, p, (size_t)e->esz);
                return 1;
            }
        }
        return 0;
    }
    case BZ_LAZY_EXCEPT: {
        // §5 Set-like: yield unique elements from `up` that are NOT in `other` dict.
        const void* p;
        while ((p = bz_lazy_up_next(e->up)) != nullptr) {
            if (!bz_dict_contains_gen(e->sorted, p) &&
                !bz_dict_contains_gen(e->seen, p)) {
                bz_dict_set_gen(e->seen, p, (void*)1);
                memcpy(e->cur, p, (size_t)e->esz);
                return 1;
            }
        }
        return 0;
    }
    case BZ_LAZY_THENBY: {
        // §5 Ordering: the composite sort over every key of the chain, on
        // the first MoveNext (bz_lazy_ordered_materialize).
        if (!e->materialized) bz_lazy_ordered_materialize(e);
        auto* arr = (bz_array_t*)e->sorted;
        if (e->idx >= arr->count) return 0;
        memcpy(e->cur, bz_array_ptr_at(e->sorted, e->idx, e->esz), (size_t)e->esz);
        e->idx++;
        return 1;
    }
    case BZ_LAZY_REVERSE: {
        // §5 Ordering: materialize upstream, then yield in reverse order.
        if (!e->materialized) {
            e->sorted = bz_array_alloc(e->esz, 8);
            const void* p;
            while ((p = bz_lazy_up_next(e->up)) != nullptr)
                bz_array_add(e->sorted, p, e->esz);
            auto* arr = (bz_array_t*)e->sorted;
            e->idx = arr->count - 1;  // start from last element
            e->materialized = 1;
        }
        auto* arr = (bz_array_t*)e->sorted;
        if (e->idx < 0) return 0;
        memcpy(e->cur, bz_array_ptr_at(e->sorted, e->idx, e->esz), (size_t)e->esz);
        e->idx--;
        return 1;
    }
    case BZ_LAZY_LLIST: {
        // per §4.6/§4.7 + §5 fix #450: walk bz_llist_t nodes head-to-tail.
        // `arr` = bz_llist_t*; `inner` = current node (null = not yet started).
        // On the first call, initialize `inner` to the list's head.
        if (!e->materialized) {
            auto* l = (bz_llist_t*)e->arr;
            e->inner = l ? (bz_lazy_t*)l->head : nullptr;
            e->materialized = 1;
        }
        if (!e->inner) return 0;
        auto* node = (bz_llist_node_t*)e->inner;
        const void* vp = (const char*)node + sizeof(bz_llist_node_t);
        memcpy(e->cur, vp, (size_t)e->esz);
        e->inner = (bz_lazy_t*)node->next;
        return 1;
    }
    }
    return 0;
}

// Materialize a lazy enumerator into a fresh owned Array<T> (stdlib §5 ToArray,
// the eager materialization point). Consumes (drains + disposes) the pipeline.
//
// fix #6550 / §28.11 / §28.9 / §9.7 (v0.338): `coown_str_dict_keys` says the
// produced elements are `{K, V}` entry structs whose field 0 is a `string` Key
// the PIPELINE owns and is about to release — the `Dictionary<string, V>`
// source materialization (#2544's `arr_str_keys`). The drain copies those
// structs' BYTES, Key pointer included, so without the co-ownership the result
// array is handed to the caller holding freed `bz_string`s and `arr[i].Key` is
// a heap-use-after-free (MEASURED: freed by `bz_lazy_release_str_dict_keys`).
//
// §28.11's VALUE row is why this is needed and is not an over-retain: a
// `DictionaryEntry<string, V>` is a value type, so the snapshot runs no
// user-visible element disposal and nothing in the element policy will ever
// discharge these Keys for it. §9.7 says a record with runtime-managed fields is
// not borrow-bearing "because runtime-managed values have unbounded lifetime by
// construction", and §28.9 leaves how that lifetime is realized unspecified —
// this runtime realizes it by refcount, so a snapshot that outlives its
// pipeline must hold the reference itself.
//
// ORDERING IS THE WHOLE FIX, and it is why this is inside the drain rather than
// emitted by the caller: `bz_lazy_dispose` below walks down to the dictionary
// source and releases every rebuilt Key. A co-ownership taken AFTER this
// function returned would retain already-freed memory. So the +1 is taken while
// the pipeline still holds its own, and dispose then brings each Key 1 → 2 → 1,
// with `bz_array_free` / `bz_array_mark_disposed` completing 1 → 0 at the
// snapshot's end of life.
//
// fix #7167 / §9.6 (v0.343) — THE DRAIN'S ELEMENT-WIDTH CONTRACT.
//
// The pipeline's current element lives in `e->cur`, a scratch buffer the
// runtime allocated with EXACTLY `e->esz` bytes (bz_lazy_new: `if (esz > 0)
// e->cur = malloc((size_t)esz)`), and every bz_lazy_movenext arm writes at
// most `e->esz` bytes into it. The drain, on the other hand, copies `esz`
// bytes out of it — `esz` being the WIDTH THE CALLER ASKED FOR.
//
// When the caller asks for a WIDER element than the pipeline produces, that
// copy runs off the end of the element slot: an out-of-bounds READ.
// MEASURED on this tree (the #7167 repro, both shapes, `bezelc
// --sanitize=address`):
//
//   string.Join(",", Array<int>)  →  "ERROR: AddressSanitizer:
//     heap-buffer-overflow ... READ of size 8 ... in memcpy
//     <- bz_array_add (collections.cpp:327)
//     <- bz_lazy_drain_to_array (collections.cpp:3932)"
//     "0 bytes after 4-byte region", allocated by bz_lazy_new:3040 (the
//     4-byte `e->cur` of an `int` element);
//
//   string.Join(",", "ab")        →  the same report, the 4-byte region being
//     the `char` element slot of a string source (bz_lazy_from_owned_array).
//
// Both are the SAME defect at the runtime layer: the drain trusts the
// caller's width over the width the pipeline actually holds. The caller's
// width is the wrong one in both repros — `string.Join`'s codegen arm
// hard-codes `esz = 8` (the width of a `string` pointer) whatever the items
// sequence's element type is — but the runtime's copy width must never depend
// on that: the copy is bounded by the bytes the element slot holds.
//
// ⇒ THE FIX: the drain's copy width is bounded by the pipeline's own width.
// A caller that asks for a wider element than the pipeline produces gets NO
// snapshot of those elements — the drain refuses the materialization and
// returns an EMPTY snapshot, so no consumer can read a slot that was never
// written, and the out-of-bounds read is IMPOSSIBLE.
//
// WHY AN EMPTY SNAPSHOT AND NOT A TRUNCATED ONE. Copying `e->esz` bytes into
// an `esz`-wide slot would leave the remaining bytes uninitialized, and the
// consumer (the `string.Join` arm) reads each slot as a `string` pointer —
// so a truncated slot is a wild pointer, i.e. the crash moves rather than
// disappears. An empty snapshot leaves the consumer with nothing to read.
//
// DISPOSE BEFORE RETURNING. The refusal path never drains the pipeline, so
// the pipeline's own disposal (its owned source array, its inline-lambda
// closures) must run here or it leaks. `bz_lazy_dispose` is the same call the
// normal path makes below, and it runs the pipeline's release exactly once.
//
// NOT A TYPE CHECK. The runtime knows an element's WIDTH, not its TYPE: an
// `Array<SomeClass>` element is also 8 bytes wide, and the drain cannot tell
// it from a `string`. The PRIMARY defence for `string.Join`'s items argument
// is the front end: stdlib §9.6 declares `items: IEnumerable<string>`, so an
// `Array<int>` (or a bare `string`) is not an admissible argument and the
// call must be REJECTED before it reaches codegen. That gate is a separate
// defect (reported to the coordinator); the width bound here is the backstop
// that makes the out-of-bounds read impossible for every element type whose
// width differs from the caller's.
//
// THE WIDTH BOUND IS ONE-SIDED ON PURPOSE. Only a WIDER request is refused.
// A caller asking for a NARROWER element than the pipeline produces copies
// fewer bytes than the slot holds — that is memory-safe, and the two width
// functions the compiler uses (`lazyElemSize` and `collectionElemSize`) are
// documented mirrors rather than the same function, so a narrow disagreement
// is not a proof of a mis-lowering. Refusing it would turn a benign
// disagreement into an empty result for a correct program.
static void* bz_lazy_drain_to_array(bz_lazy_t* e, int64_t esz,
                                    bool coown_str_dict_keys) {
    if (esz > e->esz) {
        // #7167: the caller's element width exceeds the width the pipeline's
        // element slot actually holds. Refuse the materialization (see the
        // contract above) instead of copying past the slot.
        bz_lazy_dispose(e);
        return bz_array_alloc(esz, 8);  // an EMPTY snapshot (count == 0)
    }
    void* arr = bz_array_alloc(esz, 8);
    void** vt = (void**)e->vtable;
    typedef int32_t (*mn_t)(void*);
    typedef void*   (*cur_t)(void*);
    while (((mn_t)vt[2])(e))
        bz_array_add(arr, ((cur_t)vt[3])(e), esz);
    // Take the snapshot's reference BEFORE the dispose below releases the
    // pipeline's; see the ordering note above.
    if (coown_str_dict_keys) bz_array_own_str_dict_keys(arr, esz);
    else bz_lazy_coown_pooled_strings(arr, e, esz);  // fix #7170 / #7215
    bz_lazy_dispose(e);
    return arr;
}

extern "C" void* bz_lazy_to_array(void* lazy, int64_t esz) {
    return bz_lazy_drain_to_array((bz_lazy_t*)lazy, esz,
                                  /*coown_str_dict_keys=*/false);
}

// fix #9781 (stdlib §5 `IOrderedEnumerable<T>` / `ThenBy`, v0.360): the drain
// of an ORDERED query into a named `IOrderedEnumerable<T>` snapshot.
// `bz_lazy_to_array` keeps only the sorted elements, so a later `ThenBy` over
// the snapshot sorted by its own key alone and the query's order was lost
// (#9781: `[5, 3, 5]` ordered descending then by identity began with 3). This
// drain also hands the snapshot the query's tie-groups (bz_array_t::
// order_ranks), which `bz_lazy_thenby_key` ranks by first. Any other pipeline
// drains exactly as `bz_lazy_to_array` does.
extern "C" void* bz_lazy_to_array_ordered(void* lazy, int64_t esz) {
    auto* e = (bz_lazy_t*)lazy;
    if (!e || esz > e->esz ||
        (e->kind != BZ_LAZY_ORDERBY && e->kind != BZ_LAZY_THENBY))
        return bz_lazy_to_array(lazy, esz);
    e->want_ranks = 1;
    auto* arr = (bz_array_t*)bz_array_alloc(esz, 8);
    void** vt = (void**)e->vtable;
    typedef int32_t (*mn_t)(void*);
    typedef void*   (*cur_t)(void*);
    while (((mn_t)vt[2])(e))
        bz_array_add(arr, ((cur_t)vt[3])(e), esz);
    if (e->out_ranks && e->out_nranks == arr->count) {
        arr->order_ranks = e->out_ranks;
        arr->order_nranks = e->out_nranks;
        e->out_ranks = nullptr;
        e->out_nranks = 0;
    }
    bz_lazy_coown_pooled_strings(arr, e, esz);  // fix #7170 / #7215
    bz_lazy_dispose(e);
    return arr;
}

// fix #9781: copy the recorded order of the snapshot a named
// `IOrderedEnumerable<T>` wrapper holds (`wrap` is that wrapper — the owning
// array enumerator {vtable, bz_array_t*, …} — or null) onto `dst`, the fresh
// array a §5 operator materialized from it, element for element.
extern "C" void bz_array_adopt_order_ranks(void* dstp, void* wrap) {
    if (!dstp || !wrap) return;
    auto* dst = (bz_array_t*)dstp;
    auto* src = (const bz_array_t*)((void**)wrap)[1];
    if (!src || !src->order_ranks || src->order_nranks != src->count ||
        src->count != dst->count || dst->order_ranks)
        return;
    size_t bytes = (size_t)src->order_nranks * sizeof(int64_t);
    dst->order_ranks = (int64_t*)malloc(bytes ? bytes : 1);
    memcpy(dst->order_ranks, src->order_ranks, bytes);
    dst->order_nranks = src->order_nranks;
}

// fix #6550 / §28.11 / §28.9 / §9.7 (v0.338): `bz_lazy_to_array` specialized to
// a `Dictionary<string, V>` entry snapshot, whose slots co-own the Keys. Codegen
// picks it ONLY when the produced element type is `DictionaryEntry<K, V>` with a
// runtime-managed `string` K — the same predicate `lowerToLazyEnumerator`'s
// Dictionary arm used to decide `isStringKey`, so the two cannot disagree, and
// so neither a `Dictionary<int, V>` snapshot (Keys are inline bytes with no heap
// ownership), a `Select(e => e.Key)` snapshot (a bare `string`, already handled
// by `bz_array_retain_strings`) nor any element-REPLACING chain (whose field 0
// is not a dictionary Key) can reach it.
//
// A separate entry point rather than a third argument to `bz_lazy_to_array` on
// purpose: eight other drain sites materialize pipelines whose elements this
// does not apply to, and their 2-argument declaration — and therefore their
// generated call — stays byte-identical.
extern "C" void* bz_lazy_to_array_str_dict_keys(void* lazy, int64_t esz) {
    return bz_lazy_drain_to_array((bz_lazy_t*)lazy, esz,
                                  /*coown_str_dict_keys=*/true);
}

// stdlib §5 ToSet: materialize a lazy enumerator into a fresh owned Set<T>.
// Set<T> is dict-backed (bz_dict_t); all elements use the generic-key path
// (hash/eq trampolines). Consumes (drains + disposes) the pipeline.
// `hashfn` and `eqfn` are the element-wise hash/equality trampolines.
// fix #8309 (§37.8, §41.1, v0.390): `str_elems` says that the elements are
// strings. The set's disposal releases each string it holds
// (bz_set_string_keys_release), so it takes its own reference to each string
// that it keeps, and none to a duplicate. Before the pipeline ends: that may
// drop the last other reference.
extern "C" void* bz_lazy_to_set(void* lazy, int64_t esz, void* hashfn,
                                void* eqfn, int64_t str_elems) {
    auto* e = (bz_lazy_t*)lazy;
    if (str_elems) bz_lazy_drain_owns_strings(e);
    void* set = bz_dict_alloc_generic(esz,
        (uint64_t(*)(const void*))hashfn,
        (bool(*)(const void*, const void*))eqfn);
    void** vt = (void**)e->vtable;
    typedef int32_t (*mn_t)(void*);
    typedef void*   (*cur_t)(void*);
    auto* sd = (bz_dict_t*)set;
    while (((mn_t)vt[2])(e)) {
        void* item = ((cur_t)vt[3])(e);
        int64_t before = sd->count;
        bz_dict_set_gen(set, item, (void*)1);
        if (str_elems && sd->count != before) {
            void* ks = nullptr;
            memcpy(&ks, item, sizeof(void*));
            if (ks) bz_string_retain(ks);
        }
    }
    bz_lazy_dispose(e);
    return set;
}

// fix #2803 / §4.10 / §28.9: a CLASS or INTERFACE element takes the ARRAY-backed
// Set<T> path — the same shape `new Set<C>()` / `new OwningSet<C>()` builds
// (a `bz_array_t` scanned with §8.3 equality via `emitArrayBackedSetInsert`).
// The disposal site at LlvmBackend_Disposal.cpp:3375 frees an `OwningSet<T>`
// as `bz_array_free`; the dict-backed `bz_lazy_to_set` result disagreed with
// that contract and was freed by `bz_array_free` (or UAF'd on a subsequent
// `Equals`/`GetHashCode` read of the freed region — #2773's trampolines are
// the load-bearing reader). The dict path is preserved for every element
// type that the §4.10/§4.8 generic-key dict backing admits (record, primitive,
// enum, choice, string) — those go through `bz_lazy_to_set` and that path is
// unchanged. Codegen dispatches via `genericBackingType(collTy, 0, isSet=true)`
// returning null for class/interface elements (the `isSet` exclusion at
// `genericBackingType`'s line 405).
//
// Drain the lazy enumerator into a fresh `bz_array_t`. For each element,
// linear-scan the existing array using `eqfn` (the element equality trampoline
// built the same way Distinct/Union/Intersect/Except build theirs — §8.3
// for a class, `Equals` override or reference identity; §8.4 when an override
// is declared; §9.2 for an auto-hashable record; content equality for a
// string). On a duplicate, silently drop the new one (no disposer — `Set<T>`
// is the borrowing family, the element's source owns its +1). On a fresh
// element, append via `bz_array_add` (the array becomes the sole owner of
// the borrowed element's reference, the same contract `emitArrayBackedSet-
// Insert` honours). Returns the array as `void*`, cast to the `Set<T>` it
// shape-matches. Consumes (drains + disposes) the pipeline.
// `str_elems` as in bz_lazy_to_set: a `string?` element takes this path too.
extern "C" void* bz_lazy_to_set_arraybacked(void* lazy, int64_t esz, void* eqfn,
                                            int64_t str_elems) {
    auto* e = (bz_lazy_t*)lazy;
    if (str_elems) bz_lazy_drain_owns_strings(e);
    void* set = bz_array_alloc(esz, 8);
    void** vt = (void**)e->vtable;
    typedef int32_t (*mn_t)(void*);
    typedef void*   (*cur_t)(void*);
    typedef int32_t (*eq_t)(const void*, const void*);
    eq_t eq = (eq_t)eqfn;
    while (((mn_t)vt[2])(e)) {
        void* item = ((cur_t)vt[3])(e);
        int64_t len = bz_array_len(set);
        bool found = false;
        for (int64_t i = 0; i < len; ++i) {
            void* existing = bz_array_ptr_at(set, i, esz);
            if (eq(existing, item)) { found = true; break; }
        }
        if (found) continue;
        bz_array_add(set, item, esz);
        if (str_elems) bz_string_retain(*(void**)item);
    }
    bz_lazy_dispose(e);
    return set;
}

// stdlib §5 ToDictionary<TKey>(key: (T)->TKey): materialize into a fresh
// Dictionary<TKey, T>. Each element T is stored as value; the key is extracted
// by the `keyfn` trampoline. Uses the generic-key dict path — EXCEPT when
// TKey is `string` (key_is_string != 0): a Dictionary<string,V>'s own
// ContainsKey/indexer/Remove codegen unconditionally dispatches to the
// dedicated string fast path (bz_dict_contains_str / bz_dict_try_get_str /
// ...), which requires the underlying bz_dict_t to be in STRING-KEY mode
// (key_size == 0, populated by bz_dict_set_str) — never the generic-key mode
// bz_dict_alloc_generic always produces. Building a `key_is_string` result via
// the generic path left every subsequent lookup unable to find any key (#1692:
// `xs.ToDictionary((x) => $"k{x}")` then raised KeyNotFoundException on every
// `d[...]`), independent of whether the extracted key BYTES were even correct.
// `key_esz` = byte size of TKey (unused in string mode); `val_esz` = byte size
// of T (same as esz). `hashfn` and `eqfn` are key-wise trampolines (unused in
// string mode — bz_dict_alloc()'s string path hashes/compares by content
// itself, like any other Dictionary<string,V>).
// The element T bytes are copied into a fresh heap block and stored as the value.
// fix #4693 / stdlib §5 (v0.303): ToDictionary raises ArgumentException on
// duplicate key. Before inserting each key-value pair, probe the dict for the
// key using bz_dict_contains_str / bz_dict_contains_gen. If the key is present,
// allocate an ArgumentException object (using the arg_exc_vtable passed from
// codegen) and store it in bz_exc so emitPendingCheck() in the generated code
// branches to the catch handler. The lazy enumerator is disposed and NULL is
// returned so the generated code's assign-to-dest-dict slot is not written.
//
// fix #10127 (spec §28.11 / §28.9, v0.361; stdlib §4.8 / §5): the KEY
// and the VALUE columns of the result.
//
// * The KEY: a `string` key is COPIED INTO THE TABLE BY BYTES
//   (`bz_dict_set_str` stores `bz_key_dup(k, k_len, k_w)`), so the table holds
//   no reference to the key object — the key slot keeps the key's BYTES, not
//   the key. That is the same shape the `Add` / indexer-set path has always
//   had: the codegen releases the key producer's +1 right after the store
//   (LlvmBackend_Assign.cpp's `isPlusOneStringProducer(keyExpr)` arm) and on
//   the not-found throw edge, because the table keeps no reference to it.
//   The key selector's result is a +1 reference (the closure-call convention:
//   a lambda body normalizes its string return to +1), so the +1 is given back
//   here — right after the store, and on the duplicate-key throw path (where
//   the key is not stored either). This is the SAME rule the sibling
//   string-keyed materializer follows — `GroupBy`'s
//   `bz_groupby_to_array_impl` releases the +1 of a key it does not keep
//   ("a string key equal to an existing group's is not stored, so the +1 the
//   key selector produced for it is given back here"); ToDictionary copies the
//   key's bytes instead of keeping the key, so EVERY key's +1 is given back.
//
// * The VALUE: §28.11's *element slot policy* puts a `string` value in the
//   *runtime-managed reference* row, whose borrowing-family column reads
//   "shared references": the store "stores the reference" — the collection
//   holds a reference of its OWN on the element — and the slot's own release
//   gives that reference back when the slot goes away. So a
//   `Dictionary<string, string>` built by this call takes a +1 of each value
//   it stores (the insert-side take every other `Dictionary<string, string>`
//   insert already takes — the codegen's `isStrVal` arm,
//   `emitStringRetain(val)`, LlvmBackend_Assign.cpp; the `dictIsStringValue`
//   predicate that picks the case, #8207) and gives it back when the slot
//   goes away. stdlib §5's *What materialization copies* (#2557) reads
//   "Materialization gives the result a new **container**, never a new
//   **owner** for the elements": the result's slot holds a reference of its
//   OWN and gives it back, while the source's reference is untouched.
//   `val_str_paired` says so: the codegen sets it for the one-selector
//   form over a `string`-element source, the value column being the elements
//   themselves. The take happens HERE, inside the drain, while the element is
//   alive (a minting `Select` source gives its own reference back when the
//   lazy is disposed, which is at the end of this call — a take after that
//   would touch a freed string).
extern "C" void* bz_lazy_to_dict(void* lazy, int64_t val_esz, int64_t key_esz,
                                 void* keyfn, void* closure,
                                 void* hashfn, void* eqfn, int64_t val_inline,
                                 void* valfn, void* valclosure,
                                 int64_t key_is_string,
                                 int64_t val_str_paired,
                                 void* arg_exc_vtable) {
    auto* e = (bz_lazy_t*)lazy;
    // The dict is keyed by TKey (key_esz bytes) in generic mode, or by string
    // content in string mode. #738: the VALUE must use the same generic-dict
    // encoding the codegen Dictionary<TKey,T> read expects (encodeValue): a
    // SCALAR value (val_inline != 0 — int/enum/char/class-ref, ≤ 8 bytes) is
    // stored INLINE in the void* slot (the indexer read does ptrtoint, not a
    // deref); a STRUCT value (record/decimal) is heap-boxed. Previously every
    // value was heap-boxed, so an indexed read of a scalar value returned the
    // pointer bits reinterpreted as the value — garbage.
    void* dict = key_is_string
        ? bz_dict_alloc()
        : bz_dict_alloc_generic(key_esz,
              (uint64_t(*)(const void*))hashfn,
              (bool(*)(const void*, const void*))eqfn);
    // fix #10127 (spec §28.11 / §28.9, v0.361): the VALUE column of this table
    // is PAIRED — the table holds a reference of its OWN per stored value (the
    // shared-reference row) — so `dict_val_giveback` gives each back itself,
    // whatever disposer the caller's free passes. Set before the first store.
    if (val_str_paired && dict)
        ((bz_dict_t*)dict)->str_vals_paired = 1;
    void** vt = (void**)e->vtable;
    typedef int32_t (*mn_t)(void*);
    typedef void*   (*cur_t)(void*);
    typedef int64_t (*kfn_t)(void* cl, const void* elem);
    // We need to store the key in a local buffer (key_esz may be ≤8 for
    // primitive types — just use a stack buffer of max 8 bytes for the
    // common case, or alloca for larger keys). Since key_esz is always a
    // primitive or record and ≤ sizeof(void*) in most practical cases, a
    // fixed 64-byte scratch covers all key types.
    char key_buf[64] = {};
    while (((mn_t)vt[2])(e)) {
        void* elem = ((cur_t)vt[3])(e);
        // Extract the key. The keyfn trampoline (kind 2) always returns an
        // int64: for a string TKey it is ptrtoint of the selector's returned
        // bz_string*; for a scalar TKey it is the (possibly sign-extended)
        // scalar key value.
        int64_t k = ((kfn_t)keyfn)(closure, elem);
        // fix #4693 / stdlib §5: check for duplicate key BEFORE insertion.
        if (key_is_string) {
            auto* s = (bz_string_struct*)(intptr_t)k;
            if (s) {
                const char* kd = (const char*)s->data;
                int64_t kl = s->len;
                int8_t  kw = s->width;
                if (bz_dict_contains_str(dict, kd, kl, kw)) {
                    // fix #4693 / #5421: the partially-built dict must be freed
                    // before throwing. The assignment to `d` never completes (the
                    // pending-check branches to catch before the result is stored),
                    // so the dict is unreachable once we return.
                    bz_dict_free(dict, nullptr);
                    // fix #10127 (spec §28.11 / §28.9, v0.361; stdlib §4.8 /
                    // §5): the duplicate key is NOT stored either, so the +1
                    // the key selector produced for it is given back here — the
                    // same rule GroupBy's string-keyed path follows for a key
                    // equal to an existing group's. The table's own values are
                    // given back by `bz_dict_free` above (the paired value
                    // column).
                    bz_string_release(s);
                    if (arg_exc_vtable) {
                        void* exc = calloc(1, (size_t)BZ_EXC_OBJ_SIZE);
                        if (exc) {
                            *(void**)exc = arg_exc_vtable;
                            bz_exc = exc;  // emitPendingCheck() branches to catch
                        }
                    }
                    bz_lazy_dispose(e);
                    // fix #5421: release the key/value closures. On the normal
                    // (non-throw) path the caller's codegen releases them after
                    // bz_lazy_to_dict returns; on this throw path we never return
                    // to the caller so those releases are skipped. The closures are
                    // inline-lambda +1 refs (owned), so bz_closure_release is safe.
                    bz_closure_release(closure);
                    bz_closure_release(valclosure);
                    return nullptr;
                }
                // Not a duplicate: pack key bytes for the set call below.
                memcpy(key_buf, &k, (size_t)(key_esz < 8 ? key_esz : 8));
            }
        } else {
            memcpy(key_buf, &k, (size_t)(key_esz < 8 ? key_esz : 8));
            if (bz_dict_contains_gen(dict, key_buf)) {
                // fix #4693 / #5421: the partially-built dict must be freed
                // before throwing. Same rationale as the string-key path above.
                bz_dict_free(dict, nullptr);
                if (arg_exc_vtable) {
                    void* exc = calloc(1, (size_t)BZ_EXC_OBJ_SIZE);
                    if (exc) {
                        *(void**)exc = arg_exc_vtable;
                        bz_exc = exc;  // emitPendingCheck() branches to catch
                    }
                }
                bz_lazy_dispose(e);
                // fix #5421: release the key/value closures (same rationale as
                // the string-key path above).
                bz_closure_release(closure);
                bz_closure_release(valclosure);
                return nullptr;
            }
        }
        void* val;
        if (valfn) {
            // Two-selector ToDictionary(key, value): apply the value selector to
            // the element. The value trampoline (kind 2) returns the scalar
            // TValue widened to i64; pack its low val_esz bytes inline (a value
            // selector always produces a scalar value in this milestone, so
            // val_inline is 1). (§5 / #747 R43)
            int64_t vv = ((kfn_t)valfn)(valclosure, elem);
            val = nullptr;
            memcpy(&val, &vv, (size_t)(val_esz < 8 ? val_esz : 8));
        } else if (val_inline) {
            // Scalar: pack the value bytes directly into the void* slot.
            val = nullptr;
            memcpy(&val, elem, (size_t)(val_esz < 8 ? val_esz : 8));
            // fix #10127 (spec §28.11 / §28.9, v0.361; stdlib §4.8 / §5): the
            // PAIRED value column's take — the table holds a reference of its
            // own on the value it stores (§28.11's shared-reference row), the
            // same +1 every other `Dictionary<string, string>` insert takes
            // (the codegen's `isStrVal` arm: `emitStringRetain(val)`,
            // LlvmBackend_Assign.cpp; the `dictIsStringValue` predicate that
            // picks the case, #8207). Taken HERE, while the element is alive:
            // a minting `Select` source gives its own reference back when the
            // lazy is disposed, which is at the end of this call. Null-safe,
            // so a `string?` element is covered.
            if (val_str_paired) bz_string_retain(val);
        } else {
            // Struct (record/decimal): heap copy of the T element bytes.
            val = malloc((size_t)val_esz);
            memcpy(val, elem, (size_t)val_esz);
        }
        if (key_is_string) {
            auto* s = (bz_string_struct*)(intptr_t)k;
            const char* kd = s ? (const char*)s->data : "";
            int64_t kl = s ? s->len : 0;
            int8_t  kw = s ? s->width : (int8_t)1;   // fix #4499
            bz_dict_set_str(dict, kd, kl, kw, val);
            // fix #10127 (spec §28.11 / §28.9, v0.361; stdlib §4.8 / §5): the
            // table copied the key's BYTES (`bz_dict_set_str` stores
            // `bz_key_dup(k, k_len, k_w)`), so it holds no reference to the key
            // object — the same shape the `Add` / indexer-set path has always
            // had (the codegen releases the key producer's +1 right after the
            // store, LlvmBackend_Assign.cpp's `isPlusOneStringProducer(keyExpr)`
            // arm). The +1 the key selector produced is therefore ours to give
            // back, and it is given back HERE — the same rule GroupBy's
            // string-keyed path follows for a key it does not keep ("the +1 the
            // key selector produced for it is given back here").
            // Null-safe, so a null key is a no-op.
            bz_string_release(s);
        } else {
            bz_dict_set_gen(dict, key_buf, val);
        }
    }
    bz_lazy_dispose(e);
    return dict;
}

// stdlib §5 FirstOrNull / LastOrNull / SingleOrNull: eager terminals returning
// a nullable T (via a {hasValue:i8, value:T} tagged struct for value types, or
// a null pointer sentinel for class types). Since these lower into LLVM IR
// inline (not via a C call), we provide runtime helpers only for the
// lazy-source path where we need to drain the enumerator.
//
// For the lazy-source path, the codegen calls:
//   bz_lazy_first_or_null(lazy, esz, out) → 1 if found (copies into *out), 0 if empty
//   bz_lazy_last_or_null(lazy, esz, out)  → 1 if found (copies into *out), 0 if empty
//   bz_lazy_single_or_null(lazy, esz, out)→ 1 if exactly one (copies into *out),
//                                           0 if empty or more than one
// These drain and dispose the enumerator.
extern "C" int32_t bz_lazy_first_or_null(void* lazy, int64_t esz, void* out) {
    auto* e = (bz_lazy_t*)lazy;
    void** vt = (void**)e->vtable;
    typedef int32_t (*mn_t)(void*);
    typedef void*   (*cur_t)(void*);
    int32_t found = 0;
    if (((mn_t)vt[2])(e)) {
        memcpy(out, ((cur_t)vt[3])(e), (size_t)esz);
        found = 1;
    }
    bz_lazy_dispose(e);
    return found;
}

extern "C" int32_t bz_lazy_last_or_null(void* lazy, int64_t esz, void* out) {
    auto* e = (bz_lazy_t*)lazy;
    void** vt = (void**)e->vtable;
    typedef int32_t (*mn_t)(void*);
    typedef void*   (*cur_t)(void*);
    int32_t found = 0;
    while (((mn_t)vt[2])(e)) {
        memcpy(out, ((cur_t)vt[3])(e), (size_t)esz);
        found = 1;
    }
    bz_lazy_dispose(e);
    return found;
}

extern "C" int32_t bz_lazy_single_or_null(void* lazy, int64_t esz, void* out) {
    auto* e = (bz_lazy_t*)lazy;
    void** vt = (void**)e->vtable;
    typedef int32_t (*mn_t)(void*);
    typedef void*   (*cur_t)(void*);
    int32_t found = 0;
    if (((mn_t)vt[2])(e)) {
        memcpy(out, ((cur_t)vt[3])(e), (size_t)esz);
        found = 1;
        if (((mn_t)vt[2])(e)) found = 2;  // more than one: signal failure
    }
    bz_lazy_dispose(e);
    return (found == 1) ? 1 : 0;
}

// issue #389 / stdlib §4.10: drain a lazy enumerator into the bz_dict_keys_gen
// snapshot shape — a malloc'd array of `n` pointers, each a malloc'd esz-byte
// copy of one element. Used to feed a non-Set IEnumerable<T> `other` into
// bz_set_algebra_gen. Disposes the drained enumerator. First materialize into a
// growable array (count unknown up front), then repackage as pointer-per-element.
static void set_collect(void* lazy, int64_t esz, void*** keys_out,
                        int64_t* n_out, bool str_elems) {
    auto* e = (bz_lazy_t*)lazy;
    if (str_elems) bz_lazy_drain_owns_strings(e);
    auto* tmp = (bz_array_t*)bz_array_alloc(esz, 8);
    void** vt = (void**)e->vtable;
    typedef int32_t (*mn_t)(void*);
    typedef void*   (*cur_t)(void*);
    while (((mn_t)vt[2])(e)) {
        void* item = ((cur_t)vt[3])(e);
        bz_array_add(tmp, item, esz);
        if (str_elems) {
            void* s = nullptr;
            memcpy(&s, item, sizeof(void*));
            if (s) bz_string_retain(s);
        }
    }
    bz_lazy_dispose(e);
    int64_t n = tmp->count;
    auto** keys = (void**)malloc((size_t)(n > 0 ? n : 1) * sizeof(void*));
    for (int64_t i = 0; i < n; i++) {
        void* kc = malloc((size_t)esz);
        memcpy(kc, (char*)tmp->data + i * esz, (size_t)esz);
        keys[i] = kc;
    }
    bz_array_free(tmp, nullptr);
    if (keys_out) *keys_out = keys; else free(keys);
    if (n_out)    *n_out    = n;
}

extern "C" void bz_set_collect_enumerator(void* lazy, int64_t esz,
                                          void*** keys_out, int64_t* n_out) {
    set_collect(lazy, esz, keys_out, n_out, false);
}

// fix #8309: the snapshot takes a reference to each string, which
// bz_set_algebra_strings releases.
extern "C" void bz_set_collect_strings(void* lazy, int64_t esz,
                                       void*** keys_out, int64_t* n_out) {
    set_collect(lazy, esz, keys_out, n_out, true);
}

// ---------------------------------------------------------------------------
// Buffer<T> — fixed-capacity compiler-intrinsic primitive (issue #545).
//
// Layout: 16-byte header {int64 len, int64 elem_size} followed immediately by
// the zero-initialised payload (calloc'd as one contiguous allocation).
// bz_buffer_get_ptr: pointer arithmetic on the payload region (no bounds check
// — caller emits §16 bounds check before calling this).
// bz_buffer_free: plain free (value elements carry no ownership obligation).
// ---------------------------------------------------------------------------

struct bz_buffer_hdr_t {
    int64_t len;
    int64_t elem_size;
    // payload follows immediately in the same calloc block.
};

extern "C" {

// bz_buffer_new — allocate a zero-initialised Buffer<T>.
// The allocation is: sizeof(bz_buffer_hdr_t) + len * elem_size bytes,
// all zeroed by calloc.
void* bz_buffer_new(int64_t len, int64_t elem_size) {
    if (len < 0) len = 0;
    if (elem_size <= 0) elem_size = 1;
    // Overflow guard: use calloc for both zero-init and implicit overflow
    // detection.  calloc(nmemb, size) multiplies safely on POSIX; the header
    // fits in one extra elem_size-aligned block — allocate header + payload
    // as a byte array of total_bytes.
    int64_t payload = len * elem_size;      // len >= 0, elem_size >= 1
    int64_t total   = (int64_t)sizeof(bz_buffer_hdr_t) + payload;
    auto* hdr = static_cast<bz_buffer_hdr_t*>(calloc(1, (size_t)total));
    if (!hdr) return nullptr;
    hdr->len       = len;
    hdr->elem_size = elem_size;
    return hdr;
}

// bz_buffer_get_ptr — pointer to element at index idx inside the payload.
// Does NOT bounds-check; caller emits the §16 guard before calling.
void* bz_buffer_get_ptr(void* buf, int64_t idx) {
    if (!buf) return nullptr;
    auto* hdr = static_cast<bz_buffer_hdr_t*>(buf);
    uint8_t* payload = reinterpret_cast<uint8_t*>(hdr + 1);
    return payload + idx * hdr->elem_size;
}

// bz_buffer_free — null-safe free of the whole header+payload block.
void bz_buffer_free(void* buf) {
    if (!buf) return;
    free(buf);
}

} // extern "C" (Buffer<T>)
