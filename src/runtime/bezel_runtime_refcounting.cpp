// bezel_runtime_refcounting.cpp — string/closure/box refcounting, static-owned-field registry.
// Split from bezel_runtime.cpp per #1414 stage 2 (behavior-preserving motion).
#include "bezel_runtime_internal.hpp"

#include <unordered_set>

// ---------------------------------------------------------------------------
// §22.13 / #1212: static owned class/interface fields are disposed at program
// exit in REVERSE initialization order (last-init first-disposed).
//
// bz_register_static_owned(obj) is called at the point each static owned
// field is first written (inside the synthesized sfinit / user cctor body).
// An atexit handler installed on first registration iterates the list in
// reverse, dispatches each object's idempotent vtable Dispose (slot 2,
// CG35-itable, same slot as for `using var` / owned-field auto-dispose), then
// frees the block. The vtable Dispose is the SAME call path as normal owned-
// field disposal; calling free() afterward is the companion to emitDisposeAndReclaim.
//
// Double-free safety: a static owned field is the sole ownership root of its
// object — no other site auto-disposes it (it is not a local `using var`, not
// an instance field of some other owner). The vtable Dispose is idempotent
// (§28.6 run-once flag inside), so an explicit earlier `.Dispose()` call just
// marks it done — the atexit free still reclaims the block exactly once.
//
// Static owning-inline-array slots ([N owned]T fields): each slot that was
// written at static init is registered individually; they appear in the list
// in slot order and are disposed in reverse slot-registration order.
// ---------------------------------------------------------------------------

struct bz_static_owned_entry_t {
    void* obj;       // static owned class/interface instance pointer
    void** slotAddr; // address of the static field slot
};

static std::vector<bz_static_owned_entry_t>* g_static_owned = nullptr;

static void bz_dispose_static_owned(void) {
    if (!g_static_owned) return;
    // §22.13 (v0.196) / #1799: DRAIN the registry LIFO, do not iterate a
    // fixed index range captured once. Popping from the back disposes in
    // reverse-of-registration = reverse-of-initialization order (last-initialized
    // first-disposed), AND picks up any entry appended mid-pass: a destructor the
    // pass invokes may make its FIRST touch of an as-yet-uninitialized type, whose
    // lazy static initialization (permitted at exit, §22.12 rule 1) constructs a
    // static owned field and calls bz_register_static_owned → push_back onto THIS
    // same vector. The old `for i = size()-1 .. 0` bound was evaluated once at
    // entry, so such a late entry was left undisposed → leak. The drain takes it
    // next (LIFO = "reverse order of its own initialization", §22.13); strict
    // reverse order is guaranteed only among pre-exit initializations, exactly as
    // the spec states. The vector is deleted ONLY after the drain empties, so a
    // late push_back always lands in a live vector.
    //
    // #5472: TWO PHASE to make LSan-visible when disposal is skipped.
    // Phase A (unregister, before any disposal): walk the registry and null every
    // slotAddr. This breaks external reachability BEFORE Phase B runs, so if
    // disposal is ever skipped (a future bug), the allocation is already
    // unreachable and LSan reports it as a direct leak.
    // Phase B (dispose): drain, dispose, free as today. Phase B's copy-then-pop
    // discipline ensures a late push_back lands in the live vector.
    // Phase A must precede Phase B: nulling slots after free (as the original
    // fix did) is too late — if disposal is skipped, the free never runs and
    // the nulling never happens, so the slot still holds the pointer.
    for (auto& entry : *g_static_owned) {
        if (entry.slotAddr) {
            *entry.slotAddr = nullptr;
        }
    }
    // Phase B: drain LIFO
    while (!g_static_owned->empty()) {
        // Copy-then-pop: hold NO reference into the vector across the Dispose call
        // below — Dispose may trigger a bz_register_static_owned push_back that
        // reallocates the vector's buffer.
        bz_static_owned_entry_t entry = g_static_owned->back();
        g_static_owned->pop_back();
        void* obj = entry.obj;
        if (!obj) continue;
        // vtable layout (CG35-itable): [0]=td$, [1]=itmap$, [2]=Dispose.
        // Dispose is idempotent — a prior explicit .Dispose() is a no-op here.
        void** vtable = *(void***)obj;
        if (vtable && vtable[2]) {
            typedef void (*dispose_fn_t)(void*);
            ((dispose_fn_t)vtable[2])(obj);
        }
        free(obj);
    }
    delete g_static_owned;
    g_static_owned = nullptr;
}

extern "C" void bz_register_static_owned(void* obj, void** slotAddr) {
    if (!obj) return;
    if (!g_static_owned) {
        g_static_owned = new std::vector<bz_static_owned_entry_t>();
        atexit(bz_dispose_static_owned);
    }
    g_static_owned->push_back({obj, slotAddr});
}

// Called by the in-process JIT test harness immediately after the JIT
// main() returns (while the LLJIT is still alive and vtable pointers are
// valid).  Disposes everything registered in this JIT run and clears the
// list so the process-exit atexit handler is a no-op.  Without this,
// atexit runs after the LLJIT is destroyed and vtable[2] is a dangling
// pointer → SIGSEGV.
extern "C" void bz_flush_static_owned(void) {
    bz_dispose_static_owned();
}

// ---------------------------------------------------------------------------
// String reference counting (§4.6 / §28.9, issue #422 strings increment).
//
// `string` is runtime-managed: "its memory is reclaimed automatically" (§4.6).
// Strings are immutable, reference-shared LEAVES (§28.8) — a string can never
// hold an owning reference to another heap object — so acyclic reference
// counting is sound and sufficient: a value's data buffer and header are freed
// exactly when the last reference goes away, with no cycle to leak.
//
// §28.9 / #439: the count is ATOMIC now that async lands. Async continuations
// resume on any thread-pool thread (§30.13), and a runtime-managed string may be
// captured into an async frame and released on a different thread than the one
// that retained it, so retain/release must be a data-race-free atomic
// read-modify-write. The cheapest sound choice (correctness-first per §28.9) is
// a single __atomic_add_fetch / __atomic_sub_fetch with acq_rel ordering on the
// rc word: the increment publishes the new reference; the final decrement
// synchronizes-with all prior releases so the freeing thread observes every
// writer's stores before it frees. The rc field sits at an 8-byte-aligned offset
// in a malloc/calloc'd header (max-aligned base), so the reinterpreted int64* is
// suitably aligned for a lock-free atomic op. The SENTINEL check is a relaxed
// load (a literal's rc is a compile-time constant, never mutated concurrently).
//
// SENTINEL: literal/global strings (emitted as constant LLVM globals by
// codegen, never heap-allocated) carry rc == BZ_STRING_RC_SENTINEL; retain and
// release are no-ops on them. A literal must never be free()'d.
//
// null is a no-op for both (a nullable `string?` slot may hold null).

extern "C" void bz_string_retain(void* s) {
    if (!s) return;
    int64_t* rcp = (int64_t*)((uint8_t*)s + BZ_STRING_RC_OFFSET);
    const int64_t rc = __atomic_load_n(rcp, __ATOMIC_RELAXED);
    if (rc == BZ_STRING_RC_SENTINEL)
        return;                                // static/literal — never counted
    if (rc == BZ_STRING_RC_FLOATING) {         // this holder is the first one
        __atomic_store_n(rcp, 1, __ATOMIC_RELEASE);
        return;
    }
    __atomic_add_fetch(rcp, 1, __ATOMIC_ACQ_REL);
}

extern "C" void bz_string_release(void* s) {
    if (!s) return;
    int64_t* rcp = (int64_t*)((uint8_t*)s + BZ_STRING_RC_OFFSET);
    const int64_t rc = __atomic_load_n(rcp, __ATOMIC_RELAXED);
    if (rc == BZ_STRING_RC_SENTINEL)
        return;                                // static/literal — never freed
    if (rc == BZ_STRING_RC_FLOATING) __atomic_store_n(rcp, 1, __ATOMIC_RELEASE);
    int64_t new_count = __atomic_sub_fetch(rcp, 1, __ATOMIC_ACQ_REL);
    if (new_count > 0)
        return;
    // fix #4547: an over-release (two releases for one reference — a defect
    // at the call site) drives the count negative. Report it HERE, at the
    // release that first goes negative, instead of falling through to a
    // second free() below (see bz_refcount_overrelease_fail's comment).
    if (new_count < 0)
        bz_refcount_overrelease_fail("string");
    // fix #8592: the string is dead from here on; say so BEFORE the memory
    // goes back to the allocator (see "TOMBSTONES" below).
    if (__atomic_load_n(&bz_string_deaths_tracked, __ATOMIC_RELAXED))
        bz_string_note_dead(s);
    // Last reference gone: free the data buffer, then the header. Read the data
    // pointer at offset 0 (the layout's first field). free(NULL) is safe (the
    // empty-string case may carry a null data pointer).
    void* data;
    memcpy(&data, (uint8_t*)s, sizeof(void*));
    bz_string_mark_dead(s);  // fix #10219: no longer a string (internal.hpp)
    free(data);
    free(s);
}

// fix #8101 (§9.7 / §37.8, v0.377): see bezel_runtime.h.
extern "C" int64_t bz_string_ref_count(void* s) {
    if (!s) return 0;
    const int64_t rc = __atomic_load_n(
        (int64_t*)((uint8_t*)s + BZ_STRING_RC_OFFSET), __ATOMIC_ACQUIRE);
    if (rc == BZ_STRING_RC_FLOATING) return 1;
    return rc == BZ_STRING_RC_SENTINEL ? 0 : rc;
}

extern "C" void* bz_string_hold(void* s) {
    if (__atomic_load_n(&bz_string_deaths_tracked, __ATOMIC_RELAXED))
        return bz_string_retain_unless_dead(s) ? s : nullptr;
    bz_string_retain(s);
    return s;
}

