#ifndef BEZEL_RUNTIME_INTERNAL_HPP
#define BEZEL_RUNTIME_INTERNAL_HPP
// bezel_runtime_internal.hpp — shared declarations for the per-domain runtime TUs.
// Created by #1414 stage 2 (split of bezel_runtime.cpp). Behavior-preserving:
// the type/constant/inline definitions below are moved verbatim from the old
// single TU; the extern globals + function prototypes promote what were
// file-local statics now referenced across TUs. See the split commit message.

#include "bezel_runtime.h"

#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <stdint.h>
#include <inttypes.h>
#include <stdbool.h>
#include <ctype.h>
#include <errno.h>
#include <math.h>

// POSIX headers for File I/O, paths, time, threads
#include <sys/stat.h>
#include <sys/types.h>
#include <fcntl.h>
#include <unistd.h>
#include <dirent.h>
#include <time.h>
#include <pthread.h>
#include <semaphore.h>
#include <libgen.h>

// C++ std for the thread-pool implementation
#include <atomic>
#include <algorithm>
#include <cassert>
#include <deque>
#include <mutex>
#include <condition_variable>
#include <queue>
#include <vector>
#include <thread>
#include <chrono>
#include <functional>
#include <unordered_map>
#include <unordered_set>
#include <memory>
#include <system_error>
#include <utility>

#include "bezel_thread_stack.h"

// ---- BzThread: every runtime thread, with an explicit stack size ----
//
// The subset of std::thread the runtime uses (start a callable, joinable(),
// join(), move), created through pthread_create with a pthread_attr that sets
// the stack to BZ_THREAD_STACK_SIZE (bezel_thread_stack.h). std::thread offers
// no stack-size knob, so it inherits the platform default: RLIMIT_STACK under
// glibc but a fixed 128 KiB under musl, where a 20000-deep recursion on a
// Domain.Spawn worker segfaulted (#6695, #6654 spike). Semantics kept from
// std::thread: a failed create throws std::system_error, and destroying a
// still-joinable thread calls std::terminate.
class BzThread {
public:
    BzThread() noexcept = default;

    template <class F>
    explicit BzThread(F&& f) {
        using Fn = std::decay_t<F>;
        auto body = std::make_unique<Fn>(std::forward<F>(f));
        pthread_attr_t attr;
        int rc = pthread_attr_init(&attr);
        if (rc == 0) {
            rc = pthread_attr_setstacksize(&attr, BZ_THREAD_STACK_SIZE);
            if (rc == 0)
                rc = pthread_create(&tid_, &attr, &trampoline<Fn>, body.get());
            pthread_attr_destroy(&attr);
        }
        if (rc != 0)
            throw std::system_error(rc, std::generic_category(),
                                    "BzThread: pthread_create");
        body.release();  // the new thread owns it now (trampoline deletes it)
        joinable_ = true;
    }

    BzThread(BzThread&& o) noexcept : tid_(o.tid_), joinable_(o.joinable_) {
        o.joinable_ = false;
    }
    BzThread& operator=(BzThread&& o) noexcept {
        if (joinable_) std::terminate();
        tid_ = o.tid_;
        joinable_ = o.joinable_;
        o.joinable_ = false;
        return *this;
    }
    BzThread(const BzThread&) = delete;
    BzThread& operator=(const BzThread&) = delete;
    ~BzThread() {
        if (joinable_) std::terminate();
    }

    bool joinable() const noexcept { return joinable_; }
    void join() {
        if (!joinable_)
            throw std::system_error(std::make_error_code(std::errc::invalid_argument),
                                    "BzThread: join of a non-joinable thread");
        const int rc = pthread_join(tid_, nullptr);
        if (rc != 0)
            throw std::system_error(rc, std::generic_category(),
                                    "BzThread: pthread_join");
        joinable_ = false;
    }

private:
    // noexcept: an exception escaping the thread body terminates, exactly as
    // it does from a std::thread's callable.
    template <class Fn>
    static void* trampoline(void* p) noexcept {
        std::unique_ptr<Fn> body(static_cast<Fn*>(p));
        (*body)();
        return nullptr;
    }

    pthread_t tid_{};
    bool joinable_ = false;
};

// ---- allocation failure (spec §31.4, v0.226) ----
//
// §31.4 "Allocation failure" is normative and unambiguous: "When a runtime
// allocation cannot obtain memory — a `new` expression, collection growth,
// string construction, boxing, or the allocation of a closure, iterator, or
// async state-machine frame — the program TERMINATES: the runtime reports the
// failure and aborts the process. Allocation failure is not an exception.
// There is no OutOfMemoryException; nothing is catchable; no unwinding runs …
// The report's form is implementation-defined; the termination is not."
//
// Every allocation-failure site in the runtime funnels through here. The two
// alternatives are both wrong, and both were tried:
//   * returning NULL — callers do not check (and per §31.4 have no reason to),
//     so it becomes a null dereference one frame later;
//   * returning a truncated/partial result — silent data corruption, which is
//     strictly worse than the crash it replaces (a 3-line file read back as
//     1 line is indistinguishable from a 1-line file).
// Terminating here is what the spec requires AND the only posture that cannot
// corrupt: a caller that never observes failure cannot mishandle it.
//
// [[noreturn]] lets callers keep their original shape — no status plumbing, no
// post-call checks, and no "grew or not" branch that could write past a buffer
// that was never grown.
[[noreturn]] inline void bz_alloc_fail(const char* what) {
    // Deliberately no allocation on this path (we are already out of memory):
    // fputs of string literals + the caller's static description only.
    fputs("bezel: fatal: allocation failed (", stderr);
    fputs(what ? what : "unspecified", stderr);
    fputs(") — terminating per spec §31.4\n", stderr);
    fflush(stderr);
    abort();
}

// ---- refcount over-release (§28.9, v0.306 / fix #4547) ----
//
// The runtime-managed types (string, closure, box — §28.9) are acyclic
// reference-counted; codegen emits exactly one release per retain, so a
// correct program's count reaches exactly 0 at the true last release and
// never goes negative. An OVER-RELEASE — two releases issued for one
// reference — is always a defect at the call site, never in the refcount
// machinery itself (§28.9 leaves runtime-managed lifecycle unspecified, so
// this is an implementation invariant, not a spec rule); but before #4547
// the release guard on string/closure/box tested `count > 0` on the value
// AFTER decrementing, so an over-release's -1 fell through to the last-drop
// free() path exactly like a genuine 0 would — a SECOND free() of the same
// block. Measured in #4540: two threads raced to release one closure, the
// loser's decrement produced -1, and both callers freed the same block — a
// double free that, one release earlier, was a single detectable bad release.
//
// bz_refcount_overrelease_fail reports and terminates AT THAT EARLIER POINT
// — the release that drives the count negative — instead of silently falling
// through to the free the following release would perform. It is
// deliberately unconditional, not the `assert` macro: this project's
// canonical RelWithDebInfo build (CMakeLists.txt's #3013 note) compiles
// `assert` out via CMake's default `-DNDEBUG`, so an assert-based check here
// would be a no-op in the very builds it must guard. Same fputs+abort() shape
// as bz_alloc_fail above — every build gets one loud, named failure instead
// of an intermittent double-free that names the allocator rather than the bug.
[[noreturn]] inline void bz_refcount_overrelease_fail(const char* what) {
    fputs("bezel: fatal: refcount over-release (", stderr);
    fputs(what ? what : "unspecified", stderr);
    fputs(") — two releases for one reference; terminating per §28.9\n", stderr);
    fflush(stderr);
    abort();
}

// ---- shared object-layout constants ----
// fix #3261 (§31.2 / §31.4, v0.357): the §31.4 exception header grows a
// `SupersededChain` slot at byte 40, so the uniform built-in exception block
// grows 40 → 48 bytes. This MUST match `kExcObjSize` in
// src/codegen/LlvmBackend_impl.hpp — the two are the same layout, stated
// once per side of the compiler/runtime boundary.
//
// fix #2337 (stdlib §2.15 Errors, v0.360): SerializationException's
// fault-location slots are added — Offset+1 (i64) at 48, Line (i32) at 56,
// Column (i32) at 60, each 0 = null — so the block grows 48 → 64.
//
// fix #10389 (§28.2 / §31.4, v0.361): the per-instance DISPOSED FLAG is added
// at byte 64, so the block grows 64 → 72. §28.2 requires a per-instance
// disposed flag on every class instance ("idempotent disposal implies a
// per-instance disposed flag"), and the uniform built-in exception block had
// none — so a member access on a disposed built-in exception could not be
// guarded at all. The flag byte is the LAST byte of the block, calloc-zeroed
// (0 = not disposed) and set to 1 by the built-in exception's disposer.
// Byte 64 is also where a USER SUBCLASS's flag already is (its mirrored
// header puts the flag at struct slot 8 = byte 64), so the two layouts agree
// on the flag's byte.
static const int64_t BZ_EXC_OBJ_SIZE = 72;
static const int64_t BZ_EXC_SER_OFFSET_OFFSET = 48;
static const int64_t BZ_EXC_SER_LINE_OFFSET   = 56;
static const int64_t BZ_EXC_SER_COLUMN_OFFSET = 60;
static const int64_t BZ_EXC_DISPOSED_OFFSET  = 64;
static const int64_t BZ_CLOSURE_ENV_OFFSET = 8;

// §27.7.1 (v0.180, #1544): byte offset of the function-value KIND tag inside
// the closure cell (after fn/env/rc/envdtor). The kind records which §27.7.1
// equality rule the value obeys, since the runtime cannot otherwise tell a
// lambda from a method/property reference (both are {fn, env, rc, envdtor}
// cells) — and, critically, cannot tell a class-receiver reference (which must
// match by fn + receiver across separate evaluations) from a record-receiver
// reference (which must NOT match across separate evaluations, §27.7.1 third
// bullet). Codegen's closureCellType() places this as field index 4.
static const int64_t BZ_CLOSURE_KIND_OFFSET = 32;
// Kind values (must agree with codegen's FnValKind lowering):
//  0 (default, calloc zero): a lambda OR a value-shaped-receiver (record/enum/
//    primitive) method/property reference. Equality is REFERENCE IDENTITY on
//    the closure cell — the value equals only itself (§27.7.1 first & third
//    bullets). Two separately-constructed lambdas / two separate record-receiver
//    evaluations are therefore NOT equal.
//  1: a class/interface-receiver method/property reference. Equality is
//    same-fn + same-receiver-pointer, so repeated `obj.Method` on the same
//    class-typed `obj` are GUARANTEED equal (§27.7.1 second bullet).
//  2: a static (or unbound-extension) method/property reference. Equality is
//    same-fn: every reference to the same static method is equal (§27.7.1
//    second bullet).
static const int64_t BZ_FVK_REF_IDENTITY = 0;
static const int64_t BZ_FVK_FN_PLUS_RECV  = 1;
static const int64_t BZ_FVK_FN_ONLY       = 2;