// fix #6288 (§37.8, §9.7, v0.387): see bezel_runtime.h. A count above one is
// lowered by compare-and-swap: a holder on another thread may give back its
// reference between the read and the write.
static void bz_string_leave_with_result(void* s, int64_t last) {
    if (!s) return;
    int64_t* rcp = (int64_t*)((uint8_t*)s + BZ_STRING_RC_OFFSET);
    int64_t rc = __atomic_load_n(rcp, __ATOMIC_ACQUIRE);
    if (rc == BZ_STRING_RC_SENTINEL || rc == BZ_STRING_RC_FLOATING) return;
    while (rc > 1)
        if (__atomic_compare_exchange_n(rcp, &rc, rc - 1, /*weak=*/false,
                                        __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
            return;
    if (rc == 1) __atomic_store_n(rcp, last, __ATOMIC_RELEASE);
}

extern "C" void bz_string_pass_to_result(void* s) {
    bz_string_leave_with_result(s, BZ_STRING_RC_FLOATING);
}

extern "C" void bz_string_keep_in_result(void* s) {
    bz_string_leave_with_result(s, 1);
}

extern "C" void bz_string_settle(void* s) {
    if (!s) return;
    int64_t* rcp = (int64_t*)((uint8_t*)s + BZ_STRING_RC_OFFSET);
    if (__atomic_load_n(rcp, __ATOMIC_RELAXED) == BZ_STRING_RC_FLOATING)
        __atomic_store_n(rcp, 1, __ATOMIC_RELEASE);
}

extern "C" void bz_string_release_after_call(void* s, int64_t holders,
                                             int64_t before,
                                             int64_t resultOwns) {
    if (holders > 0 && holders > bz_string_ref_count(s) - before &&
        (resultOwns || before <= 1))
        return;
    bz_string_release(s);
}

// ---------------------------------------------------------------------------
// fix #8592 (§28.9 / §28.11 *The element slot policy*, v0.357): TOMBSTONES.
//
// A record VALUE is a byte copy and holds no reference on the strings it
// embeds (§28.11's value row), so a record value can outlive them: it then
// carries the address of a string that has been freed. A CO-OWNER (an
// `Array<E>` whose slots co-own their embedded strings, and the binding of an
// element copied out of one — see "A REFERENCE IS TAKEN UNLESS THE STRING IS
// PROVEN DEAD" in bezel_runtime_collections.cpp) must take a reference on
// every LIVE string it is handed, and must not touch a dead one. Nothing in
// the pointer says which it is, and nothing the compiler can see does either
// (a class field, an async or iterator local, a value returned by a method:
// each can carry a live string or a dead one).
//
// So the runtime keeps the one fact that decides it: the set of addresses at
// which a string header was FREED and at which no string has been allocated
// since. An address in the set is PROOF that the string is dead. An address
// not in the set is treated as alive — the conservative default: a co-owner
// that is not sure takes the reference.
//
//   * `bz_string_release` adds the address when the last reference goes;
//   * every producer of a heap string removes the address it has just been
//     given (`bz_string_born`: the runtime's `bz_string_init_rc` and its few
//     hand-written twins, and generated code's `initStringRc`), so a tombstone
//     never outlives the allocator's reuse of that address by a string. Reuse
//     by anything that is not a string leaves the tombstone in place, which is
//     still the truth about a string pointer with that value.
//
// TRACKING IS OFF until a program that has a co-owner asks for it: the
// compiler emits a module constructor calling `bz_string_track_deaths` in
// every module that creates one (so tracking starts before `main`), and the
// runtime's own co-owner entry points call it as well (a host that does not
// run module constructors). A string freed while tracking was off is simply
// not known dead, and gets the default. With tracking off the whole mechanism
// is one relaxed load per string allocation and per final release.
//
// The table is an open-addressed set (static storage first, the heap only
// when it outgrows it), guarded by one mutex. Keys are stored COMPLEMENTED:
// the table must never look, to a leak checker, like a reference to a block.
// Its size is bounded by the number of distinct addresses at which the
// allocator has ever placed a string header.
int bz_string_deaths_tracked = 0;
static std::mutex& bz_tomb_mutex() {
    alignas(std::mutex) static unsigned char buf[sizeof(std::mutex)];
    static std::mutex* m = new (buf) std::mutex();   // never destroyed: atexit
    return *m;                                       // disposal still frees strings
}
enum { BZ_TOMB_TAB0 = 1024 };                        // a power of two
static uintptr_t bz_tomb_tab0[BZ_TOMB_TAB0];         // 0: an empty slot
static uintptr_t* bz_tomb_tab = bz_tomb_tab0;
static size_t bz_tomb_cap = BZ_TOMB_TAB0;            // always a power of two
static size_t bz_tomb_len = 0;
static inline uintptr_t bz_tomb_key(const void* p) { return ~(uintptr_t)p; }
static inline size_t bz_tomb_home(uintptr_t k, size_t cap) {
    uint64_t h = (uint64_t)k * 0x9E3779B97F4A7C15ull;
    return (size_t)(h >> 32) & (cap - 1);
}
// The slot holding `p`, or SIZE_MAX. Linear probing; an empty slot ends a run.
static size_t bz_tomb_find(const void* p) {
    const uintptr_t k = bz_tomb_key(p);
    const size_t mask = bz_tomb_cap - 1;
    for (size_t i = bz_tomb_home(k, bz_tomb_cap);; i = (i + 1) & mask) {
        if (bz_tomb_tab[i] == k) return i;
        if (!bz_tomb_tab[i]) return SIZE_MAX;
    }
}
// Add `p`, which must not be present. The table is kept at most half full, so
// every probe run ends.
static void bz_tomb_insert(const void* p) {
    if ((bz_tomb_len + 1) * 2 > bz_tomb_cap) {
        const size_t ncap = bz_tomb_cap * 2;
        auto* nt = (uintptr_t*)calloc(ncap, sizeof(uintptr_t));
        if (!nt) bz_alloc_fail("string tombstones");
        for (size_t i = 0; i < bz_tomb_cap; i++) {
            if (!bz_tomb_tab[i]) continue;
            size_t j = bz_tomb_home(bz_tomb_tab[i], ncap);
            while (nt[j]) j = (j + 1) & (ncap - 1);
            nt[j] = bz_tomb_tab[i];
        }
        if (bz_tomb_tab != bz_tomb_tab0) free(bz_tomb_tab);
        bz_tomb_tab = nt;
        bz_tomb_cap = ncap;
    }
    const size_t mask = bz_tomb_cap - 1;
    size_t i = bz_tomb_home(bz_tomb_key(p), bz_tomb_cap);
    while (bz_tomb_tab[i]) i = (i + 1) & mask;
    bz_tomb_tab[i] = bz_tomb_key(p);
    bz_tomb_len++;
}
// Remove the entry in slot `hole`, closing the gap (backward shift) so no
// probe run is broken: a later entry moves into the hole unless its home lies
// after the hole.
static void bz_tomb_erase(size_t hole) {
    const size_t mask = bz_tomb_cap - 1;
    for (size_t j = (hole + 1) & mask; bz_tomb_tab[j]; j = (j + 1) & mask) {
        const size_t home = bz_tomb_home(bz_tomb_tab[j], bz_tomb_cap);
        if (((j - home) & mask) >= ((j - hole) & mask)) {
            bz_tomb_tab[hole] = bz_tomb_tab[j];
            hole = j;
        }
    }
    bz_tomb_tab[hole] = 0;
    bz_tomb_len--;
}

extern "C" void bz_string_track_deaths(void) {
    __atomic_store_n(&bz_string_deaths_tracked, 1, __ATOMIC_RELEASE);
}

// The final release of `s`, about to free it (tracking is on).
void bz_string_note_dead(void* s) {
    std::lock_guard<std::mutex> lk(bz_tomb_mutex());
    if (bz_tomb_find(s) == SIZE_MAX) bz_tomb_insert(s);
}

// A heap string header has just been allocated at `s`: whatever died at this
// address before is no longer what a pointer with this value denotes.
extern "C" void bz_string_born(void* s) {
    if (!s) return;
    bz_string_mark_live(s);  // fix #10219: the LIVE-STRING MARK (internal.hpp)
    if (!__atomic_load_n(&bz_string_deaths_tracked, __ATOMIC_RELAXED))
        return;
    std::lock_guard<std::mutex> lk(bz_tomb_mutex());
    if (!bz_tomb_len) return;
    const size_t i = bz_tomb_find(s);
    if (i != SIZE_MAX) bz_tomb_erase(i);
}

// A co-owner's take: one reference on `s` UNLESS `s` is proven dead. Returns
// whether the caller now holds a reference it must give back with
// `bz_string_release` (true for null and for a literal, where the give-back is
// a no-op). The tombstone test reads the pointer VALUE only — a dead string's
// memory is never touched. The lookup and the increment happen under the
// mutex the final release takes before it frees, so the string cannot be
// freed between them; a count that has already reached zero on another thread
// (its tombstone is about to be written) is not revived.
bool bz_string_retain_unless_dead(void* s) {
    if (!s) return true;
    bz_string_track_deaths();
    int64_t* rcp = (int64_t*)((uint8_t*)s + BZ_STRING_RC_OFFSET);
    std::lock_guard<std::mutex> lk(bz_tomb_mutex());
    if (bz_tomb_len && bz_tomb_find(s) != SIZE_MAX) return false;
    int64_t rc = __atomic_load_n(rcp, __ATOMIC_ACQUIRE);
    if (rc == BZ_STRING_RC_SENTINEL) return true;   // static/literal
    if (rc == BZ_STRING_RC_FLOATING) {              // the first holder
        __atomic_store_n(rcp, 1, __ATOMIC_RELEASE);
        return true;
    }
    while (rc > 0) {
        if (__atomic_compare_exchange_n(rcp, &rc, rc + 1, /*weak=*/false,
                                        __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
            return true;
    }
    return false;
}

// ---------------------------------------------------------------------------
// fix #6776 (§8.1 / §8.2 / §8.5 / §12.7 / stdlib §2.1 / §3.1, v0.340): the
// runtime-owned vtables of the vtable-less built-ins that reach `Object`.
//
// §8.2 fixes every heap object's runtime type identity at allocation, and
// §3.1/§5.1 pass a class value to an `Object` parameter representation-
// preservingly (no box). A StringBuilder, an Array<T> or a Mutex at `Object`
// is therefore the same pointer the typed code holds, and every uniform
// `Object` operation (ToString / Equals / GetHashCode / Dispose through
// `using var o: Object`, `o is T`, `o as T`) reads ITS word 0 as a vtable.
// Until this fix these three had no vtable word at all: `bz_obj_is_string`
// below, a NEGATIVE test ("word 0 is not a listed vtable"), answered "string"
// for them, so `Console.WriteLine(o)` printed the array's backing-store bytes
// as text and then string-released the header (garbage output, SIGSEGV in
// bz_array_free, "attempting double-free" for Mutex — the issue's m19/m22).
//
// The fix gives each one a real vtable in the class slot layout
// [desc, itmap, Dispose, ToString, Equals, GetHashCode] (CG35 / #946–#948;
// LlvmBackend_impl.hpp's kToStringSlot…) so the existing class dispatch
// simply works, and turns `bz_obj_is_string` POSITIVE for them. The vtables
// are runtime-owned (not codegen-emitted) for the same reason bz_fnval_vtable
// is: a per-module `bz$vtable$table` cannot list another module's globals,
// and an Array<int> built in module A is tested in module B.
//
// Dispose (slot 2) follows the CLASS protocol: it releases the object's
// contents and leaves the header for the caller's reclaim step
// (emitDisposeAndReclaim → free, or the checked-mode quarantine). For the two
// bz_array_t-backed kinds that is exactly bz_array_mark_disposed — elements
// released, backing store freed, `disposed` set, header kept — so a checked
// build's use-after-dispose guard keeps working through `Object` too. The
// typed release paths (bz_array_free, bz_mutex_dispose) are unchanged.
//
// ToString (slot 3) returns a +1 string: StringBuilder renders its text (the
// stdlib §3.1 override), the other two the §8.5 default — the qualified type
// name, read for an array from the per-instantiation descriptor codegen
// stamps at construction (word 1; `btd$builtin$<name>` = {self, null, name})
// so `Array<int>` renders `System.Collections.Generic.Array<int>` exactly as
// the static emitVtablelessBuiltinToString does. A runtime-produced array
// (Split, ToArray, …) has no stamp and renders the head alone. Equals (slot
// 4) and GetHashCode (slot 5) are the §8.3 reference-identity defaults, which
// is what the stdlib declares for all three (no override).
// ---------------------------------------------------------------------------
extern "C" void* bz_builtin_itmap[1] = { nullptr };

static void bz_array_obj_dispose(void* o) {
    bz_array_mark_disposed(o, ((bz_array_t*)o)->elem_disposer);
}
static void bz_sb_obj_dispose(void* o) {
    // The builder's parts are +1 strings (the static release passes the same
    // bz_string_release thunk, LlvmBackend_Disposal.cpp's StringBuilder arm).
    bz_array_mark_disposed(o, bz_string_release);
}
static void* bz_array_obj_tostring(void* o) {
    void* desc = ((bz_array_t*)o)->type_desc;
    if (desc) {
        // Past the chain's null terminator: the rendered name as the string
        // LITERAL codegen emitted (rc sentinel, never freed), returned as-is
        // like bz_fnval_obj_tostring returns its descriptor's name.
        void* n = ((void**)desc)[2];
        if (n) return n;
    }
    static const char name[] = "System.Collections.Generic.Array";
    return bz_make_string(name, (int64_t)(sizeof(name) - 1));
}
static void* bz_sb_obj_tostring(void* o) {
    // fix #7243 (spec §4.6 / stdlib §3.1, v0.344): render the builder's
    // CONTENT — its code points, at the width the content's largest code
    // point requires. This used to call the legacy byte-level
    // `bz_strbuilder_to_string` and then `bz_make_string`, a width-1
    // constructor that takes no width, so the width was dropped on the floor:
    // "日" (U+65E5, stored as two bytes at width 2) came back as the TWO code
    // points 229 and 101, while the builder's own ToString returned the ONE
    // code point 26085 — the two routes of one operation disagreed (§8.5 makes
    // them the same operation). See bz_strbuilder_to_string_obj.
    return bz_strbuilder_to_string_obj(o);
}
static void* bz_mutex_obj_tostring(void*) {
    static const char name[] = "System.Threading.Mutex";
    return bz_make_string(name, (int64_t)(sizeof(name) - 1));
}
static void* bz_cts_obj_tostring(void*) {
    static const char name[] = "System.Threading.CancellationTokenSource";
    return bz_make_string(name, (int64_t)(sizeof(name) - 1));
}
static bool bz_builtin_obj_equals(void* a, void* b) { return a == b; }
static int32_t bz_builtin_obj_hash(void* o) { return bz_obj_identity_hash(o); }

extern "C" void* bz_array_desc[2] = { (void*)bz_array_desc, nullptr };
extern "C" void* bz_array_vtable[6] = {
    (void*)bz_array_desc, (void*)bz_builtin_itmap,
    (void*)bz_array_obj_dispose, (void*)bz_array_obj_tostring,
    (void*)bz_builtin_obj_equals, (void*)bz_builtin_obj_hash,
};
extern "C" void* bz_sb_desc[2] = { (void*)bz_sb_desc, nullptr };
extern "C" void* bz_sb_vtable[6] = {
    (void*)bz_sb_desc, (void*)bz_builtin_itmap,
    (void*)bz_sb_obj_dispose, (void*)bz_sb_obj_tostring,
    (void*)bz_builtin_obj_equals, (void*)bz_builtin_obj_hash,
};
extern "C" void* bz_mutex_desc[2] = { (void*)bz_mutex_desc, nullptr };
extern "C" void* bz_mutex_vtable[6] = {
    (void*)bz_mutex_desc, (void*)bz_builtin_itmap,
    (void*)bz_mutex_obj_dispose, (void*)bz_mutex_obj_tostring,
    (void*)bz_builtin_obj_equals, (void*)bz_builtin_obj_hash,
};

// fix #7554 (§8.7 / §5.1, v0.350): CancellationTokenSource, the Mutex shape.
extern "C" void* bz_cts_desc[2] = { (void*)bz_cts_desc, nullptr };
extern "C" void* bz_cts_vtable[6] = {
    (void*)bz_cts_desc, (void*)bz_builtin_itmap,
    (void*)bz_cts_obj_dispose, (void*)bz_cts_obj_tostring,
    (void*)bz_builtin_obj_equals, (void*)bz_builtin_obj_hash,
};

// fix #8000 (§12.7 / §19.3 / §8.2 / §8.5, v0.355): the remaining
// declaration-less built-in CLASSES that reach `Object` — Stopwatch (stdlib
// §8.1), Random (stdlib §2.7), FileStream (stdlib §7.2), Lock / Semaphore /
// SemaphoreToken (stdlib §6.2 / §6.3) and TaskScope (stdlib §6.10) — get the
// same runtime-owned tag, in the same slot layout, so `o is Stopwatch` at an
// `Object` carrier is answered by the ordinary descriptor walk (§8.2: the
// runtime type identity is fixed at allocation) instead of being dropped.
// Each handle now opens with its vtable word; codegen never reads their
// fields, so the word is runtime-internal. Slot 2 is the CLASS-protocol
// Dispose of each (releases the contents, leaves the handle for the caller's
// reclaim step — the Mutex / CTS contract above); slot 3 is §8.5's class
// default, the type's qualified name (none of the seven declares a
// `ToString` of its own in the stdlib).
#define BZ_BUILTIN_TYPENAME_TOSTRING(fn, qname)                              \
    static void* fn(void*) {                                                 \
        static const char name[] = qname;                                    \
        return bz_make_string(name, (int64_t)(sizeof(name) - 1));            \
    }
BZ_BUILTIN_TYPENAME_TOSTRING(bz_stopwatch_obj_tostring, "System.Diagnostics.Stopwatch")
BZ_BUILTIN_TYPENAME_TOSTRING(bz_random_obj_tostring, "System.Random")
BZ_BUILTIN_TYPENAME_TOSTRING(bz_filestream_obj_tostring, "System.IO.FileStream")
BZ_BUILTIN_TYPENAME_TOSTRING(bz_lock_obj_tostring, "System.Threading.Lock")
BZ_BUILTIN_TYPENAME_TOSTRING(bz_semaphore_obj_tostring, "System.Threading.Semaphore")
BZ_BUILTIN_TYPENAME_TOSTRING(bz_semtoken_obj_tostring, "System.Threading.SemaphoreToken")
BZ_BUILTIN_TYPENAME_TOSTRING(bz_task_scope_obj_tostring, "System.Threading.TaskScope")
// fix #8533: the two shared-ownership handles (stdlib §2.16), see below.
BZ_BUILTIN_TYPENAME_TOSTRING(bz_shared_obj_tostring, "System.Shared")
BZ_BUILTIN_TYPENAME_TOSTRING(bz_weak_obj_tostring, "System.Weak")
BZ_BUILTIN_TYPENAME_TOSTRING(bz_subscription_obj_tostring, "System.Subscription")
#undef BZ_BUILTIN_TYPENAME_TOSTRING

// Stopwatch and Random hold no resource: their class-protocol Dispose has
// nothing to release (the reclaim step frees the calloc'd/malloc'd cell).
static void bz_plain_obj_dispose(void*) {}

#define BZ_BUILTIN_TAG(prefix, disposeFn, toStringFn)                        \
    extern "C" void* prefix##_desc[2] = { (void*)prefix##_desc, nullptr };   \
    extern "C" void* prefix##_vtable[6] = {                                  \
        (void*)prefix##_desc, (void*)bz_builtin_itmap,                       \
        (void*)disposeFn, (void*)toStringFn,                                 \
        (void*)bz_builtin_obj_equals, (void*)bz_builtin_obj_hash,            \
    };
BZ_BUILTIN_TAG(bz_stopwatch, bz_plain_obj_dispose, bz_stopwatch_obj_tostring)
BZ_BUILTIN_TAG(bz_random, bz_plain_obj_dispose, bz_random_obj_tostring)
BZ_BUILTIN_TAG(bz_filestream, bz_filestream_obj_dispose, bz_filestream_obj_tostring)
BZ_BUILTIN_TAG(bz_lock, bz_lock_obj_dispose, bz_lock_obj_tostring)
BZ_BUILTIN_TAG(bz_semaphore, bz_semaphore_obj_dispose, bz_semaphore_obj_tostring)
BZ_BUILTIN_TAG(bz_semtoken, bz_semtoken_obj_dispose, bz_semtoken_obj_tostring)
BZ_BUILTIN_TAG(bz_task_scope, bz_task_scope_obj_dispose, bz_task_scope_obj_tostring)

// fix #10521 (§26.5 rule 2, §2, §12, §8.1, §8.5, §8.7, stdlib §2.1 / §7.4,
// v0.361): the CONSOLE STREAM classes' `Object` view — the runtime-owned
// OBJECT each standard stream denotes.
//
// stdlib §7.4 declares `public abstract class TextReader` and
// `public abstract class TextWriter` — the two console-stream classes.
//
// stdlib §2.1 declares the three standard-stream properties: `In` a
// `TextReader` and `Out` / `Error` `TextWriter`s — so §2 ("every type
// derives from `Object`") and §12 ("if no base class is specified, the
// implicit base is `Object`") make `Object` a BASE TYPE of a console-stream
// receiver, and §26.5 rule 2 searches "extension blocks on `x`'s type, base
// types, or implemented interfaces" — so an `extension Object` block IS a
// candidate for `Console.Out` / `Console.In` / `Console.Error`.
//
// WHY AN OBJECT IS NEEDED AT ALL. A console-stream VALUE is the i32
// standard-stream DESCRIPTOR (codegen's `lowerTypeRef` answers `i32` for
// `TextWriter`), NOT a heap object reference — so the callee's `this: Object`
// (an object pointer, §8.1) had nothing to carry, and the compiler drew that
// line for the dictionary / set / linked-list families and the collection
// INTERFACE heads (#7822: "their `Object` view reads freed or foreign
// memory"). THIS runtime gives each stream an OBJECT, and that object IS the
// stream's `Object` view: the ordinary vtable dispatch reaches it, exactly the
// `Random` shape (§2.7) and the `Stream` shape (#10513).
//
// THE OBJECT IS A SINGLETON, and it must be: stdlib §2.1 / §7.4 admit exactly
// ONE `TextReader` instance ("`TextReader` has no concrete subclass in this
// library: its one instance is `Console.In`") and exactly the two
// `TextWriter`s `Console.Out` / `Console.Error`. So the descriptor decides
// WHICH object, and the object is the same one every time — `Console.Out` is
// ONE value, so `Console.Out` and a `TextWriter` local holding it are the same
// object, and `Equals` (reference equality, §8.3) says so.
//
// THE LAYOUT is the class-slot layout every other runtime-owned tag uses: word
// 0 is the vtable pointer, and the vtable's slot 0 is the descriptor — so the
// ordinary descriptor walk (`emitIsA`) answers `o is TextWriter` by address,
// like `bz_sb_desc` / `bz_mutex_desc` do.
//
// SLOT 2 (the CLASS-protocol Dispose) is a NO-OP: the object is static
// storage, so there is nothing to release and nothing to free — the reclaim
// step must never reach it. Slot 3 is §8.5's class default, the type's
// QUALIFIED NAME ("System.IO.TextWriter" / "System.IO.TextReader") — none of
// the two declares a `ToString` of its own in the stdlib.
static void* bz_textwriter_obj_tostring(void*) {
    static const char name[] = "System.IO.TextWriter";
    return bz_make_string(name, (int64_t)(sizeof(name) - 1));
}
static void* bz_textreader_obj_tostring(void*) {
    static const char name[] = "System.IO.TextReader";
    return bz_make_string(name, (int64_t)(sizeof(name) - 1));
}

extern "C" void* bz_textwriter_desc[2] = { (void*)bz_textwriter_desc, nullptr };
extern "C" void* bz_textwriter_vtable[6] = {
    (void*)bz_textwriter_desc, (void*)bz_builtin_itmap,
    (void*)bz_plain_obj_dispose, (void*)bz_textwriter_obj_tostring,
    (void*)bz_builtin_obj_equals, (void*)bz_builtin_obj_hash,
};
extern "C" void* bz_textreader_desc[2] = { (void*)bz_textreader_desc, nullptr };
extern "C" void* bz_textreader_vtable[6] = {
    (void*)bz_textreader_desc, (void*)bz_builtin_itmap,
    (void*)bz_plain_obj_dispose, (void*)bz_textreader_obj_tostring,
    (void*)bz_builtin_obj_equals, (void*)bz_builtin_obj_hash,
};

// The console-stream OBJECT: word 0 is the vtable pointer (the class slot),
// word 1 is the standard-stream descriptor the object denotes.
struct bz_console_stream_t {
    void*   vtable;  // bz_textwriter_vtable / bz_textreader_vtable
    int32_t fd;      // 0 = standard input, 1 = standard output, 2 = standard error
};

// The THREE streams stdlib §2.1 declares. The vtable pointers are
// link-time constants, so the initializers are CONSTANT initializations — the
// objects are ready before any user code runs, and no static-init order
// question arises.
static bz_console_stream_t g_console_in    = { (void*)bz_textreader_vtable, 0 };
static bz_console_stream_t g_console_out   = { (void*)bz_textwriter_vtable, 1 };
static bz_console_stream_t g_console_error = { (void*)bz_textwriter_vtable, 2 };

// fix #10521 (§26.5 rule 2, §8.1, §8.5, stdlib §2.1 / §7.4, v0.361): the
// console stream's `Object` VIEW — the singleton object the stream denotes.
//
// `fd` is the standard-stream descriptor the receiver's VALUE holds (1 for
// `Console.Out`, 2 for `Console.Error`, 0 for `Console.In`); `kind` is 0 for a
// `TextReader` receiver and 1 for a `TextWriter` receiver (the class the
// receiver's static type names — stdlib §2.1's declaration).
//
// The object is BORROWED by the callee (§26.7: the receiver position of an
// extension is borrow-erasing), so it is NOT freed here: it is static
// storage that outlives the program.
extern "C" void* bz_console_stream_object(int32_t fd, int32_t kind) {
    if (kind == 0) return &g_console_in;
    if (fd == 2) return &g_console_error;
    return &g_console_out;
}

// fix #8533 (§28.4 step 2 / §28.5 / §28.11 / §28.13, stdlib §2.10 / §2.16 /
// §4.6-§4.10, v0.357): the built-in classes that reach an `IDisposable` slot
// and still had NO vtable word — the `Shared<T>` / `Weak<T>` handles and the
// two remaining collection backings, `bz_dict_t` (Dictionary,
// OwningDictionary, SortedDictionary and the dict-backed Set / SortedSet) and
// `bz_llist_t` (LinkedList, OwningLinkedList).
//
// Every one of them is a class, hence `IDisposable` (stdlib §2.10: "Every
// class implicitly implements `IDisposable`"), so §5.1 admits
// it at an `IDisposable` slot representation-preservingly, and an OWNED such
// slot — an `owned d: IDisposable` parameter (§28.1), an `owned F:
// IDisposable?` field (§28.4 step 2), an `OwningArray<IDisposable>` element
// (§28.11) — discharges its value by the class protocol: "runtime dispatch
// resolves disposal to the underlying class's `Dispose()`" (§28.5), i.e. the
// word-0 vtable's slot 2, then a reclaim that frees the block. On these four
// that read a control block's `value`, a bucket pointer or a list head as a
// vtable (MEASURED under ASan: heap-buffer-overflow for the two handles, SEGV
// for the two backings). The remedy is #6776's and #8000's: the block opens
// with a runtime-owned vtable in the class slot layout, so the existing
// dispatch reaches the value's real disposal.
//
// Slot 2 follows the CLASS protocol (see above): it releases the contents and
// leaves the block for the caller's reclaim step.
//   * a handle gives its count back (bz_shared_obj_dispose /
//     bz_weak_obj_dispose, bezel_runtime_shared_weak.cpp);
//   * a backing runs the element / value / key disposers RECORDED IN ITS
//     HEADER at construction (bz_dict_set_dyn_disposers /
//     bz_llist_set_dyn_disposer, bezel_runtime_collections.cpp) — the erased
//     slot cannot name them, exactly the reason #2608 records an array's.
// Slot 3 is §8.5's default, the type's qualified name: the head alone for a
// handle, the full instantiation name codegen stamps at construction for a
// backing (the head alone for one the runtime itself produced).
// The typed release paths (bz_shared_release, bz_weak_release, bz_dict_free,
// bz_llist_free) free the block themselves and are unchanged.
BZ_BUILTIN_TAG(bz_shared, bz_shared_obj_dispose, bz_shared_obj_tostring)
BZ_BUILTIN_TAG(bz_weak, bz_weak_obj_dispose, bz_weak_obj_tostring)
BZ_BUILTIN_TAG(bz_dict, bz_dict_obj_dispose, bz_dict_obj_tostring)
BZ_BUILTIN_TAG(bz_llist, bz_llist_obj_dispose, bz_llist_obj_tostring)
// ... and the event source (`EventSource<T>` / `AsyncEventSource<T>` /
// `SharedEventSource<T>`, stdlib §6.5 — classes, so `IDisposable` by stdlib
// §2.10 — one runtime representation): slot 2 releases the handler list
// (bezel_runtime_events.cpp), slot 3 is the name stamped at the `new`.
BZ_BUILTIN_TAG(bz_event_source, bz_event_source_obj_dispose,
               bz_event_source_obj_tostring)
// ... and the atomic cell (`Atomic<T>` / `AtomicInteger<T>`, stdlib §6.4 —
// classes likewise — one runtime representation): a cell owns only its
// block, so slot 2 just records the disposal (bezel_runtime_sync.cpp).
BZ_BUILTIN_TAG(bz_atomic, bz_atomic_obj_dispose, bz_atomic_obj_tostring)
// ... and the serializers and deserializers (stdlib §2.15: `BinarySerializer`
// / `JsonSerializer` share bz_binser_t, `BinaryDeserializer` /
// `JsonDeserializer` share bz_binder_t): slot 2 releases the buffers and
// tables (bezel_runtime_serialization.cpp).
BZ_BUILTIN_TAG(bz_binser, bz_binser_obj_dispose, bz_binser_obj_tostring)
BZ_BUILTIN_TAG(bz_binder, bz_binder_obj_dispose, bz_binder_obj_tostring)
// ... and the `Subscription` (stdlib §2.11) an event `Subscribe` or a
// `CancellationToken.Register` returns: slot 2 unsubscribes
// (bezel_runtime_events.cpp).
BZ_BUILTIN_TAG(bz_subscription, bz_subscription_obj_dispose,
               bz_subscription_obj_tostring)
// fix #8608 (§28.5 / §28.11 / §30.15, v0.357): the last header-less classes
// #8533 left — `Channel<T>`, `ChannelSender<T>` (stdlib §6.9) and the
// completion sources `TaskCompletionSource` / `TaskCompletionSource<T>` /
// `OwningTaskCompletionSource<T>` (stdlib §6.6, one representation). A
// channel's refcounted core outlives its handle while a sender holds it, so
// the Channel<T> value is now a handle in front of the core (the #8000
// Semaphore split); slot 2 of each runs the typed release short of freeing
// the block (bezel_runtime_concurrency.cpp).
BZ_BUILTIN_TAG(bz_channel, bz_channel_obj_dispose, bz_channel_obj_tostring)
BZ_BUILTIN_TAG(bz_channel_sender, bz_channel_sender_obj_dispose,
               bz_channel_sender_obj_tostring)
BZ_BUILTIN_TAG(bz_tcs, bz_tcs_obj_dispose, bz_tcs_obj_tostring)
#undef BZ_BUILTIN_TAG

static inline bool bz_word0_is_builtin_vtable(void* word0) {
    return word0 == (void*)bz_array_vtable || word0 == (void*)bz_sb_vtable ||
           word0 == (void*)bz_mutex_vtable || word0 == (void*)bz_cts_vtable ||
           // fix #8000: the seven tags above.
           word0 == (void*)bz_stopwatch_vtable ||
           word0 == (void*)bz_random_vtable ||
           word0 == (void*)bz_filestream_vtable ||
           word0 == (void*)bz_lock_vtable ||
           word0 == (void*)bz_semaphore_vtable ||
           word0 == (void*)bz_semtoken_vtable ||
           word0 == (void*)bz_task_scope_vtable ||
           // fix #8533: the nine tags above.
           word0 == (void*)bz_shared_vtable ||
           word0 == (void*)bz_weak_vtable ||
           word0 == (void*)bz_dict_vtable ||
           word0 == (void*)bz_llist_vtable ||
           word0 == (void*)bz_event_source_vtable ||
           word0 == (void*)bz_atomic_vtable ||
           word0 == (void*)bz_binser_vtable ||
           word0 == (void*)bz_binder_vtable ||
           word0 == (void*)bz_subscription_vtable ||
           // fix #8608: the three tags above.
           word0 == (void*)bz_channel_vtable ||
           word0 == (void*)bz_channel_sender_vtable ||
           word0 == (void*)bz_tcs_vtable ||
           // fix #10521 (§26.5 rule 2, §8.1, §8.5, stdlib §2.1 / §7.4,
           // v0.361): the CONSOLE STREAM classes' tags. The standard
           // streams' `Object` view is a runtime-owned singleton whose class
           // slot carries one of these, so it must answer "a tagged built-in"
           // here — otherwise `bz_obj_is_string` reads it as a STRING (a
           // string's word 0 is a DATA pointer, not a vtable), and the
           // string retain / release pair then writes the refcount into the
           // singleton's own second word and frees static storage at exit.
           word0 == (void*)bz_textwriter_vtable ||
           word0 == (void*)bz_textreader_vtable;
}

// fix #6776: codegen's hooks onto the tags above. `bz_sb_tag` retags the
// bz_array_t a `new StringBuilder` allocates (word 0 := bz_sb_vtable);
// `bz_array_set_type_desc` stamps the per-instantiation descriptor into word
// 1 at a construction site whose static type is known; `bz_array_inst_desc`
// reads it back for `o is Array<int>` — null for a non-array (including a
// StringBuilder, a string or a class instance) and for an unstamped array.
extern "C" void bz_sb_tag(void* arr) {
    if (arr) ((bz_array_t*)arr)->vtable = (void*)bz_sb_vtable;
}
extern "C" void bz_array_set_type_desc(void* arr, void* desc) {
    if (!arr) return;
    void* word0;
    memcpy(&word0, arr, sizeof(void*));
    if (word0 != (void*)bz_array_vtable) return;  // only a bz_array_t has the slot
    ((bz_array_t*)arr)->type_desc = desc;
}
// fix #6891 (§8.5, §12.7, v0.340): codegen's call-site stamp for an array a
// RUNTIME producer allocated (String.Split, a lazy ToArray, readers, ...):
// set the descriptor only when the array carries none, so an array that
// already holds its instantiation tag is never overwritten.
extern "C" void bz_array_stamp_if_unset(void* arr, void* desc) {
    if (!arr) return;
    void* word0;
    memcpy(&word0, arr, sizeof(void*));
    if (word0 != (void*)bz_array_vtable) return;
    if (!((bz_array_t*)arr)->type_desc) ((bz_array_t*)arr)->type_desc = desc;
}
extern "C" void* bz_array_inst_desc(void* o) {
    if (!o) return nullptr;
    void* word0;
    memcpy(&word0, o, sizeof(void*));
    if (word0 != (void*)bz_array_vtable) return nullptr;
    return ((bz_array_t*)o)->type_desc;
}

// §8.6 / §12.7 (#417): is the Object-typed value `obj` a string? A string in an
// Object slot is a bare bz_string* (word 0 = char* data); a class / boxed value
// / built-in exception has a vtable pointer at word 0. `vtable_table` is the
// null-terminated array codegen emits listing every vtable/box-vtable global.
// `obj` is a string iff it is non-null and its first word is NOT one of those
// vtables, nor one of the runtime's own (bz_fnval_vtable and the built-in
// vtables bz_word0_is_builtin_vtable lists — #6776's three, and since #8533
// the Shared / Weak handle, LinkedList and hash-table ones). (Runtime-internal
// vtables — IEnumerator state machines — are never stored in a plain Object
// slot, so omitting them from the table is sound. A built-in that still has
// NO word-0 vtable falls through to "string" here; that residual is tracked
// separately.)
//
// fix #10261 (§12.7, §8.6, §2.8.3, v0.361): the module's table lists only the
// vtables THAT MODULE can name. A class a LATER module defines is not among
// them, so an exporter asked this about an instance of one -- the value a
// dispatched slot hands back to it -- answered "a string", and
// `Console.WriteLine(o)` / `o.ToString()` / `o is string` there read the
// instance as `{data, len, width}`. The program-wide vtable index
// (bz_program_vtables, below) is asked first: a vtable of ANY module is not a
// string. The module's table is still consulted after it, so nothing that
// answered "not a string" before answers "a string" now.
static const std::vector<uintptr_t>* bz_program_vtables();

extern "C" int32_t bz_obj_is_string(void* obj, void** vtable_table) {
    if (!obj) return 0;
    void* word0;
    memcpy(&word0, obj, sizeof(void*));  // obj's first word (vtable or data ptr)
    // fix #5978 (§8.1 / §12.7, v0.338): a function value at `Object` presents
    // the runtime's own vtable (BZ_CLOSURE_OBJVIEW_OFFSET), which no module's
    // table lists. Before this it was a bare closure cell whose word 0 is a
    // code pointer, so it was answered "string" here.
    if (word0 == (void*)bz_fnval_vtable) return 0;
    // fix #6776: likewise the runtime-owned built-in vtables (see above).
    if (bz_word0_is_builtin_vtable(word0)) return 0;
    if (const std::vector<uintptr_t>* all = bz_program_vtables())
        if (std::binary_search(all->begin(), all->end(), (uintptr_t)word0))
            return 0;                    // a vtable of some module (#10261)
    if (vtable_table) {
        for (void** p = vtable_table; *p != nullptr; ++p)
            if (*p == word0) return 0;   // a known vtable → not a string
    }
    return 1;                            // not a vtable → a string
}

// fix #6776: is `obj` one of the built-ins tagged above (word 0 is
// bz_array_vtable / bz_sb_vtable / bz_mutex_vtable, or since #7554
// bz_cts_vtable)? The owned-field and
// collection-interface disposal sites split "user class instance" (slot-2
// Dispose + reclaim) from "array-backed built-in" (the typed free with the
// STATIC element policy, which the header's `elem_disposer` does not carry
// for a borrowing `Array<string>`); before #6776 that split was
// `bz_obj_is_string == 0` alone, because an untagged bz_array_t answered
// "string". A tagged one answers "not a string" now, so those sites AND this
// test to keep the built-in on its typed arm. Returns 1 (tagged built-in) /
// 0 (anything else, including null).
extern "C" int32_t bz_obj_is_tagged_builtin(void* obj) {
    if (!obj) return 0;
    void* word0;
    memcpy(&word0, obj, sizeof(void*));
    return bz_word0_is_builtin_vtable(word0) ? 1 : 0;
}

// ---------------------------------------------------------------------------
// §8.3 (v0.204, #2055): assigned identity hashes.
//
// The class-default `GetHashCode` and the box-default identity hash draw their
// value from a per-domain deterministic counter (assigned on first request,
// stored with the object thereafter), NOT from the object's storage address.
// The two invariants this upholds vs the prior `trunc(ptrToInt(obj))` lowering:
//   • Cross-run determinism (§30.13): given a fixed program in a single
//     domain with no world reads, the order in which objects' hashes are
//     first requested is identical across runs, so the assigned values are
//     identical — the runtime is no longer surfacing ASLR / heap-layout
//     entropy through GetHashCode.
//   • No-address invariant (§32.12): identity hash codes never expose
//     addresses, extending the §32.12 no-object-address invariant through
//     the hash surface.
//
// STORAGE: a process-wide side-table keyed by object pointer. This is the
// syncblock-style option the spec names ("per-object metadata word or side
// table"); it satisfies "objects never hashed pay nothing" — no per-object
// metadata word is added to the layout. Within a single run the value stored
// for a given pointer is stable (looked up, not recomputed); across the run
// boundary the table is empty (zero-initialized static storage), so cross-run
// determinism holds. Pointer-reuse after free is not a concern for the spec
// contract because the freed object is unreachable by the time its address is
// reused, so no live pair of objects ever shares a stored hash.
//
// REAP ON FREE (#2058, memory-efficiency hardening of #2055): the side-table
// maps object pointer → assigned hash and would otherwise grow without bound
// for a long-running service that hashes many transient objects (every hashed
// object's entry persists after the object is freed). The fix reaps an entry
// at the object's free site: `bz_obj_identity_hash_forget(obj)` is emitted by
// codegen at every owned-class reclaim (emitDisposeAndReclaim, immediately
// before the heap free in both release and §28.2 checked-disposal modes) and
// is called directly by `bz_box_release` at the last drop of a box wrapper —
// the two object kinds whose default `GetHashCode` reaches this helper. The
// per-domain counter is NOT touched by the reap, so the deterministic counter
// sequence is unchanged: only the freed object's side-table entry goes away,
// and with it the only thing the freed object could still answer about itself.
// Reaping is a pure memory-efficiency optimization — semantically the freed
// object is unreachable, so no live program behavior depends on its entry.
//
// Soundness: the reap runs WHILE THE OBJECT IS STILL LIVE (immediately before
// the heap free), so erasing its side-table entry cannot read freed memory.
// `std::unordered_map::erase` is a no-op on a missing key, so calling forget
// on an object that was never hashed (the common case — most freed objects are
// never hashed) costs only the mutex lock + a failed find. The erase is under
// the SAME `g_identity_hashes_mtx` that guards lookup and assignment, so the
// reap is atomic w.r.t. concurrent hashing on another thread.
//
// COUNTERS: per-domain (bz_domain_t::identity_hash_seq) when a domain is
// active on the calling thread, falling back to g_startup_thread_hash_seq
// (the startup/shutdown thread's own sequence, §30.13) when g_current_domain
// is null. fetch_add under the side-table lock makes assignment atomic and
// preserves the first-request order even under concurrent hashing within a
// domain (domain run-to-completion serializes continuations anyway, §24).
// ---------------------------------------------------------------------------
static std::unordered_map<void*, int32_t> g_identity_hashes;
static std::mutex                         g_identity_hashes_mtx;
static std::atomic<uint64_t>              g_startup_thread_hash_seq{0};

extern "C" int32_t bz_obj_identity_hash(void* obj) {
    if (!obj) return 0;
    std::lock_guard<std::mutex> lk(g_identity_hashes_mtx);
    auto it = g_identity_hashes.find(obj);
    if (it != g_identity_hashes.end()) return it->second;
    // First request for this object: draw the next value from the active
    // domain's sequence, or the startup/shutdown-thread sequence when no
    // domain is active. Counters are 1-based (0 is reserved for the null
    // object's hash above).
    uint64_t next;
    if (g_current_domain) {
        next = g_current_domain->identity_hash_seq.fetch_add(
                    1, std::memory_order_relaxed) + 1;
    } else {
        next = g_startup_thread_hash_seq.fetch_add(
                    1, std::memory_order_relaxed) + 1;
    }
    // int32 truncation: a 32-bit hash matches the §8.3 signature
    // `GetHashCode(): int` and the i32 storage used by hash-based collections.
    // Collisions across 2^31 distinct hashed objects in one run are acceptable
    // per the hash invariant (a.Equals(b) ⇒ same hash; converse not required).
    int32_t h = static_cast<int32_t>(next & 0x7fffffffu);
    g_identity_hashes[obj] = h;
    return h;
}

// §8.3 / #2058: reap the side-table entry for `obj` at its free site. Called
// by codegen at every owned-class reclaim (emitDisposeAndReclaim, immediately
// before the heap free) and by `bz_box_release` at the last drop of a box —
// the two object kinds whose default `GetHashCode` reaches
// `bz_obj_identity_hash`. Bounds side-table growth for long-running services
// that hash many transient objects. Determinism is preserved: the per-domain
// counter is untouched, only the freed object's entry is removed (and the
// freed object is unreachable, so no live behavior depends on it). A no-op on
// null and on objects that were never hashed (the common case).
extern "C" void bz_obj_identity_hash_forget(void* obj) {
    if (!obj) return;
    std::lock_guard<std::mutex> lk(g_identity_hashes_mtx);
    g_identity_hashes.erase(obj);
}

// §8.3 / #2058: test/debug accessor — the number of live entries currently in
// the identity-hash side-table. Used by the regression test for #2058 to
// assert the table is BOUNDED after many alloc+hash+free cycles (it stays
// small — the live-object count — rather than growing to the cycle count).
// Harmless in production (reads size() under the lock); never called by
// generated code.
extern "C" int32_t bz_identity_hash_table_size(void) {
    std::lock_guard<std::mutex> lk(g_identity_hashes_mtx);
    return static_cast<int32_t>(g_identity_hashes.size());
}

// ---------------------------------------------------------------------------
// Closure-cell reference counting (§27.5 / §28.9, issue #422 closures
// increment; issue #672 typed env-disposer foundation; #4475 dispose flag).
//
// Function-typed values (lambda closures — capturing or not — and method
// references) are RUNTIME-MANAGED (§28.9): "Runtime management governs the
// function value itself — the heap-allocated closure object that backs the
// function value." Codegen lowers each such value to a heap cell laid out as
//   { void* fn      (off  0),
//     void* env     (off  8),
//     int64_t rc    (off 16),
//     void* envdtor (off 24),
//     int64_t kind  (off 32),
//     int8_t disposed (off 40),
//     int8_t hashed (off 41),
//     uint8_t slot_lent (off 42), uint8_t slot_owed (off 43),
//     uint32_t slot_extra (off 44),   // #9543 lane A: the dictionary value
//                                     // slot's give-back
//     void* vtable  (off 48),     // #5978: the object view's header —
//     void* sig     (off 56) }    //   `bz_fnval_vtable` + formed-type descriptor
//   = 64 bytes.
// `fn` is the function/thunk pointer; `env` is null (non-capturing / static
// method reference) or points at a separately-allocated env block holding the
// capture pointers. The rc was appended AFTER env so fn (off 0) and env (off 8)
// keep their offsets: every codegen call site loads fn at offset 0 and env at
// GEP index 1, both unmoved. `kind` (off 32, §27.7.1 / #1544) tags the
// function-value equality rule (see bezel_runtime_internal.hpp's BZ_FVK_*
// constants); retain/release never read it. `disposed` (off 40, #4475) is the
// §28.2 use-after-dispose flag: 0 by default (calloc zero-fill), set to 1 by
// bz_closure_mark_disposed on an explicit `c.Dispose()`. bz_closure_release
// reads it at last-drop: when 1, the cell is QUARANTINED instead of freed (a
// deliberate leak parallel to bz_array_mark_disposed), so a post-dispose
// invoke's guard can read the flag and throw DisposedAccessException instead
// of UAF-reading freed memory.
//
// #672 TYPED ENV-DISPOSER (foundation). `envdtor` (off 24) is a per-lambda
// typed disposal function emitted by codegen beside the trampoline. When
// non-null, bz_closure_release calls it as `envdtor(env)` at last-drop BEFORE
// freeing the env block. This lets the disposer release refcounted captures
// (strings, class references) that the lambda holds via a +1 retain (the
// follow-up activation lane). Foundation: all producers store envdtor = null
// (calloc zero-fill + explicit store); at null the behaviour is identical to
// the old 24-byte layout (back-compat for all existing closures).
//
// LEAF with respect to ownership (foundation state). Per §28.9, a closure does
// NOT own the values it captures: "Capturing an owned class-typed local does
// NOT transfer ownership into the closure ... The original `using var` (or
// other owned location) retains the disposal obligation." The §28.3 capture
// table likewise classifies every closure capture as a BORROW. So in the
// CURRENT state (envdtor = null) a closure cell holds only borrows; freeing it
// frees ONLY the cell and its env block — never a captured value's storage.
// When the activation lane lands (populating envdtor for retaining captures),
// the envdtor will call the appropriate release helpers for the +1-owned slots,
// and the over-release rule will be enforced: envdtor only releases what the
// retain at capture-site added, no more.
// Acyclic reference counting is sound in both states (null and populated).
//
// §28.9 / #439: the count is ATOMIC — a closure may be captured into an async
// frame (or passed to a worker that runs it) and released on a different thread
// (§30.13). A single __atomic_add_fetch / __atomic_sub_fetch (acq_rel) on the
// 8-byte-aligned rc word is the cheapest sound read-modify-write; the final
// decrement synchronizes-with prior releases before the env block + cell are
// freed.
//
// null is a no-op for both retain and release (a nullable `((...) -> ...)?`
// slot may hold null).

// Byte offset of the rc field inside the closure cell (after fn + env).
static const int64_t BZ_CLOSURE_RC_OFFSET = 16;
// Byte offset of the env pointer inside the closure cell (after fn).
// #672: byte offset of the envdtor pointer inside the closure cell (after rc).
static const int64_t BZ_CLOSURE_ENVDTOR_OFFSET = 24;
// #4475 (§28.2): byte offset of the disposed flag (after kind). Single byte
// is enough — the flag is binary. calloc zero-fill makes a fresh cell read
// as "not disposed" (0), which is the only safe default.
static const int64_t BZ_CLOSURE_DISPOSED_OFFSET = 40;

extern "C" void bz_closure_retain(void* c) {
    c = bz_closure_base(c);   // #5978: either view names the same cell
    if (!c) return;
    int64_t* rcp = (int64_t*)((uint8_t*)c + BZ_CLOSURE_RC_OFFSET);
    __atomic_add_fetch(rcp, 1, __ATOMIC_ACQ_REL);
}

extern "C" void bz_closure_release(void* c) {
    c = bz_closure_base(c);   // #5978: either view names the same cell
    if (!c) return;
    int64_t* rcp = (int64_t*)((uint8_t*)c + BZ_CLOSURE_RC_OFFSET);
    int64_t new_count = __atomic_sub_fetch(rcp, 1, __ATOMIC_ACQ_REL);
    if (new_count > 0)
        return;
    // fix #4547: an over-release (two releases for one reference — a defect
    // at the call site, e.g. #4540's racing releases) drives the count
    // negative. Report it HERE, at the release that first goes negative,
    // instead of falling through to a second free() below (see
    // bz_refcount_overrelease_fail's comment).
    if (new_count < 0)
        bz_refcount_overrelease_fail("closure");
    // Last reference gone.
    // #5978 / §8.3: reap the assigned identity hash of a cell that drew one
    // (bz_closure_value_hash sets the byte), as #2058 does for a class.
    int8_t hashed = 0;
    memcpy(&hashed, (uint8_t*)c + BZ_CLOSURE_HASHED_OFFSET, sizeof(int8_t));
    if (hashed) bz_obj_identity_hash_forget(c);
    void* env;
    memcpy(&env, (uint8_t*)c + BZ_CLOSURE_ENV_OFFSET, sizeof(void*));
    // #672: invoke the typed env-disposer (if any) BEFORE freeing the env block.
    // Foundation: envdtor is always null today (calloc zero-fill; initClosureEnvdtor
    // stores null explicitly). When the capture-retain activation lane lands,
    // envdtor will be a per-lambda bz$lam$N$envdtor(ptr env) that releases the
    // +1-retained slots.  null check makes old and new paths identical when there
    // is nothing to dispose.  The envdtor is idempotent-safe: it runs exactly once
    // here, at the LAST release (rc == 0), so it can never double-release.
    void* envdtor_fn;
    memcpy(&envdtor_fn, (uint8_t*)c + BZ_CLOSURE_ENVDTOR_OFFSET, sizeof(void*));
    if (envdtor_fn && env) {
        // Cast to void(*)(void*) — the envdtor ABI: takes the env pointer.
        typedef void (*envdtor_t)(void*);
        ((envdtor_t)envdtor_fn)(env);
    }
    // #4475 (§28.2): if the closure was EXPLICITLY DISPOSED (codegen emits
    // bz_closure_mark_disposed under --checked-disposal on `c.Dispose()`),
    // the disposed flag is 1. The cell must stay alive (quarantined) so the
    // closure-invoke guard can read the flag and throw DisposedAccessException
    // instead of UAF-reading a freed cell at fn (offset 0). free the env block
    // (it is uniquely owned) but NOT the cell. Outside --checked-disposal the
    // flag is never written, so the legacy free-on-last-drop path is unchanged
    // and calloc's zero-fill keeps the byte at 0.
    int8_t disposed = 0;
    memcpy(&disposed, (uint8_t*)c + BZ_CLOSURE_DISPOSED_OFFSET, sizeof(int8_t));
    free(env);  // env is owned by this cell; release it either way.
    if (disposed) {
        // Quarantine: do NOT free(c). The cell becomes a deliberate leak
        // until the process exits (the same lifetime-end semantics as
        // bz_array_mark_disposed / bz_dict_mark_disposed). The disposed flag
        // is still readable, and the rc remains 0, so a future retain on the
        // same pointer would be unsound — but the codegen stops retaining
        // post-dispose (the `c.Dispose()` arm in --checked-disposal nulls
        // the slot after the mark, parallel to channel/semaphore, so any
        // second access goes through the same guard).
        return;
    }
    free(c);
}

// #9543 (§28.9 / §3.1, v0.361): retain / release the OCCUPANT of an
// `Object`-typed slot when it is a function value, and leave every other
// occupant alone.
//
// §3.1 has a function type "reach `Object` directly through the inheritance
// chain" (no box), so an `Object` slot that holds a function value holds the
// closure cell's OBJECT VIEW (BZ_CLOSURE_OBJVIEW_OFFSET), and that slot must
// hold a reference of its own to keep the cell alive (§28.9: "Runtime
// management governs the *function value itself*"). What an `Object` slot
// holds is known only at run time: a class instance, a string, a box or a
// built-in is not a closure, so these entries test the occupant first
// (null, then bz_obj_is_fnval) and touch nothing else. A wrong guess is a
// leak, never a release of a non-closure: the same rule codegen's inline
// `emitObjectSlotFnvalOp` follows.
//
// `bz_obj_fnval_release` is a `void(void*)` callback, so a container whose
// slot holds an `Object` can install it directly as its per-slot disposer
// (codegen's `fnSlotReleaseThunk(FnSlotSink::ObjectSlot)`). A function value
// passed at its FUNCTION type (the cell base) is not an `Object` occupant,
// and both entries leave it alone.
extern "C" void bz_obj_fnval_retain(void* o) {
    if (bz_obj_is_fnval(o)) bz_closure_retain(o);
}

extern "C" void bz_obj_fnval_release(void* o) {
    if (bz_obj_is_fnval(o)) bz_closure_release(o);
}

// #4475 (§28.2): mark a closure-typed value as disposed. Called by codegen
// BEFORE the explicit `c.Dispose()` release under --checked-disposal, so the
// release's last-drop path sees the flag and quarantines instead of freeing.
// Idempotent — repeated calls are no-ops. null is a no-op.
extern "C" void bz_closure_mark_disposed(void* c) {
    c = bz_closure_base(c);
    if (!c) return;
    int8_t one = 1;
    memcpy((uint8_t*)c + BZ_CLOSURE_DISPOSED_OFFSET, &one, sizeof(int8_t));
}

// #4475 (§28.2): read the per-instance disposed flag. Returns 0 for null
// (a null closure is never "disposed" — it never held anything). The codegen
// guard at the closure-invoke lower site calls this and throws
// DisposedAccessException on a nonzero return.
extern "C" int8_t bz_closure_is_disposed(void* c) {
    c = bz_closure_base(c);
    if (!c) return 0;
    int8_t d = 0;
    memcpy(&d, (uint8_t*)c + BZ_CLOSURE_DISPOSED_OFFSET, sizeof(int8_t));
    return d;
}

// ---------------------------------------------------------------------------
// Boxed value-type reference counting (§8.6 / §28.9, issue #422 boxes
// increment).
//
// When a VALUE type (record/enum/primitive/nullable value) is used where
// `Object` (or an interface it implements) is expected, codegen BOXES it
// (§8.6): a heap wrapper holds the value. Per §28.9 boxed value types are
// RUNTIME-MANAGED — "exempt from manual disposal," their memory reclaimed
// automatically. Codegen lowers each box to a cell laid out as
//   { void* vtable (off 0), int64_t rc (off 8), value-bytes (off 16) }.
// The vtable word at offset 0 is the boxable type's box vtable (its first slot
// is the type descriptor, so `is`/`as`/interface dispatch recognize the box
// uniformly with a class instance). The rc sits at the FIXED offset 8 — between
// the vtable word and the payload — so ONE runtime offset serves EVERY box no
// matter the boxed value's size; codegen's payload accessors advance past TWO
// words (offset 16). boxValue initializes rc to 1 (the producer's reference).
//
// THE PAYLOAD. The box owns what its value owns: a reference of its own on every
// string and function value in it, at any depth, taken where the box is made. A
// value type holds nothing else the box could own (§9.7: a class-typed field is
// a borrow). The last release gives them back through the box vtable's
// payload-owner slot, then frees the wrapper. The slot is null when the value
// holds none. A box whose function value captures a variable that refers to the
// box is a cycle, which §37.8 allows never to be reclaimed.
//
// SAFETY — never handed a class instance. A class instance coerced to `Object`
// (the #399 reference path) keeps its bare pointer: boxValue is NOT invoked, no
// box wrapper exists, and codegen's placement discriminator records the slot as
// non-box. For an initializer-only local that discriminator is the initializer's
// static producer kind; for a reassignable local (#2960) it is an i1 state bit
// updated from every statically-classifiable store. So bz_box_release is only
// ever called on a genuine box cell. It does NOT inspect the vtable or attempt to
// tell a box from a class instance at runtime — the box-vs-class distinction is
// resolved at the codegen producer/store site. A class instance's bytes
// ({ vtable, i8 disposed-flag@1, fields }) are therefore never read as an rc and
// never freed here.
//
// §28.9 / #439: the count is ATOMIC now that async lands — a boxed value may be
// captured into an async frame and released on a different thread than the one
// that retained it (§30.13). A single __atomic_add_fetch / __atomic_sub_fetch
// (acq_rel) on the 8-byte-aligned rc word is the cheapest sound read-modify-
// write; the final decrement synchronizes-with prior releases before the wrapper
// is freed.
//
// null is a no-op for both (a null T? boxes to a null Object reference, §8.6).

// Byte offset of the rc field inside the box cell (after the vtable word).
static const int64_t BZ_BOX_RC_OFFSET = 8;

// The box vtable's payload-owner slot, `void(void* box)` or null: past the six
// slots every vtable has. `Emitter::kBoxPayloadOwnerSlot` must agree.
static const int BZ_BOX_PAYLOAD_OWNER_SLOT = 6;

extern "C" void bz_box_retain(void* b) {
    if (!b) return;
    int64_t* rcp = (int64_t*)((uint8_t*)b + BZ_BOX_RC_OFFSET);
    __atomic_add_fetch(rcp, 1, __ATOMIC_ACQ_REL);
}

extern "C" void bz_box_release(void* b) {
    if (!b) return;
    int64_t* rcp = (int64_t*)((uint8_t*)b + BZ_BOX_RC_OFFSET);
    int64_t new_count = __atomic_sub_fetch(rcp, 1, __ATOMIC_ACQ_REL);
    if (new_count > 0)
        return;
    // fix #4547: an over-release (two releases for one reference — a defect
    // at the call site) drives the count negative. Report it HERE, at the
    // release that first goes negative, instead of falling through to a
    // second free() below (see bz_refcount_overrelease_fail's comment).
    if (new_count < 0)
        bz_refcount_overrelease_fail("box");
    // Last reference gone: give back what the payload owns, then free the
    // wrapper. Only a cell the runtime's own tests build has no vtable (#4547).
    if (void** vtable = *(void***)b)
        if (void* owner = vtable[BZ_BOX_PAYLOAD_OWNER_SLOT])
            ((void (*)(void*))owner)(b);
    // §8.3 / #2058: a box whose default GetHashCode was called has an entry in
    // the identity-hash side-table; reap it BEFORE the free so the table tracks
    // live objects, not all-time allocations. The box pointer is still valid
    // here (free is the next call), so the erase cannot read freed memory; a
    // never-hashed box is a cheap mutex lock + failed find.
    bz_obj_identity_hash_forget(b);
    free(b);
}

// fix #10219 (§28.9, §12.1, §8.6, v0.361): the box operations of a
// module whose box-returning method is DISPATCHED.
//
// §12.1 lets an `override` share its base's vtable slot, and the slot's
// declared type (`Object`, an interface) admits a box and a class reference
// alike. A reader that resolved the call to the base body believes the result
// is the +1 box that body mints (§8.6); when the dispatch reaches an override
// that returns a class reference, the reader's box operation lands on
// something that has no box count at offset 8 -- a class instance's
// disposed-flag word. The belief cannot be repaired statically (the override
// may be compiled in a LATER module, #10261), and a per-storage "is this a
// box" bit goes stale on the first storage nobody enumerated. So the VALUE is
// the bit: the reader's box operation asks the operand what it is, here,
// every time.
//
// THE GUARD REMOVES AN OPERATION ONLY ON PROOF that its operand is, right now,
// something that is not a box. What it cannot prove not to be a box it does
// not skip: it runs the operation, or reports.
//
//   null                              -> nothing;
//   word 0 is a vtable of the program:
//     slot 2 != the shared no-op      -> a class instance (its own Dispose, or
//                                        none; every box vtable installs the
//                                        shared no-op `bz$exDispose`): not
//                                        run;
//     slot 0 == the root descriptor   -> the `Object` root class, the one
//                                        class whose slot 2 is also the shared
//                                        no-op (`btd$Object` is one address
//                                        program-wide; the root VTABLE is one
//                                        per module): not run;
//     otherwise                       -> a box: the operation RUNS, unchanged
//                                        (and reports an over-release from
//                                        the count it reads, #4547);
//   bz_fnval_vtable, a tagged built-in -> a runtime object, not a box: not run;
//   word 0 is no vtable at all:
//     the operand is in the executable's static image -> a constant (a string
//                                        literal); a box is always on the
//                                        heap: not run;
//     it carries the live-string mark -> a heap string (see the LIVE-STRING
//                                        MARK in bezel_runtime_internal.hpp):
//                                        the STRING's operation runs instead
//                                        (below);
//     otherwise                       -> REPORTED: §28.9's over-release.
//
// A HEAP STRING GETS ITS OWN OPERATION. §28.9 makes a string runtime-managed
// like a box, and a method that returns one through an `Object`-typed slot
// hands its caller a reference to it, exactly as the base body hands over a
// reference to the box it mints. The reader's release of "the box" is that
// reference's release -- of the wrong kind. Not running it leaks the string
// (one per call); running it as written decrements the string's LENGTH word.
// So on a heap string the guard runs bz_string_retain / bz_string_release.
// (A literal's two operations do nothing, so nothing is run on one.)
//
// "A vtable of the program" is the part a module cannot answer alone: its
// `bz$vtable$table` lists what IT can name, and the class a dispatched slot
// hands back may be defined by a later module (#10261). So every object
// carries an INDEX of the vtables it defines in its `bz_vtables` section
// (emitObjectFile's VtableIndexPass), the linker concatenates that section
// over every object of the program and defines its bounds, and the question
// is membership in that index.
//
// fix #10261 (§12.1, §8.6, v0.361): the verdict is the same WHICHEVER module
// defines the class. An `override` in a later module hands the exporting
// module's reader an instance whose vtable the exporter's own table cannot
// name; the index can. bz_obj_is_string answers from the same index, so the
// exporter does not take that instance for a string either.
//
// THE REPORT. Every live box, class instance and runtime object starts with a
// vtable, and the two values that do not -- a string literal and a heap
// string -- are recognised above. What is left is not a live object: it is
// memory that has been freed, whose first word the allocator has since
// reused. A box operation on it is a release (or a retain) of a reference
// that is not there, and it is reported by the same
// bz_refcount_overrelease_fail("box") the unguarded release reaches when the
// count it reads says so. The unguarded operation would decrement whatever
// the allocator left at offset 8: under AddressSanitizer that is the dead
// box's zero count, and it reports; in a plain glibc build it is the
// allocator's own bookkeeping word, and it reports or silently writes into
// freed memory depending on that word's sign. The guard reports in both. It
// must never skip here: a box that was released once too often and freed
// looks exactly like this, and skipping its next release would hide the
// over-release instead of reporting it.
//
// WITHOUT A LINKED INDEX (the in-process JIT, where the weak bounds are null)
// the calling module's own table stands in, and it cannot tell "no vtable"
// from "a later module's box": there an unknown word 0 runs the operation,
// exactly as the unguarded call would.
//
// LIMITS. (1) The index is only as complete as the link: a box whose vtable is
// defined by an object that carries no `bz_vtables` section (one built by a
// compiler older than this fix) is not in it, and reaches the report unless
// the calling module's own table lists the vtable, which is consulted first.
// (2) A freed CLASS INSTANCE whose first word the allocator has NOT reused
// still reads as a class instance, and the operation is not run on it; the
// unguarded operation would have decremented its disposed-flag word. No box
// is involved either way. (3) The mark is seven bytes, so a freed block whose
// bytes 17..23 happen to hold it reads as a string.
// (4) REUSED MEMORY IS WHAT IT NOW IS. A box that was released once too often
// and freed, and whose block the allocator has since handed to a live class
// instance, is that instance to every test above, and the operation is not
// run on it (on a live heap string in that block the string's own operation
// runs). The unguarded operation would decrement the new object's word at
// offset 8: it reports when that word reads zero or less and silently
// corrupts the object otherwise. AddressSanitizer quarantines a freed block
// instead of reusing it, so under it the operand is still the dead box, and
// it is reported.
extern "C" {
extern void* __start_bz_vtables[] __attribute__((weak));
extern void* __stop_bz_vtables[] __attribute__((weak));
// The executable's static image: its ELF header and the end of its `.bss`
// (defined by every linker this compiler drives). Null when not linked in.
extern const char __ehdr_start[] __attribute__((weak));
extern const char _end[] __attribute__((weak));
}

// The program's vtables, sorted, read once from the linked index. Null when
// the program has no index. Entries are pointers to vtables; padding the
// linker inserts between two objects' contributions reads as null and is
// skipped, and a `linkonce_odr` vtable several objects kept is listed once
// per object (all the same address).
static const std::vector<uintptr_t>* bz_program_vtables() {
    static const std::vector<uintptr_t>* const sorted =
        []() -> const std::vector<uintptr_t>* {
            void** lo = __start_bz_vtables;
            void** hi = __stop_bz_vtables;
            if ((uintptr_t)lo == 0 || (uintptr_t)hi == 0) return nullptr;
            auto* v = new std::vector<uintptr_t>();
            for (void** p = lo; (uintptr_t)p < (uintptr_t)hi; ++p)
                if (*p) v->push_back((uintptr_t)*p);
            std::sort(v->begin(), v->end());
            v->erase(std::unique(v->begin(), v->end()), v->end());
            return v;
        }();
    return sorted;
}

static bool bz_vtable_table_lists(void** vtable_table, uintptr_t word0) {
    if (vtable_table)
        for (void** p = vtable_table; *p != nullptr; ++p)
            if ((uintptr_t)*p == word0) return true;
    return false;
}

static bool bz_in_static_image(const void* p) {
    const uintptr_t lo = (uintptr_t)__ehdr_start, hi = (uintptr_t)_end;
    return lo != 0 && hi != 0 && (uintptr_t)p >= lo && (uintptr_t)p < hi;
}

enum BzBoxGuardVerdict : uintptr_t {
    BZ_GUARD_REPORT = 0,
    BZ_GUARD_RUN = 1,     // a box
    BZ_GUARD_SKIP = 2,    // proven not to be a box, and not counted
    BZ_GUARD_STRING = 3,  // a heap string: its own count
};

// What the calling module's guard does with an operand whose first word is
// `word0`. For a word 0 that IS a vtable the answer is a fact about the
// vtable, so the module remembers it in `seen` (BZ_BOX_GUARD_SEEN words, zero
// at start): each entry is one word, the vtable's address with the verdict in
// its two low bits (a vtable is 8-aligned), read and written whole, so a
// racing reader sees an entry or no entry. A hit costs one load; a miss costs
// one binary search of the index.
static const size_t BZ_BOX_GUARD_SEEN = 256;  // = the emitter's `bz$boxop$seen`

static BzBoxGuardVerdict bz_box_guard_classify(void* b, void** vtable_table,
                                               void* shared_noop_dispose,
                                               void* object_root_desc,
                                               uintptr_t* seen) {
    uintptr_t word0;
    memcpy(&word0, b, sizeof(word0));
    uintptr_t* slot =
        seen ? &seen[(word0 >> 4) & (BZ_BOX_GUARD_SEEN - 1)] : nullptr;
    if (slot) {
        const uintptr_t e = __atomic_load_n(slot, __ATOMIC_RELAXED);
        if ((e & ~(uintptr_t)3) == word0 && (e & 3) != 0)
            return (BzBoxGuardVerdict)(e & 3);
    }
    BzBoxGuardVerdict verdict;
    if ((void*)word0 == (void*)bz_fnval_vtable ||
        bz_word0_is_builtin_vtable((void*)word0)) {
        verdict = BZ_GUARD_SKIP;
    } else {
        const std::vector<uintptr_t>* all = bz_program_vtables();
        if (!(all && std::binary_search(all->begin(), all->end(), word0))) {
            // No vtable of the program. Not remembered: this is a fact about
            // the operand, not about a vtable.
            if (all && bz_in_static_image(b)) return BZ_GUARD_SKIP;
            if (all && bz_string_is_marked_live(b)) return BZ_GUARD_STRING;
            if (!bz_vtable_table_lists(vtable_table, word0))
                return all ? BZ_GUARD_REPORT : BZ_GUARD_RUN;
        }
        void** vt = (void**)word0;
        const bool is_class =
            vt[2] != shared_noop_dispose || vt[0] == object_root_desc;
        verdict = is_class ? BZ_GUARD_SKIP : BZ_GUARD_RUN;
    }
    if (slot && (word0 & 3) == 0)
        __atomic_store_n(slot, word0 | (uintptr_t)verdict, __ATOMIC_RELAXED);
    return verdict;
}

extern "C" void bz_box_retain_guarded(void* b, void** vtable_table,
                                      void* shared_noop_dispose,
                                      void* object_root_desc, void* seen) {
    if (!b) return;
    switch (bz_box_guard_classify(b, vtable_table, shared_noop_dispose,
                                  object_root_desc, (uintptr_t*)seen)) {
    case BZ_GUARD_RUN: bz_box_retain(b); return;
    case BZ_GUARD_SKIP: return;
    case BZ_GUARD_STRING: bz_string_retain(b); return;
    case BZ_GUARD_REPORT: bz_refcount_overrelease_fail("box");
    }
}

extern "C" void bz_box_release_guarded(void* b, void** vtable_table,
                                       void* shared_noop_dispose,
                                       void* object_root_desc, void* seen) {
    if (!b) return;
    switch (bz_box_guard_classify(b, vtable_table, shared_noop_dispose,
                                  object_root_desc, (uintptr_t*)seen)) {
    case BZ_GUARD_RUN: bz_box_release(b); return;
    case BZ_GUARD_SKIP: return;
    case BZ_GUARD_STRING: bz_string_release(b); return;
    case BZ_GUARD_REPORT: bz_refcount_overrelease_fail("box");
    }
}

// ---------------------------------------------------------------------------
// fix #3460 (§28.3 / §30.1): cross-task borrow tracker.
//
// Classes in Bezel are single-owner (no GC, no per-class refcount), so a
// borrowed reference to a class instance cannot extend its lifetime through
// refcounting alone. When an async method captures `this = c` into its heap
// frame, the frame must hold a *borrow* on c that outlives every pending
// resumption — the §28.3 claim that "the borrow of the captured state must
// outlive any pending resumption". The borrow tracker is a process-global
// side table indexed by the borrowed object's pointer. Each entry holds an
// atomic borrow count and a condition variable for waiters. Codegen emits
// bz_register_borrow / bz_release_borrow at the frame's lifetime boundary,
// and emits bz_wait_for_borrows at the OWNER's dispose site (e.g. `using var
// c := new C()` scope-end) BEFORE the actual `free(c)`. With both halves in
// place, the race of #3460 closes: the owner's dispose site blocks until the
// worker's resume continuation has run emitAsyncComplete and released its
// borrow.
//
// Side table is a single global unordered_map guarded by g_borrow_mu. The
// entry is RETAINED when the count returns to zero (a future register on
// the same pointer must find it, and the BzBorrowEntry's cv must remain
// valid across the wait/notify pair). The condition variable is per-entry
// (no false wakes across objects). All three entry points are null-safe.
//
// Ordering: the register/release pair is acq_rel so a release that drops
// the count to zero synchronizes-with the wait_for_borrows' acquire-load of
// the same zero — the waiter observes every store that any preceding
// retain-er (a frame's register) made before its release.
// ---------------------------------------------------------------------------

struct BzBorrowEntry {
    std::atomic<int> borrow_count{0};
    std::condition_variable cv;
};

namespace {
std::mutex g_borrow_mu;
std::unordered_map<void*, std::unique_ptr<BzBorrowEntry>> g_borrow_table;
// Lazy atexit-registration flag: set the first time any code calls
// bz_register_borrow, so a program that never crosses an async-method
// borrow boundary never installs the exit-time drain. See bz_register_borrow
// and bz_drain_borrow_table.
bool g_borrow_atexit_registered = false;
}  // namespace

// Forward-declared: defined further below (after bz_wait_for_borrows). The
// forward declaration lets bz_register_borrow install it as an atexit handler
// at first invocation without a header split.
static void bz_drain_borrow_table(void);

extern "C" void bz_register_borrow(void* obj) {
    if (!obj) return;
    std::lock_guard<std::mutex> lk(g_borrow_mu);
    // Lazy atexit registration (matches bz_register_static_owned's pattern):
    // a process that never crosses an async-method borrow boundary never
    // installs the drain, never allocates the table, and pays nothing for
    // #3460 at exit — exit-time behavior is bit-identical to a build that
    // doesn't link the borrow tracker.
    if (!g_borrow_atexit_registered) {
        g_borrow_atexit_registered = true;
        std::atexit(bz_drain_borrow_table);
    }
    auto& slot = g_borrow_table[obj];
    if (!slot) slot.reset(new BzBorrowEntry());
    slot->borrow_count.fetch_add(1, std::memory_order_acq_rel);
}

extern "C" void bz_release_borrow(void* obj) {
    if (!obj) return;
    std::unique_lock<std::mutex> lk(g_borrow_mu);
    auto it = g_borrow_table.find(obj);
    if (it == g_borrow_table.end()) return;
    BzBorrowEntry* e = it->second.get();
    int prev = e->borrow_count.fetch_sub(1, std::memory_order_acq_rel);
    if (prev == 1) {
        // Last borrower gone. Notify any waiters BEFORE the lock is released
        // (so the waiter can re-acquire the mutex in cv.wait's atomic
        // release/wait — releasing the lock before notify_all allows a
        // second waiter to acquire it and miss the wakeup). The entry stays
        // in the table; future register/release find it and increment again.
        // The unique_ptr keeps the entry alive across the cv.notify_all,
        // which would otherwise UAF if we erased the entry first.
        e->cv.notify_all();
    }
}

extern "C" void bz_wait_for_borrows(void* obj) {
    if (!obj) return;
    std::unique_lock<std::mutex> lk(g_borrow_mu);
    auto it = g_borrow_table.find(obj);
    if (it == g_borrow_table.end()) return;
    BzBorrowEntry* e = it->second.get();
    auto drained = [&] {
        // Re-check under the lock: a register/release may have raced with us
        // between the find and the wait. The predicate reads the atomic with
        // acquire so it synchronizes-with the release that drove the count
        // to zero.
        return e->borrow_count.load(std::memory_order_acquire) == 0;
    };
    if (drained()) return;
    // fix #9377 (§30.13, v0.359, ruling B): this scope-end wait is one of the startup
    // thread's process-edge waits. The borrower is typically a main-domain
    // continuation that can run only while the startup thread does NOT hold
    // the main domain's claim, so the claim is given up while it blocks
    // (holding it here would deadlock), and taken back after g_borrow_mu is
    // released (the continuation's bz_release_borrow needs that lock). The
    // entry outlives the unlocked window: entries are never erased before the
    // process-exit drain.
    lk.unlock();
    bool yielded = bz_startup_claim_suspend();
    lk.lock();
    e->cv.wait(lk, drained);
    if (yielded) {
        lk.unlock();
        bz_startup_claim_resume();
    }
}
// fix #3460 follow-up: process-exit drain for the borrow-tracker side table.
//
// The entry-retain-not-erase design (above) keeps BzBorrowEntry instances alive
// across count==0 so a late register on the same object pointer can find them.
// For long-running services that capture many objects across many async tasks,
// the side table therefore GROWS without bound for the process lifetime — at
// exit every entry's BzBorrowEntry (and its condition variable) is still live,
// and AddressSanitizer's exit-time leak scan flags the heap allocation per
// entry as a leak.
//
// The drain runs as a process-finalization callback (atexit): at exit every
// thread is done, so every entry's count must be 0 (any live borrow would be
// a soundness bug — the bz_wait_for_borrows at the OWNER's free site would
// still be blocked on the cv, and the OWNER's free(obj) would not have been
// reached). We therefore drain unconditionally: take the lock, swap the table
// for an empty local, notify_all any waiters that may be racing the exit
// (none in a well-formed program; the notify_all is defensive), then release
// the lock and let the local's destruction free every BzBorrowEntry.
//
// The drain does NOT wait for a particular entry's count to drop — by exit
// the count is 0 by construction (see the argument above), and even if a
// count were non-zero, waiting at exit would deadlock: the thread that owns
// the borrow is already gone.
//
// Registered as an atexit handler on FIRST bz_register_borrow invocation
// (matching the static-owned registry's lazy-atexit pattern), so a process
// that never registers a borrow pays nothing — the handler is never
// installed, the table is never created, and exit's static destruction
// order is the same as before #3460.
static void bz_drain_borrow_table(void) {
    std::unordered_map<void*, std::unique_ptr<BzBorrowEntry>> drained;
    {
        std::lock_guard<std::mutex> lk(g_borrow_mu);
        // Swap so the table is empty after the drain; a stray register after
        // the drain (impossible: all threads are done, but defensive) would
        // find an empty table and allocate a fresh entry, no UAF.
        drained.swap(g_borrow_table);
        // Wake any waiters still racing the exit (defensive — see comment).
        for (auto& kv : drained) {
            kv.second->cv.notify_all();
        }
    }
    // Release the lock first so the per-entry cv destructors (which can take
    // their own locks internally on some libstdc++ versions) don't recurse on
    // g_borrow_mu. Then let `drained` fall out of scope — each unique_ptr
    // frees its BzBorrowEntry (which destructs the std::condition_variable;
    // the libstdc++ cv destructor is lock-free).
    (void)drained.size();
}

// ---------------------------------------------------------------------------
// #4602 (§28.2, v0.338): checked-disposal escaped set — see the declarations
// in bezel_runtime.h. §28.2 lets checked builds defer reclamation of a
// disposed block ("the implementation may quarantine it"); it does not
// require retaining a block no borrow can reach. The set records every
// pointer codegen saw leave a frame; a release site that is otherwise
// eligible frees the block only when its pointer is absent.
// ---------------------------------------------------------------------------
namespace {
std::mutex g_cd_escaped_mu;
std::unordered_set<void*>* g_cd_escaped = nullptr;  // reachable via a global
int g_cd_quarantine_all = -1;  // -1 = not yet read from the environment
}  // namespace

extern "C" void bz_cd_mark_escaped(void* obj) {
    if (!obj) return;
    std::lock_guard<std::mutex> lk(g_cd_escaped_mu);
    if (!g_cd_escaped) g_cd_escaped = new std::unordered_set<void*>();
    g_cd_escaped->insert(obj);
}

extern "C" void bz_cd_mark_escaped_slot(void* slot) {
    if (!slot) return;
    bz_cd_mark_escaped(*static_cast<void**>(slot));
}

extern "C" int8_t bz_cd_may_free(void* obj) {
    if (!obj) return 0;
    std::lock_guard<std::mutex> lk(g_cd_escaped_mu);
    if (g_cd_quarantine_all < 0) {
        const char* v = getenv("BEZEL_CHECKED_DISPOSAL_QUARANTINE_ALL");
        g_cd_quarantine_all = (v && v[0] && strcmp(v, "0") != 0) ? 1 : 0;
    }
    if (g_cd_quarantine_all) return 0;
    if (g_cd_escaped && g_cd_escaped->count(obj)) return 0;
    return 1;
}

// ---------------------------------------------------------------------------
// fix #4509 (§27.5 / §28.9, v0.306): CAPTURE-CELL reference counting.
//
// The full protocol is documented at the declarations in bezel_runtime.h. In
// one line: the declaring frame's reference to a capture cell is implicit and
// unannounced, every closure env that captures the cell announces itself with
// `bz_cell_retain`, and each of them — envs and frame alike — lets go with
// `bz_cell_release`; the last one out frees the cell.
//
// WHY A SIDE TABLE and not a header word: see bezel_runtime.h. The pattern is
// the one `g_identity_hashes` above already uses, mutex and all.
//
// WHY THE FIRST RETAIN RECORDS 2: the frame's reference exists from the
// `calloc` in `boxLocalSlot` and is never announced — announcing it would mean
// teaching all three allocation sites which cells are refcounted, which they
// cannot know (the classification is made later, at the capture site). So the
// table's invariant is "entry present ⇒ value == frame + live envs", and the
// first env to arrive establishes it at 2. A cell that no env ever retains
// stays out of the table entirely, and `bz_cell_release` on it is a plain
// `free` — which is exactly what the pre-#4509 scope-end path emitted, so an
// unclassified cell is byte-identical.
//
// EXACTLY-ONCE: codegen emits one retain per env capture-store, one release in
// that env's envdtor, and one release at the declaring scope's end (on both the
// normal and the unwind edge, a given exit going one way only). So releases ==
// 1 + N and the count reaches 0 exactly once. An env that is never released
// (a leaked closure) leaves the cell alive — the leak direction, which is the
// PRIME DIRECTIVE's safe side.
//
// ADDRESS REUSE happens constantly and is handled explicitly, not avoided: a
// cell's `calloc` block is freed here and the very next iteration's cell
// typically lands on the same address (measured 197 of 200 iterations on
// #4509's own event-subscription loop). Before #4564 the entry was ERASED at
// the last drop, so a recycled address simply found no entry — correct, but
// only by throwing away the fact that the cell had died, which is exactly what
// #4564 needed back. See the TOMBSTONE note below for how both are now had at
// once.
//
// ---------------------------------------------------------------------------
// fix #4564 (§27.5 / §28.9, v0.306): TOMBSTONES — detecting an over-release
// instead of double-freeing on it.
//
// THE DEFECT. `bz_cell_release` has two arms: a tracked cell decrements and
// frees at zero, and an UNTRACKED cell (no env ever retained it) is freed
// outright, because the frame is then the sole holder. Erasing the entry at
// the last drop collapsed those two states into one. A release PAST the last
// drop — an over-release, always a defect at the call site — found no entry
// and took the untracked arm, so it called `free()` on a block this function
// had already freed. That is the same double free #4547 fixed for
// string/closure/box, reached by a different route: there the post-decrement
// count went to -1 and fell through a `> 0` guard, here there is no count
// left to go negative. #4547's three-way rewrite therefore does not transfer.
//
// THE FIX. The last drop now leaves a TOMBSTONE — the entry stays, with the
// count at `BZ_CELL_TOMBSTONE` — instead of erasing. A release that finds a
// tombstone is an over-release and is reported by the same
// `bz_refcount_overrelease_fail` #4547 introduced, before any free.
//
// A TOMBSTONE IS NOT A LEAK OF THE CELL: the block is still freed at the last
// drop, on the same instruction as before. What survives is the 1 map entry,
// and only until one of the two reclaim routes takes it:
//
//   (1) RETAIN CLEARS IT. A retain is only ever emitted at a live cell's
//       capture-store, so a retain landing on a tombstone means `calloc` has
//       recycled the address into a NEW cell — the entry must be re-armed at 2
//       (frame + this env), exactly as the not-present arm does, NOT
//       incremented off the tombstone. This arm is load-bearing, not
//       defensive: it fires on 197 of the 200 iterations of #4509's repro, and
//       without it that loop would count `0 + 1 == 1` for a cell with two
//       holders and free it at the FIRST release — turning #4564's latent
//       double free into an immediate use-after-free on every iteration.
//
//   (2) A BOUNDED RING EVICTS IT. `g_cell_dead_ring` holds the last
//       BZ_CELL_TOMBSTONE_RING tombstoned addresses; tombstoning a cell evicts
//       the oldest and erases its entry. Without this the table would grow by
//       one node per dead cell for the process lifetime — unbounded growth on
//       every CORRECT program, which is a worse trade than the latent double
//       free it is buying (#4509 exists because 8 B per capture was already
//       too much). The eviction re-checks that the evicted entry is still a
//       tombstone, so it can never drop a live cell's count.
//
// So the detection window is the last BZ_CELL_TOMBSTONE_RING cell deaths, and
// past that the behaviour degrades to exactly what it was before this fix.
// That is deliberate: an over-release is emitted by the SAME frame/envdtor
// pair that issued the legitimate releases, so it arrives within a handful of
// cell deaths, while the memory cost of a wider window is paid by every
// correct program forever.
//
// WHY ABORT AND NOT "skip the free and carry on". A tombstone hit could in
// principle also be a NEW, never-retained cell at a recycled address taking
// the untracked arm — which would make the abort a false positive on a correct
// program. It cannot be, because codegen emits `bz_cell_release` at exactly
// two sites (the declaring scope's `Disposal::cellRelease` and the env's
// envdtor), both gated on the same `CaptureEntry::retainCellInEnv` that gates
// the retain, and `boxLocalSlot` allocates the cell AT the capture site that
// retains it — so a non-null cell reaching either release site has been
// retained. Measured on five programs covering all three armed shapes
// (per-iteration cell, one cell shared by N envs, env outliving its frame):
// 504 releases, of which 0 took the untracked arm. The untracked arm is kept
// exactly as it was for the cells that legitimately never enter the table.
//
// fix #9569 (§27.5 / §28.9, v0.360): THAT PREMISE IS FALSE for one shape, and
// the abort above was a false positive on a correct program. A `for` loop
// variable's per-iteration cell is boxed at the loop BODY's entry
// (`boxLocalSlot`'s fresh-each-iteration path), not at the capture site, so
// when the capturing lambda sits on a CONDITIONAL path (one arm of an
// if-expression), an iteration that takes the other arm allocates a cell, never
// retains it, and still runs the frame's `Disposal::cellRelease`. MEASURED
// (gdb on #9569's repro): iteration 0 retains cell A and releases it twice
// (env, frame) -> tombstone; iteration 1's never-retained cell lands on A's
// address and its single frame release hit the tombstone -> rc 134. Under
// AddressSanitizer the allocator's quarantine never recycles A, so the
// sanitized oracle cannot see it (`ASAN_OPTIONS=quarantine_size_mb=0` makes
// the ASan build abort the same way).
//
// The fix keeps the detection and restores the premise: codegen emits
// `bz_cell_born` right after every `calloc` of a cell whose holder is classed
// as refcounted (`Emitter::markCellHolderBorn`), and that clears a tombstone at
// the recycled address. A never-retained new cell then finds no entry and takes
// the untracked arm, exactly as a never-recycled one does, while a release past
// a LIVE cell's last drop still finds its tombstone.
// ---------------------------------------------------------------------------
static std::unordered_map<void*, int64_t> g_cell_rc;
static std::mutex                         g_cell_rc_mtx;

// A count a live entry can never hold: the first retain records 2 and a
// decrement that reaches 0 tombstones instead of returning.
static const int64_t     BZ_CELL_TOMBSTONE      = 0;
static const std::size_t BZ_CELL_TOMBSTONE_RING = 1024;
static void*             g_cell_dead_ring[BZ_CELL_TOMBSTONE_RING];
static std::size_t       g_cell_dead_head = 0;

// Tombstone `cell` (whose entry the caller has just driven to
// BZ_CELL_TOMBSTONE) and evict the oldest tombstone, so the table holds at
// most BZ_CELL_TOMBSTONE_RING of them. Caller holds g_cell_rc_mtx.
static void bz_cell_tombstone_record(void* cell) {
    void* evicted = g_cell_dead_ring[g_cell_dead_head];
    // `evicted == cell` is the ring having wrapped onto an earlier life of
    // this same address; erasing then would drop the tombstone we are in the
    // middle of installing.
    if (evicted && evicted != cell) {
        auto e = g_cell_rc.find(evicted);
        // Only if it is STILL a tombstone: the address may have been recycled
        // into a live cell since, and erasing that would lose a real count.
        if (e != g_cell_rc.end() && e->second == BZ_CELL_TOMBSTONE)
            g_cell_rc.erase(e);
    }
    g_cell_dead_ring[g_cell_dead_head] = cell;
    g_cell_dead_head = (g_cell_dead_head + 1) % BZ_CELL_TOMBSTONE_RING;
}

extern "C" void bz_cell_retain(void* cell) {
    if (!cell) return;
    std::lock_guard<std::mutex> lk(g_cell_rc_mtx);
    auto it = g_cell_rc.find(cell);
    if (it == g_cell_rc.end()) g_cell_rc.emplace(cell, 2);  // frame + this env
    // fix #4564 route (1): a tombstone at a retained address is a RECYCLED
    // address, not a dead cell coming back — re-arm at frame + this env.
    else if (it->second == BZ_CELL_TOMBSTONE) it->second = 2;
    else ++it->second;
}

// fix #9569 (§27.5 / §28.9, v0.360): a NEW cell at `cell`'s address. A
// tombstone there belongs to a dead cell this address used to hold, not to
// this one, so it is dropped; a live count cannot be there (calloc never hands
// out a live block) and is left alone. See the #9569 note above `g_cell_rc`.
extern "C" void bz_cell_born(void* cell) {
    if (!cell) return;
    std::lock_guard<std::mutex> lk(g_cell_rc_mtx);
    auto it = g_cell_rc.find(cell);
    if (it != g_cell_rc.end() && it->second == BZ_CELL_TOMBSTONE)
        g_cell_rc.erase(it);
}

extern "C" void bz_cell_release(void* cell) {
    if (!cell) return;
    {
        std::lock_guard<std::mutex> lk(g_cell_rc_mtx);
        auto it = g_cell_rc.find(cell);
        if (it != g_cell_rc.end()) {
            // fix #4564: a tombstone is a cell this function already drove to
            // zero and freed. Reaching it again is an over-release — two
            // releases for one reference — so report it HERE, before the free
            // below turns it into a double free that names the allocator
            // instead of the bug (#4547's argument, same §28.9 invariant).
            if (it->second == BZ_CELL_TOMBSTONE)
                bz_refcount_overrelease_fail("capture cell");
            if (--it->second > 0) return;
            // Last drop. The free below still happens on this call; what the
            // tombstone keeps is the knowledge that it did.
            bz_cell_tombstone_record(cell);
        }
        // Not in the table: no env ever retained it, so the frame is the only
        // holder and this release is the cell's one and only free.
    }
    free(cell);
}

// fix #9848 (§27.5 / §28.9, v0.360): `bz_cell_release` for a cell whose
// CONTENT is a non-null `string` the cell itself owns one reference to: the
// variable is WRITTEN, so what the cell holds at the end is not what any one
// holder took at the capture. §27.5 makes every env and the declaring frame
// holders of the variable, and §28.9 gives the content back when its LAST
// holder lets go, so the content goes with the cell: the call that drops the
// last cell reference releases the string it holds, then frees the cell.
// Every holder (the declaring frame's scope end, each env's envdtor) calls
// this one, so which of them is last is a runtime fact.
extern "C" void bz_cell_release_string(void* cell) {
    if (!cell) return;
    {
        std::lock_guard<std::mutex> lk(g_cell_rc_mtx);
        auto it = g_cell_rc.find(cell);
        if (it != g_cell_rc.end()) {
            if (it->second == BZ_CELL_TOMBSTONE)
                bz_refcount_overrelease_fail("capture cell");
            if (--it->second > 0) return;
            bz_cell_tombstone_record(cell);
        }
        // Not in the table: no env ever retained it, the frame is the sole
        // holder.
    }
    bz_string_release(*static_cast<void**>(cell));
    free(cell);
}

// §27.5, §37.8 (v0.377): the same for the cell of an inline array of strings,
// which owns a reference to each of its `count` elements (null: none).
extern "C" void bz_cell_release_strings(void* cell, int64_t count) {
    if (!cell) return;
    {
        std::lock_guard<std::mutex> lk(g_cell_rc_mtx);
        auto it = g_cell_rc.find(cell);
        if (it != g_cell_rc.end()) {
            if (it->second == BZ_CELL_TOMBSTONE)
                bz_refcount_overrelease_fail("capture cell");
            if (--it->second > 0) return;
            bz_cell_tombstone_record(cell);
        }
    }
    for (int64_t i = 0; i < count; ++i)
        bz_string_release(static_cast<void**>(cell)[i]);
    free(cell);
}

// #9543 (§28.9, v0.361): a function-typed
// capture cell OWNS its content's +1 (uniform +1 slots, #9543); the last
// holder to let go of the cell also lets go of the content.
extern "C" void bz_cell_release_closure(void* cell) {
    if (!cell) return;
    {
        std::lock_guard<std::mutex> lk(g_cell_rc_mtx);
        auto it = g_cell_rc.find(cell);
        if (it != g_cell_rc.end()) {
            if (it->second == BZ_CELL_TOMBSTONE)
                bz_refcount_overrelease_fail("capture cell");
            if (--it->second > 0) return;
            bz_cell_tombstone_record(cell);
        }
    }
    void* content = *(void**)cell;
    free(cell);
    bz_closure_release(content);
}