// fix #5978 (§8.1 / §12.7 / §27.7.1, v0.338): the OBJECT VIEW of a function
// value. §8.1 has a function type reach `Object` "via [its] reference-type
// heap representation" — no box — yet word 0 of the closure cell is the code
// pointer every invocation site loads, so the cell base cannot carry the
// vtable word every `Object` operation reads. The cell therefore ends in a
// two-word header
//     { vtable (off 48), sig (off 56) }
// and a function value held at `Object` is the address of THAT header (cell
// base + BZ_CLOSURE_OBJVIEW_OFFSET): word 0 is `bz_fnval_vtable`, the one
// vtable shared by every function value, and word 1 is the descriptor of the
// function type the value was formed at (§12.7 *Function-typed targets*),
// whose first word is that type's rendered name. A function-TYPED reference
// stays the cell base, so no existing reader of fn/env/rc/envdtor/kind moves.
static const int64_t BZ_CLOSURE_OBJVIEW_OFFSET = 48;
// One byte of the padding after `disposed` (off 40): set once the cell has
// been given an assigned identity hash, so bz_closure_release reaps the
// side-table entry only for a cell that has one.
static const int64_t BZ_CLOSURE_HASHED_OFFSET = 41;
// #9543 lane A (§28.9, v0.361): the rest of that padding (off 42..47), read and
// written only by the dictionary value slot's give-back
// (bezel_runtime_collections.cpp, `dict_fnval_giveback`). calloc zero-fill is
// the right default for all three.
//   LENT  (off 42): a table that had lent a value has let go of this cell, so
//                   a plain copy of it may exist.
//   OWED  (off 43): a reference this cell kept for good before the slot was
//                   paired has been dropped.
//   EXTRA (off 44): how many references paired slots have RETAINED and not
//                   yet given back (uint32, saturating).
static const int64_t BZ_CLOSURE_SLOT_LENT_OFFSET = 42;
static const int64_t BZ_CLOSURE_SLOT_OWED_OFFSET = 43;
static const int64_t BZ_CLOSURE_SLOT_EXTRA_OFFSET = 44;
extern "C" void* bz_fnval_vtable[6];
// fix #6776 (§8.1 / §8.2 / §12.7, v0.340): the runtime-owned vtables of the
// vtable-less built-ins that reach `Object` representation-preservingly
// (§3.1 / §5.1). Defined once, in bezel_runtime_refcounting.cpp, so their
// addresses are process-wide and `bz_obj_is_string` recognises them without a
// per-module `bz$vtable$table` entry (the same reason bz_fnval_vtable lives
// here). Slot layout is the class vtable's: [desc, itmap, Dispose, ToString,
// Equals, GetHashCode]. `bz_*_desc` is each one's self-only descriptor chain
// (`{self, nullptr}`), the address `o is StringBuilder` / `o is Mutex`
// compares against; `bz_builtin_itmap` is the shared empty interface map.
extern "C" void* bz_builtin_itmap[1];
extern "C" void* bz_array_desc[2];
extern "C" void* bz_array_vtable[6];
extern "C" void* bz_sb_desc[2];
extern "C" void* bz_sb_vtable[6];
extern "C" void* bz_mutex_desc[2];
extern "C" void* bz_mutex_vtable[6];
// bz_mutex_vtable's Dispose slot (bezel_runtime_sync.cpp): the class-protocol
// twin of bz_mutex_dispose — releases the Mutex's core reference and leaves
// the handle for the caller's reclaim step instead of freeing it itself.
extern "C" void bz_mutex_obj_dispose(void* mutex);
// fix #7554: CancellationTokenSource's tag (bezel_runtime_concurrency.cpp's
// bz_cancel_source_t opens with it) and its class-protocol Dispose slot, the
// twin of bz_cts_dispose that leaves the cell for the caller's reclaim step.
extern "C" void* bz_cts_desc[2];
extern "C" void* bz_cts_vtable[6];
extern "C" void bz_cts_obj_dispose(void* cts);
// fix #8000 (§12.7 / §8.2, v0.355): the tags of the seven remaining
// declaration-less built-in classes (bezel_runtime_refcounting.cpp), each
// handle's word 0 at allocation, and the class-protocol Dispose slots of the
// five that hold a resource — each the twin of the typed release that leaves
// the handle for the caller's reclaim step instead of freeing it itself.
extern "C" void* bz_stopwatch_desc[2];
extern "C" void* bz_stopwatch_vtable[6];
extern "C" void* bz_random_desc[2];
extern "C" void* bz_random_vtable[6];
extern "C" void* bz_filestream_desc[2];
extern "C" void* bz_filestream_vtable[6];
extern "C" void* bz_lock_desc[2];
extern "C" void* bz_lock_vtable[6];
extern "C" void* bz_semaphore_desc[2];
extern "C" void* bz_semaphore_vtable[6];
extern "C" void* bz_semtoken_desc[2];
extern "C" void* bz_semtoken_vtable[6];
extern "C" void* bz_task_scope_desc[2];
extern "C" void* bz_task_scope_vtable[6];
// fix #10521 (§26.5 rule 2, §8.1, §8.5, stdlib §2.1 / §7.4, v0.361): the
// CONSOLE STREAM classes' tags — the class slot each standard stream's
// `Object` view carries, and the helper that hands that view out.
extern "C" void* bz_textwriter_desc[2];
extern "C" void* bz_textwriter_vtable[6];
extern "C" void* bz_textreader_desc[2];
extern "C" void* bz_textreader_vtable[6];
extern "C" void* bz_console_stream_object(int32_t fd, int32_t kind);
extern "C" void bz_filestream_obj_dispose(void* fs);
extern "C" void bz_lock_obj_dispose(void* lock);
extern "C" void bz_semaphore_obj_dispose(void* sem);
extern "C" void bz_semtoken_obj_dispose(void* token);
extern "C" void bz_task_scope_obj_dispose(void* scope);
// fix #8533 (§28.4 step 2 / §28.5 / §28.13, v0.357): the tags of the
// `Shared<T>` / `Weak<T>` handle cells (bezel_runtime_shared_weak.cpp) and of
// the two collection backings that had none, `bz_dict_t` and `bz_llist_t`
// (bezel_runtime_collections.cpp) — word 0 of each at allocation — with their
// class-protocol Dispose and ToString slots.
extern "C" void* bz_shared_desc[2];
extern "C" void* bz_shared_vtable[6];
extern "C" void* bz_weak_desc[2];
extern "C" void* bz_weak_vtable[6];
extern "C" void* bz_dict_desc[2];
extern "C" void* bz_dict_vtable[6];
extern "C" void* bz_llist_desc[2];
extern "C" void* bz_llist_vtable[6];
extern "C" void bz_shared_obj_dispose(void* handle);
extern "C" void bz_weak_obj_dispose(void* weak_handle);
extern "C" void bz_dict_obj_dispose(void* dict);
extern "C" void bz_llist_obj_dispose(void* list);
extern "C" void* bz_dict_obj_tostring(void* dict);
extern "C" void* bz_llist_obj_tostring(void* list);
extern "C" void* bz_event_source_desc[2];
extern "C" void* bz_event_source_vtable[6];
extern "C" void bz_event_source_obj_dispose(void* src);
extern "C" void* bz_event_source_obj_tostring(void* src);
extern "C" void* bz_atomic_desc[2];
extern "C" void* bz_atomic_vtable[6];
extern "C" void bz_atomic_obj_dispose(void* atomic);
extern "C" void* bz_atomic_obj_tostring(void* atomic);
extern "C" void* bz_binser_desc[2];
extern "C" void* bz_binser_vtable[6];
extern "C" void bz_binser_obj_dispose(void* ser);
extern "C" void* bz_binser_obj_tostring(void* ser);
extern "C" void* bz_binder_desc[2];
extern "C" void* bz_binder_vtable[6];
extern "C" void bz_binder_obj_dispose(void* der);
extern "C" void* bz_binder_obj_tostring(void* der);
extern "C" void* bz_subscription_desc[2];
extern "C" void* bz_subscription_vtable[6];
extern "C" void bz_subscription_obj_dispose(void* sub);
// fix #8608 (§28.5 / §28.11 / §30.15, v0.357): the Channel<T> handle, the
// ChannelSender<T> handle and the completion source (all three spellings),
// bezel_runtime_concurrency.cpp. Slot 2 is each one's class-protocol Dispose
// (it releases the contents and leaves the block for the caller's reclaim).
extern "C" void* bz_channel_desc[2];
extern "C" void* bz_channel_vtable[6];
extern "C" void* bz_channel_sender_desc[2];
extern "C" void* bz_channel_sender_vtable[6];
extern "C" void* bz_tcs_desc[2];
extern "C" void* bz_tcs_vtable[6];
extern "C" void bz_channel_obj_dispose(void* ch);
extern "C" void* bz_channel_obj_tostring(void* ch);
extern "C" void bz_channel_sender_obj_dispose(void* tx);
extern "C" void* bz_channel_sender_obj_tostring(void* tx);
extern "C" void bz_tcs_obj_dispose(void* tcs);
extern "C" void* bz_tcs_obj_tostring(void* tcs);
// Either view of a function value -> the cell base. A cell base's word 0 is a
// code pointer and can never equal the vtable's address.
static inline void* bz_closure_base(void* c) {
    if (!c) return c;
    void* word0;
    memcpy(&word0, c, sizeof(void*));
    if (word0 == (void*)bz_fnval_vtable)
        return (uint8_t*)c - BZ_CLOSURE_OBJVIEW_OFFSET;
    return c;
}

// ---- shared string-header layout constants + rc initializer ----
static const int64_t BZ_STRING_SIZEOF = 32;
// Byte offset of the rc field inside the header (after data/len/width + pad).
static const int64_t BZ_STRING_RC_OFFSET = 24;
// Sentinel refcount for literal/global strings: retain/release are no-ops on it
// so a constant LLVM global is never decremented toward free(). A live heap
// string starts at 1 and could never reach this by retaining (2^63 retains).
static const int64_t BZ_STRING_RC_SENTINEL = 0x7FFFFFFFFFFFFFFFLL;
// The count of a string that a returned record value holds and nobody counts
// (`bz_string_pass_to_result`, bezel_runtime.h): one reference, which belongs
// to the first holder that takes one.
static const int64_t BZ_STRING_RC_FLOATING = 0x4000000000000001LL;

// fix #8592 (§28.9 / §28.11, v0.357): the string TOMBSTONES (see
// bezel_runtime_refcounting.cpp). `bz_string_deaths_tracked` is nonzero once a
// co-owner exists; `bz_string_note_dead` is the final release's report;
// `bz_string_retain_unless_dead` is a co-owner's take. `bz_string_born` (in
// bezel_runtime.h: generated code calls it too) is every producer's report.
extern int bz_string_deaths_tracked;
void bz_string_note_dead(void* s);
bool bz_string_retain_unless_dead(void* s);

// fix #10219 (§28.9, §8.6, v0.361): the LIVE-STRING MARK. A string at
// `Object` is a bare header pointer whose first word is a data pointer, so
// nothing in its first word says "a string" -- only "not a vtable", which is
// also what the first word of freed memory says. The guarded box operations
// (bz_box_release_guarded, bezel_runtime_refcounting.cpp) must tell the two
// apart: a string is not a box and the operation is not run on it; freed
// memory is an over-release and is reported. So a heap string carries a mark
// from its birth to its death in the seven bytes of padding between `width`
// (offset 16) and the count (offset 24), which nothing else reads or writes:
// set by every producer (bz_string_init_rc here; bz_string_born for the
// hand-written twins and for generated code's initStringRc), cleared by the
// final release before the header is freed. A literal is a constant global
// and carries none; it is recognised by its address instead.
static const int64_t BZ_STRING_MARK_OFFSET = 17;
static const uint8_t BZ_STRING_MARK[7] = {0xB2, 0xE1, 0x5B, 0x0C, 0x57, 0x21, 0x9D};
static inline void bz_string_mark_live(void* s) {
    memcpy((uint8_t*)s + BZ_STRING_MARK_OFFSET, BZ_STRING_MARK, sizeof BZ_STRING_MARK);
}
static inline void bz_string_mark_dead(void* s) {
    memset((uint8_t*)s + BZ_STRING_MARK_OFFSET, 0, sizeof BZ_STRING_MARK);
}
static inline bool bz_string_is_marked_live(const void* s) {
    return memcmp((const uint8_t*)s + BZ_STRING_MARK_OFFSET, BZ_STRING_MARK,
                  sizeof BZ_STRING_MARK) == 0;
}

// Initialize the rc field of a freshly heap-allocated bz_string header to 1.
// The header was calloc'd (rc reads 0); the producer holds the first reference.
static inline void bz_string_init_rc(void* s) {
    if (!s) return;
    int64_t one = 1;
    memcpy((uint8_t*)s + BZ_STRING_RC_OFFSET, &one, sizeof(int64_t));
    bz_string_mark_live(s);  // fix #10219: see the LIVE-STRING MARK above
    // fix #8592: a string now lives at this address.
    if (__atomic_load_n(&bz_string_deaths_tracked, __ATOMIC_RELAXED))
        bz_string_born(s);
}

// ---- shared runtime types (used across >1 domain TU) ----

// fix #3026 (spec §28.2 / §28.9 / §8.1, stdlib §4.1 / §4.6-§4.9, v0.240):
// the runtime-struct kind tag. The three heap collection structs
// (bz_array_t / bz_llist_t / bz_dict_t) share no header, so a polymorphic
// collection-interface receiver (IReadOnlyCollection<T> / ICollection<T> /
// IOwningCollection<T>) whose concrete backing is unknown at the call site
// cannot pick the matching bz_*_free statically — see
// LlvmBackend_Calls2.cpp's `isCollectionInterfaceName` arm. The kind field
// (int64, appended at the END of each struct so the existing field offsets
// stay put; for bz_array_t that is kind@64 behind the #6776 type tag, see the
// struct) records which struct the pointer holds, so
// the runtime helper bz_runtime_dispose can dispatch on it. Set in each
// struct's alloc fn (calloc leaves it 0; we overwrite to the explicit tag);
// 0 is reserved as "untagged" and an untagged pointer is treated as
// unsound by bz_runtime_dispose (returns without doing anything — same
// trade #2967/#2970 record for diagnostic-untagged positions). Codegen does
// NOT read this field directly: it always emits `bz_runtime_dispose(p,
// dispose_elem)` which reads the kind internally.
constexpr int64_t BZ_RUNTIME_KIND_NONE  = 0;
constexpr int64_t BZ_RUNTIME_KIND_ARRAY = -1;  // fix #3026 — sentinel: see comment
constexpr int64_t BZ_RUNTIME_KIND_LLIST = -2;  //   on bz_runtime_dispose in
constexpr int64_t BZ_RUNTIME_KIND_DICT  = -3;  //   bezel_runtime_collections.cpp

struct bz_array_t {
    // fix #6776 (§8.1 / §8.2 / §12.7 / stdlib §2.1, v0.340): the runtime type
    // identity of an array-backed built-in, in the two-word header shape every
    // `Object` operation already reads. §8.2 fixes "runtime type identity at
    // allocation" for every heap object, built-ins included, and §3.1/§5.1 make
    // the pass of a class value to `Object` representation-preserving — so an
    // `Array<T>` / `StringBuilder` reaching an `Object` slot must present a
    // vtable at word 0 like any class instance does. Before this, word 0 was
    // `data` and `bz_obj_is_string`'s negative test ("not a listed vtable")
    // read every such value as a bare string: `o.ToString()` printed the
    // backing store's bytes and then string-released the header (#6776's
    // garbage / SIGSEGV / double free).
    //   word 0: `bz_array_vtable` (set by every header producer here), or
    //           `bz_sb_vtable` once codegen's `new StringBuilder` tags it —
    //           slots [desc, itmap, Dispose, ToString, Equals, GetHashCode]
    //           like a class vtable (LlvmBackend_impl.hpp's kToStringSlot…).
    //   word 1: the per-INSTANTIATION descriptor codegen stamps at a
    //           construction site whose type is statically known
    //           (`btd$builtin$<qualified name>`, see bz_array_set_type_desc),
    //           or NULL for a runtime-produced array (Split, ToArray, …) that
    //           carries only the kind-level tag. `o is Array<int>` compares it
    //           by address; the ToString default reads the rendered name
    //           stored after the descriptor's null terminator.
    // Codegen never reads the fields below at fixed offsets (bz_array_data /
    // bz_array_len / bz_array_ptr_at are the accessors), so the shift is
    // runtime-internal. bz_runtime_dispose's kind probe reads word 0 first.
    void*   vtable;
    void*   type_desc;
    void*   data;       // heap buffer holding count*elem_size bytes
    int64_t count;
    int64_t capacity;
    // §28.2 v0.135 / issue #621: checked disposal mode flag. Set to 1 by
    // bz_array_mark_disposed (called instead of bz_array_free in checked builds)
    // so that the indexer guard can detect a use-after-dispose. The struct
    // header is NOT freed in that path (quarantine), keeping this byte valid.
    // Calloc-zeroed on alloc — 0 means live, 1 means disposed.
    int8_t  disposed;
    // §29.12 / issue #1232: modification epoch. Bumped on every structural
    // mutation (Add, Remove, Insert, Clear). Captured by for-in codegen at loop
    // start; checked on each iteration — mismatch → InvalidOperationException.
    int64_t mod_count;
    // #2608 / §28.11 / stdlib §4.3: the element disposer of an OWNING array-backed
    // collection, recorded at CONSTRUCTION (bz_array_set_elem_disposer) because
    // the concrete type is known only there. Element ownership is otherwise a
    // purely STATIC property, materialized as bz_array_free's dispose_elem
    // argument; that breaks down when the static type is one of the read-only
    // interfaces SHARED by the borrowing and owning hierarchies (stdlib §4.3:
    // IEnumerable/IReadOnlyCollection/IReadOnlyList are common ancestors of both
    // Array<T> and OwningArray<T>), where the same static type can carry either
    // backing. Only bz_array_free_dynamic reads this; every existing call site
    // still passes its statically-derived disposer to bz_array_free and ignores
    // this field. NULL (calloc-zeroed) means "borrowing / no element disposal",
    // i.e. exactly today's behavior — so an untagged array can never be
    // over-disposed by the dynamic path. (Until #6776 the header comment here
    // claimed codegen read data/count/capacity at fixed offsets; the one such
    // reader, the BinaryDeserializer span unpack, now calls bz_array_data.)
    void (*elem_disposer)(void*);
    // fix #3026: kind tag, see comment on the BZ_RUNTIME_KIND_* constants
    // above. bz_runtime_dispose identifies an array by its word-0 vtable since
    // #6776 and reads this field for the llist/dict probes only.
    int64_t kind;
    // fix #6550 / §28.11 / §28.9 / §9.7 (v0.338): the element STRIDE at which
    // this array co-owns a +1 ref-counted `string` at struct field 0 of every
    // slot — i.e. the array's elements are `{bz_string*, V}` structs, each
    // carrying a runtime-managed Key the array holds a reference to.
    //
    // WHY A HEADER FIELD AND NOT A FREE-TIME ARGUMENT. `bz_array_free`'s
    // per-element disposer is a `void(*)(void*)` applied to the slot at a
    // STRIDE-8 offset (`((void**)arr->data)[i]`), so for the 16-byte
    // `{bz_string*, V}` entry struct it reaches neither field correctly —
    // `wrapDictionaryEntryArrayAsIEnumerable`'s own comment records that same
    // limitation. A stride-aware release therefore has to learn the stride,
    // and `bz_array_free` has no `elem_size` parameter: the header does not
    // record one. This field IS that record, and it is recorded at the point
    // that KNOWS the element layout (the producer, `bz_array_own_str_dict_keys`),
    // exactly as #2608's `elem_disposer` is recorded at construction because
    // "the concrete type is known only there".
    //
    // PROVENANCE, NOT ELEMENT TYPE. The flag is set only by a producer that
    // actually took a reference (`bz_array_own_str_dict_keys` retains field 0
    // of every slot), never from the element TYPE alone. That is what makes the
    // discharge at free safe: the flag can only ever mean "this array holds a
    // +1 per slot that this array's free must give back". Since fix #6557
    // (§28.9, v0.357) a user-built `Array<DictionaryEntry<string,V>>` carries it
    // too — stamped at construction, while EMPTY, so each `Add` takes the
    // reference it later gives back (the Key must outlive the for-in entry
    // snapshot it was read from). Zero (the calloc default) is byte-for-byte
    // the unstamped behaviour on every other array in the runtime.
    //
    // APPENDED last so every prior field's offset is preserved. Since fix
    // #6776 (§8.2, v0.340) the layout is {vtable@0, type_desc@8, data@16,
    // count@24, capacity@32, disposed@40, mod_count@48, elem_disposer@56,
    // kind@64, str_key_esz@72, …} (see the two #8386 fields below for the
    // tail); codegen reads no field at a fixed offset (it goes through
    // bz_array_len / bz_array_ptr_at / bz_array_get).
    int64_t str_key_esz;
    // fix #8386 (§28.9 / §28.3.1 K1.6, v0.357): the GENERAL form of the stamp
    // above. When non-null, the references this array co-owns per slot are
    // not "the string at field 0" but "every string the element carries", and
    // this compiler-generated walk finds them: applied to the ADDRESS of one
    // element (stride `str_key_esz`), it reports every embedded string
    // pointer of a record element (nested records and choice payloads
    // included) to `bz_coown_leaf`. Set only by `bz_array_coown_stamp`,
    // together with `str_key_esz`, and cleared with it. NULL (the calloc
    // default) with `str_key_esz > 0` is exactly the #6550 Key stamp.
    // (Until fix #8592 this was a retain/release thunk pair; the runtime now
    // decides per string whether a reference is taken, so it needs the
    // pointers, not a fixed action.)
    void (*emb_visit)(void*);
    // fix #8592 (§28.9 / §28.11, v0.357): the strings this array stores but
    // holds NO reference on — a `std::unordered_map<const void*, int64_t>`
    // multiset of pointer values, allocated on the first store of a string
    // that is proven dead (see "A REFERENCE IS TAKEN UNLESS THE STRING IS
    // PROVEN DEAD" in bezel_runtime_collections.cpp). NULL: every slot's
    // strings are owned. APPENDED last: {…, str_key_esz@72, emb_visit@80,
    // coown_unowned@88} (96 B, as before this fix).
    void* coown_unowned;
    // fix #9781 (stdlib §5 `IOrderedEnumerable<T>` / `ThenBy`, v0.360): the
    // ORDER the ordered query that produced this snapshot imposed, kept past
    // the drain. `order_ranks[i]` is the tie-group of element i under every
    // key the query sorted by (equal ranks = equal under all of them; ranks
    // never decrease along the array). Set only by bz_lazy_to_array_ordered
    // (the drain of an ordered query into a NAMED `IOrderedEnumerable<T>`)
    // and bz_array_adopt_order_ranks; a later `ThenBy` over the snapshot
    // ranks by it first, so the secondary key only breaks the query's ties.
    // NULL (the calloc default): no recorded order. Freed with the header.
    // APPENDED last: {…, coown_unowned@88, order_ranks@96, order_nranks@104}.
    int64_t* order_ranks;
    int64_t  order_nranks;
    // #9543 lane B (§28.9 / §28.11, v0.361; stdlib §4.11): the function-value
    // PAIRING of a `Queue<F>` / `Stack<F>` (bz_seq_fnval_pair, called by
    // codegen while the container is EMPTY, at `new`). Zero (the calloc
    // default) is byte-for-byte the unpaired behaviour. A paired array's
    // slots each hold a reference of their own (a fresh producer's, moved in,
    // or an EXTRA one, taken by every other store), and every reading entry
    // point records the hand-out (`fn_lent`); the slot's give-back is
    // `dict_fnval_giveback` (bezel_runtime_collections.cpp), with `fn_pins`
    // (an iteration in progress, bz_seq_fnval_pin) read as lent too.
    // APPENDED last: {…, order_nranks@104, fn_paired@112, fn_lent@113,
    // fn_pins@116}.
    int8_t   fn_paired;
    int8_t   fn_lent;
    int32_t  fn_pins;
};
typedef struct { char* data; int64_t len; uint8_t width; int64_t rc; } bz_string_hdr;
struct bz_string_struct {
    void*   data;
    int64_t len;
    int8_t  width;
};
struct BzScheduler {
    std::vector<BzThread> threads;  // BZ_THREAD_STACK_SIZE stacks (#6695)
    std::queue<std::function<void()>> queue;
    std::mutex mtx;
    std::condition_variable cv;
    bool shutdown = false;

    void run_worker() {
        for (;;) {
            std::function<void()> work;
            {
                std::unique_lock<std::mutex> lk(mtx);
                cv.wait(lk, [this]{ return !queue.empty() || shutdown; });
                if (shutdown && queue.empty()) return;
                work = std::move(queue.front());
                queue.pop();
            }
            work();
        }
    }

    void submit(std::function<void()> f) {
        {
            std::lock_guard<std::mutex> lk(mtx);
            queue.push(std::move(f));
        }
        cv.notify_one();
    }
};
struct bz_domain_t {
    struct Cont { void (*fn)(void*, void*); void* task; void* state; };

    std::deque<Cont>  queue;          // ready-to-run continuations
    std::mutex        mtx;            // guards queue and active
    bool              active = false; // true while a pool worker is draining
    // per fix #632: refcount — every holder acquires +1 and releases -1;
    // last release (refs==1→0) deletes.  Starts at 0; callers add their refs.
    std::atomic<int>  refs{0};

    // per §8.3 (v0.204, #2055): per-domain deterministic identity-hash sequence.
    // Monotonic counter incremented on each first-request of an object's hash
    // inside this domain; the assigned value is what bz_obj_identity_hash
    // returns (and stores in the side-table). Cross-run determinism follows
    // from starting at 0 every run; the sequence order is the order in which
    // objects' hashes are first requested within the domain. The
    // startup/shutdown thread (no active domain) draws from a separate global
    // sequence, also in bezel_runtime_refcounting.cpp.
    std::atomic<uint64_t> identity_hash_seq{0};

    // fix #9377 (§30.13, v0.359, ruling B): the startup thread is one more
    // serial participant of the MAIN domain. It holds the claim (`active`)
    // while it runs program code and gives it up only while it is blocked at
    // a process-edge wait. When it wants the claim back while a drain holds
    // it, it sets `startup_waiting` (under `mtx`) and sleeps on `startup_cv`;
    // the drain hands the claim over at its next continuation boundary by
    // clearing the flag WITHOUT clearing `active` (see domain_drain).
    bool                    startup_waiting = false;
    std::condition_variable startup_cv;

    ~bz_domain_t() = default;

    // Enqueue a continuation.  If the domain is idle, mark it active and
    // return true so the caller submits a drain to the pool.  If already
    // active, just enqueue and return false — the active runner picks it up.
    bool enqueue_and_claim(Cont c) {
        std::lock_guard<std::mutex> lk(mtx);
        queue.push_back(c);
        if (!active) {
            active = true;
            return true;   // caller must submit domain_drain to pool
        }
        return false;      // active runner will pick up the new item
    }
};
struct bz_task_t {
    std::mutex mtx;
    std::condition_variable cv;
    // fix #3460 (§28.3 / §30.1): reference count for the TASK OBJECT ITSELF,
    // separate from the existing per-`result` ownership (which `result_disposer`
    // / `chained_source` track). A task object is created with refcount == 1
    // (the producer / caller's reference, the one they balance with
    // `bz_task_free`). Codegen's async-method entry additionally calls
    // `bz_task_retain` on `outerTask` immediately after storing it into the
    // heap frame's outerTask field; `emitAsyncComplete` (and the fault-boundary
    // path) calls `bz_task_release` immediately before `free(self)`. That makes
    // the FRAME hold a strong reference to `outerTask` for its entire lifetime,
    // so the worker's resume continuation can read `frame[OUTER_TASK_FIELD]`
    // safely even when the caller's `bz_task_free(outerTask)` from `using var t`
    // scope-end disposal has already run. Pre-#3460 this read was a UAF when
    // the caller's scope end won the race against the worker's resume — the
    // `heap-use-after-free in bz$async$M.C$Fill$Resume` of #3460. The retain
    // is unconditional for every async method (named or lambda), so a task that
    // never suspends (synchronous body) simply retains + immediately releases
    // inside `emitAsyncComplete`, leaving the caller's count undisturbed.
    std::atomic<int32_t> refcount{1};
    // The struct's memory alone (task_pin / task_unpin): one for the task until
    // its teardown has run, one per WhenAll<T> that has yet to look at this
    // input. An owner may dispose an input while the aggregate still waits for
    // another one; the teardown then runs at once, and the flags stay readable.
    std::atomic<int32_t> struct_refs{1};
    bool done = false;
    bool is_error = false;
    // §30.5 (v0.162 / #1352): OwningTask single-consumer affine tracking. Set to
    // true after the FIRST await consumes the task (regardless of whether the await
    // succeeded or faulted). A second await on a spent OwningTask is diagnosed at
    // compile time for the straight-line case (ownership pass); for the general
    // cross-method / cross-catch case the codegen reads is_spent at the await site
    // and raises InvalidOperationException if it is already set. Plain Task<T> (not
    // OwningTask<T>) never sets this flag — it can be awaited multiple times.
    bool is_spent = false;
    // §30.15 / #1604: true once a reader has been handed this task's result, by
    // an `await` or a `.Result` of this task or of a WhenAll<T> aggregate that
    // holds a copy of it. Never cleared, and never enforced on a reader (unlike
    // is_spent): a plain Task<T> stays awaitable. It tells the teardown of a
    // `Channel<T>.Receive()` task whether the item was received. "Items remain
    // exactly-once": only an item nobody read goes back to the channel.
    // INVARIANT: set only by bz_task_mark_read. `Wait()` and an `await` at type
    // `Task` read no result (bz_task_wait), and the copy a WhenAll<T> takes is
    // not a read either.
    bool result_observed = false;
    // §30.15 / #1604: the inputs of a WhenAll<T> aggregate that settled with a
    // result, as far as they hold a channel item: Receive tasks, and aggregates
    // over such tasks. Each is retained, so an item goes back only when it can
    // no longer be read here either. Written before the aggregate completes and
    // constant from then on. Empty for every other task.
    std::vector<bz_task_t*> item_inputs;
    // §30.10 / #1529: true for a WhenAll/WhenAll<T> AGGREGATE task whose fault
    // was propagated from an input task's OWNED exception — a BORROWED
    // reference, per spec §30.10 "an aggregate task owns no fault of its own".
    // When set, this task's own disposal (scope-end, await/`.Result` fault
    // hand-off) must never reclaim error_obj: the input task remains its sole
    // owner and disposes it at its own, independent scope end (the input
    // tasks are required to outlive the aggregate's settlement and
    // consumption, per the same section). Always false for an ordinarily-
    // faulted task, which does own its exception (§30.9).
    bool fault_borrowed = false;
    // fix #7954 (§30.9, v0.357): true when this task's fault is another task's
    // instance that ESCAPED an async frame into it ("the faulted task carries
    // it as a borrow"), and the hold of the raise that was in flight moved
    // into this task with it (bz_task_complete_escaped_fault). Implies
    // `fault_borrowed`. The task releases the hold exactly once, at its
    // teardown (bz_task_destroy) — or hands it on with the instance when a
    // runtime combinator takes the fault out of it (bz_task_take_fault).
    bool fault_hold = false;
    // §31.2 (v0.357) "The chain is per raise, not per instance": set by the
    // FIRST await / `.Result` re-raise of this task's fault
    // (bz_task_fault_reraise_clear). That first re-raise reports the async
    // body's own raise across the task boundary, so it keeps the chain the
    // body recorded; every later re-raise clears the fault's SupersededChain
    // first. The first-awaiter reading is spec question #8640.
    bool fault_reraised = false;
    char* error_msg = nullptr;
    // §30.9: the ORIGINAL exception object that faulted this task (a Bezel heap
    // object with a leading vtable word). Preserved across the task boundary so
    // an awaiting `try`/`catch` can re-raise it into the handler with the real
    // type (emitIsA needs the object, not just a message). Null when the fault
    // carries only a message (e.g. a runtime-builtin error string). The task
    // does NOT own this object's lifetime: a Bezel exception's ownership
    // transfers to whichever handler catches it (or the unhandled boundary), so
    // bz_task_free must not free it.
    void* error_obj = nullptr;
    void* result = nullptr;
    int64_t result_size = 0;
    // §30.5 / #1332 (v0.162): Pattern A chained slot. When an async method does
    // `return await <Pattern A source>`, the source task transfers into this field
    // so that the outer task keeps the source alive (and its result buffer valid)
    // for as long as the outer task exists. bz_task_free disposes the chain
    // transitively. Null for tasks that own their result directly (most tasks).
    void* chained_source = nullptr;
    // §30.5 / #1503: per-T disposer for an UNCONSUMED owned class-typed result.
    // Set via bz_task_set_result_disposer, from two producers:
    //   - Pattern A (Task<T:class>, non-chained): the task always owns its
    //     result directly -- every await/`.Result` only ever borrows it, never
    //     consumes it (§30.5) -- so codegen sets this unconditionally at the
    //     async body's non-chained `return <owned>` site.
    //   - Pattern B (OwningTask<T:class>): codegen sets this at the consumer's
    //     `using var` scope-end drop (§30.5 "Disposing an unconsumed
    //     OwningTask<T>"); a successful consuming await/`.Result` nulls
    //     `result` first (bz_task_take_result), so a CONSUMED Pattern B result
    //     naturally makes this a no-op.
    // bz_task_free consults this field (guarded by !is_error and a non-null
    // `result`) and disposes the result's pointee before freeing the result
    // buffer. Because the field lives on the task struct rather than being
    // used only at the moment of the call, this covers BOTH the
    // already-completed case (dispose runs immediately when bz_task_free is
    // called synchronously) and the still-running case (the disposer fires
    // whenever bz_task_free eventually runs -- via bz_task_fire_and_forget's
    // completion continuation -- satisfying §30.5's "the Dispose() call
    // attaches a continuation that disposes the produced result whenever it
    // appears"). Null for tasks with no ownership obligation on their result
    // (`Task`, `Task<non-class T>`) and for a Pattern B task never dropped
    // unconsumed.
    void (*result_disposer)(void*) = nullptr;
    // §30.13 (#618): owning execution domain (set at allocation; always
    // g_main_domain for current single-domain programs).
    bz_domain_t* domain = nullptr;
    // §30.15 (v0.179, #1524): set (to a bz_channel_t*) only for the task
    // returned by bz_channel_receive: the channel its disposal deregisters a
    // still-parked waiter from (receive_task_deregister), and its teardown
    // gives an unread item back to. Opaque void* to
    // avoid a forward-declaration cycle (bz_channel_t is defined further down
    // in bezel_runtime_concurrency.cpp, after this struct). Null for every
    // other task.
    void* recv_channel = nullptr;
    // Continuation chain (registered by bz_task_then before the task completes)
    struct Cont { void (*fn)(void*, void*); void* state; };
    std::vector<Cont> continuations;
};
// fix #7954 (§30.9, v0.357): moving a fault out of a settled task into another
// task, or swallowing it, WITH how the task held it (owner / borrower /
// borrower carrying the escape's hold). Defined in
// bezel_runtime_concurrency.cpp next to bz_task_complete_escaped_fault.
void* bz_task_take_fault(void* task, uint8_t* how);
void  bz_task_complete_taken_fault(void* task, void* error_obj, uint8_t how);
void  bz_drop_taken_fault(void* error_obj, uint8_t how);
struct bz_event_source_t;  // full def in bezel_runtime_events.cpp
// #7956 (stdlib §6.7 / spec §30.8): one PENDING cancellable delay — a
// `Task.Delay(ms, token)` that has not reached its deadline yet.  The waiter
// is registered on the token's state cell (see `delay_waits` below) so the
// cancellation path can complete the delay at the CANCELLATION instead of at
// the delay's own deadline.
//
// The deadline timer entry and the cancel path race to complete the same
// task; `done` elects exactly one of them (a task is completed once, and the
// loser must not touch the task — the winner may already have let the awaiting
// frame free it).  `refs` keeps the record alive while EITHER holder (the
// state's waiter list, the timer entry) still refers to it.
struct bz_delay_wait_t {
    bz_task_t* task;              // the pending delay task (owned by the caller)
    void* oce_vtable;             // OperationCanceledException vtable (codegen-supplied)
    std::atomic<int32_t> done;    // 0 = pending, 1 = completed (exactly-once latch)
    std::atomic<int32_t> refs;    // refcount: the waiter list + the deadline timer entry
    bool cancel_claimed;          // the cancel path claimed this waiter (under g_cancel_link_mu)
};
struct bz_cancel_state_t {
    std::atomic<int32_t> cancelled;  // 0 = live, 1 = cancelled; one-way latch
    std::atomic<int32_t> rc;         // reference count (source + outstanding tokens)
    // v0.173 / #810 (stdlib §6.1 / spec §30.8): linked cancellation composition.
    // A source created by CreateLinked / CreateLinkedAll registers its state as a
    // CHILD on each parent token's state.  `children` lists the child states this
    // state must cancel when IT cancels (downward cascade); `parents` lists the
    // parent states this state is registered on (kept so the child can UNREGISTER
    // itself at dispose, before it signals its own tokens — the UAF-safe order).
    // Every pointer in either list is a RETAINED reference (bz_cancel_link): a
    // parent keeps each child alive while it may still cascade into it, and a
    // child keeps each parent alive so it can find-and-remove itself at dispose.
    // Both lists are guarded by the file-global g_cancel_link_mu (below), which
    // serialises registration and unregistration against cascade firing so a
    // parent's cascade never writes into a freed child.
    std::vector<bz_cancel_state_t*> children;
    std::vector<bz_cancel_state_t*> parents;
    // #1413 (stdlib §6.1): CancellationToken.Register callback list.  A callback is
    // a Bezel `() -> ()` closure cell (runtime-managed, §28.9 refcounted): Register
    // stores it with the transferred +1, a cancel FIRES it (calls fn(env)) exactly
    // once and RELEASES the +1, and Subscription.Dispose unregisters it (releasing
    // the +1) if it has not yet fired.  This is the closure-list analogue of the
    // event machinery's bz_event_source_t handler list, but guarded by the same
    // g_cancel_link_mu as the cascade lists so the list is mutated under the lock
    // and FIRED via snapshot-and-drain OUTSIDE the lock (the cascade's discipline).
    struct callback_t { void* closure; int64_t token; };
    std::vector<callback_t> callbacks;
    int64_t next_cb_token{0};        // monotonic Subscription token (>0)
    // #7956 (stdlib §6.7 / spec §30.8): pending cancellable delays waiting on
    // this token.  A `Task.Delay(ms, token)` registers one waiter here; the
    // cancellation path (bz_cancel_state_signal) drains the list and completes
    // each waiter with OperationCanceledException, so the delay OBSERVES the
    // cancellation at the cancellation (spec §30.8: the inner call observes the
    // request and completes with OperationCanceledException) rather than at its
    // own deadline.  Guarded by the same file-global g_cancel_link_mu as
    // `callbacks`, and drained by the same snapshot-and-drain discipline.
    std::vector<bz_delay_wait_t*> delay_waits;
    // #1413: CancelAfter / WithCancelAfter reschedule + cancel-on-dispose generation.
    // Each CancelAfter bumps this and captures the new value in its BzTimer entry; at
    // fire time only the entry whose captured generation still matches actually
    // signals — a rescheduled (CancelAfter-twice → later-call-wins) or disposed
    // source's stale timer entry no-ops.  It lives on the STATE cell (not the source)
    // because the timer entry retains the state cell, so it stays readable after the
    // source is freed — no separate shared owner needed.
    std::atomic<uint64_t> timer_gen{0};
};
struct bz_subscription_t {
    // fix #8533 (§28.5, v0.357): the runtime type tag — word 0 is
    // bz_subscription_vtable, so a `Subscription` held in an `IDisposable`
    // slot is disposed by the class protocol (slot 2 =
    // bz_subscription_obj_dispose, then the caller reclaims the node) instead
    // of having its source pointer called as a vtable.
    void*              vtable;
    bz_event_source_t* src;          // event source (null for a Register callback sub)
    int64_t            token;
    bool               disposed;
    // #1413: non-null → a CancellationToken.Register subscription.  Dispose routes
    // to bz_ctoken_unregister(cancel_state, token) instead of the event path.  The
    // subscription RETAINS this cell (bz_cancel_state_retain) so Dispose can find
    // and remove the callback even after the source itself is gone; it is released
    // here at Dispose.  calloc/zero-init leaves it null for every event Subscribe.
    bz_cancel_state_t* cancel_state;
};

// ---- shared decimal accessors ----
// Helper: extract the unsigned 96-bit mantissa as __uint128_t.
static inline __uint128_t dec_mantissa(const bz_decimal_t* d) {
    return ((__uint128_t)d->hi32 << 64) |
           ((__uint128_t)d->mid32 << 32) |
           (__uint128_t)d->lo32;
}

// Helper: get scale (0..28) from flags.
static inline uint32_t dec_scale(const bz_decimal_t* d) {
    return (d->flags >> 16) & 0xFF;
}

// Helper: get sign bit.
static inline int dec_sign(const bz_decimal_t* d) {
    return (d->flags >> 31) & 1;
}

// ---- promoted globals (defined in bezel_runtime_concurrency.cpp) ----
extern BzScheduler* g_scheduler;
extern bz_domain_t* g_main_domain;
extern thread_local bz_domain_t* g_current_domain;

// ---- promoted file-local helpers (defs stay in their home TU) ----
void  bz_set_exc(void* vtable);                               // decimal_guid
// Half-to-even (banker's) rounding of a decimal mantissa — the ONE rounding
// operation the decimal runtime uses: stdlib §9.3 (`Decimal.Round`) and §2.18's
// decimal midpoint rule (the F/P/E format specifiers round midpoints the same
// way). Defined in bezel_runtime_decimal_guid.cpp; used by bz_decimal_round
// there and by the P/E branches of bz_decimal_to_string_fmt in the time TU.
__uint128_t dec_round_mantissa_half_even(__uint128_t m, uint32_t remove);
void* bz_make_string(const char* buf, int64_t len);          // time
void  domain_ref(bz_domain_t* dom);                          // concurrency
bz_domain_t* bz_main_domain_get();                           // concurrency
void  bz_cancel_state_retain(bz_cancel_state_t* s);          // concurrency
void  bz_cancel_state_release(bz_cancel_state_t* s);         // concurrency
void  bz_ctoken_unregister(bz_cancel_state_t* s, int64_t tok); // concurrency
std::mutex& bz_sub_live_mutex();                             // events
std::unordered_set<void*>& bz_sub_live_set();                // events
void* bz_task_make_oce(void* oce_vtable);                    // concurrency
void  bz_timer_schedule_after(int64_t ms, std::function<void()> cb); // concurrency (#9055)
// fix #9377 (§30.13, v0.359, ruling B): the startup thread's process-edge waits give
// the main domain's claim up while they block. `bz_startup_claim_suspend`
// returns true when THIS thread held the claim and released it; the caller
// then calls `bz_startup_claim_resume` after the wait, holding no runtime
// lock a continuation could need. Both are no-ops on every other thread.
bool  bz_startup_claim_suspend();                            // concurrency
void  bz_startup_claim_resume();                             // concurrency

#endif // BEZEL_RUNTIME_INTERNAL_HPP
