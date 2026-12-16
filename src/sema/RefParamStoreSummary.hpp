#pragma once

// fix-forward #9457 (§22.3 / §28.3 / §28.9, v0.360) — the NARROW side
// channel that carries the CALLEE-side store-discipline choice between the
// two places that cannot ask the codegen directly.
//
// THE QUESTION. §22.3's copy-in / copy-out bracket around an indexer or
// property `ref` argument copies the element's value into the callee's slot.
// The copy-in takes a reference of its own and the write-back gives that
// reference back ONLY when the CALLEE's own store takes a reference of its
// own (§28.9: one reference in, one out). So the CALLER must know the
// callee's store discipline, and the CALLEE must know the caller's bracket
// protocol.
//
// THE ONE DECISION. `Emitter::closureRefParamStoreDisciplineFires` (codegen)
// answers it, and BOTH sides ask it: the callee side asks it of the method
// that owns the formal, the call site asks it of the callee. The shipped
// commit (4f4a34741) decided the bracket's protocol at the CALL SITE and the
// callee's discipline in the CALLEE BODY — two copies of one question — and
// they disagreed exactly where the caller cannot see the real body: the
// non-author review measured an IMPORTED callee (REGRESSION R1) and an
// INTERFACE-dispatched callee (REGRESSION R2) aborting with "refcount
// over-release (closure)" where the base was clean.
//
// THIS FILE carries the answer across the two boundaries the codegen cannot
// cross by itself:
//
//   * LOCAL -> LIBRARY. The codegen publishes a LOCAL method's mask while the
//     method's body is emitted; the METADATA BUILDER reads it and ships it in
//     the library's metadata blob (§2.5 / §2.6). A caller that imports the
//     library cannot see the library's body, so the LIBRARY must say what its
//     own callee does.
//
//   * LIBRARY -> IMPORTER. The MODULE LOADER reads the blob's mask back and
//     records it here; the codegen reads it when it lowers a call to the
//     imported method, and the call site's bracket then mirrors the library's
//     own store discipline.
//
// A method is either local or imported, never both, so ONE table serves both
// directions without a collision.
//
// WHY A TABLE AND NOT A FIELD ON `sema::MethodSymbol`. `Symbol.hpp` is
// included by EVERY test translation unit (through `sema/ExprTypecheck.hpp` ->
// `SemaContext.hpp`), so a field there rebuilds the whole 2782-file codegen
// test area — hours of build time for one bit. This header is included by
// four translation units (the codegen backend, the two module-layer ones
// and the driver, which resets it), so it costs four.
//
// THREAD-SAFETY. One compilation is single-threaded (the AOT test harness
// forks a child per compile, so each child has its own table), and the table
// lives for one compilation only (`reset`, called by the driver).

#include <cstdint>
#include <unordered_map>

namespace bezel::sema {
struct MethodSymbol;
}  // namespace bezel::sema

namespace bezel::refstore {

// The mask of the formals for which the CALLEE-side store discipline fires —
// bit `i` set means "a store through formal `i` takes the aliased slot's own
// reference" (load-old / retain-or-transfer-new / store-new / release-old).
using Mask = std::uint64_t;

namespace detail {
// The one table. An inline function's local static is ONE entity across
// every translation unit that includes this header (C++17 [basic.def.odr]),
// so the publishers and the readers see the same table.
inline std::unordered_map<const bezel::sema::MethodSymbol*, Mask>& table() {
    static std::unordered_map<const bezel::sema::MethodSymbol*, Mask> t;
    return t;
}
}  // namespace detail

// Publish a method's mask. The codegen publishes a LOCAL method's own
// choice (the library's record of what its callee does); the module loader
// publishes an IMPORTED method's mask (that record, read back from the
// blob).
inline void publish(const bezel::sema::MethodSymbol* ms, Mask mask) {
    if (!ms) return;
    detail::table()[ms] = mask;
}

// The mask recorded for `ms`, or 0 when nothing was recorded. Zero is the
// BASE store discipline (a plain store) — the right answer for a library
// compiled before this fix, whose callee does exactly that.
inline Mask maskOf(const bezel::sema::MethodSymbol* ms) {
    if (!ms) return Mask(0);
    auto it = detail::table().find(ms);
    return it == detail::table().end() ? Mask(0) : it->second;
}

// ---------------------------------------------------------------------------
// fix #9589 (§25 / §28.3 / §28.9, v0.360) — the SECOND table: the mask of the
// by-value VALUE-SHAPED parameters (a record's, a choice's) the callee's body
// provably does NOT let outlive the call — bit `i` set means "the caller may
// release its own +1 of the argument it passed at `i` once the call returns".
//
// It rides the same two boundaries as the store mask above, for the same
// reason: an IMPORTED callee's body is invisible to its caller, so the caller
// cannot work out the verdict `Emitter::isCalleeValueParamNonEscaping` reaches
// for a LOCAL callee, and without it every imported by-value parameter reads
// "escapes" — the caller keeps the argument alive, a leak (issue #9589). The
// LIBRARY records its own verdict (the codegen publishes it while compiling the
// module; the metadata builder ships it, §2.5 / §2.6) and the IMPORTER reads
// it back (the module loader publishes it; the codegen consults it).
//
// A callee with no recorded verdict — a library compiled before this fix —
// answers 0: every parameter escapes, the conservative (leak-over-UAF)
// direction, exactly what the importer answered before.
// ---------------------------------------------------------------------------
namespace detail {
inline std::unordered_map<const bezel::sema::MethodSymbol*, Mask>&
nonEscapeTable() {
    static std::unordered_map<const bezel::sema::MethodSymbol*, Mask> t;
    return t;
}
}  // namespace detail

inline void publishNonEscape(const bezel::sema::MethodSymbol* ms, Mask mask) {
    if (!ms) return;
    detail::nonEscapeTable()[ms] = mask;
}

inline Mask nonEscapeMaskOf(const bezel::sema::MethodSymbol* ms) {
    if (!ms) return Mask(0);
    auto it = detail::nonEscapeTable().find(ms);
    return it == detail::nonEscapeTable().end() ? Mask(0) : it->second;
}

// ---------------------------------------------------------------------------
// fix #10730 (§9 "Value receivers are borrows" / §28.3 / §28.9, v0.361) — the
// THIRD table: the RECEIVER verdict of a VALUE-SHAPED member — "the member's
// own body does not let its receiver's runtime-managed payload outlive the
// call".
//
// It rides the same two boundaries as the two masks above, for the same
// reason. A member call on a by-value RECORD parameter is a READ of that
// parameter only when the member's body leaves no unowned alias of the
// receiver's payload behind (`Emitter::isCalleeValueReceiverNonEscaping`,
// the receiver-mode walk). For a LOCAL member the compiler walks the body;
// for an IMPORTED member the body is invisible, so the walk cannot answer
// and every imported member read "escapes" — the caller kept the argument
// alive for ever, a leak even for a read-only body (issue #10730). The
// LIBRARY records its own verdict (the codegen publishes it while compiling
// the module; the metadata builder ships it, §2.5 / §2.6) and the IMPORTER
// reads it back (the module loader publishes it; the codegen consults it).
//
// A member with no recorded verdict — a library compiled before this fix —
// answers "escapes": the conservative (leak-over-UAF) direction, exactly
// what the importer answered before.
//
// The verdict is a BOOL, not a mask: the question is about the member's
// RECEIVER, not about one of its parameters.
// ---------------------------------------------------------------------------
namespace detail {
inline std::unordered_map<const bezel::sema::MethodSymbol*, bool>&
receiverNonEscapeTable() {
    static std::unordered_map<const bezel::sema::MethodSymbol*, bool> t;
    return t;
}
}  // namespace detail

inline void publishReceiverNonEscape(const bezel::sema::MethodSymbol* ms,
                                      bool nonEscaping) {
    if (!ms) return;
    detail::receiverNonEscapeTable()[ms] = nonEscaping;
}

inline bool receiverNonEscapeOf(const bezel::sema::MethodSymbol* ms) {
    if (!ms) return false;
    auto it = detail::receiverNonEscapeTable().find(ms);
    return it != detail::receiverNonEscapeTable().end() ? it->second : false;
}

// fix-forward #9457 (second, §2.5 / §2.6): empty the tables. The driver calls
// it as each compilation creates its `SemaContext`, BEFORE the module loader
// publishes the imported masks — so a mask published for a symbol of an
// earlier compilation in the same process (keyed by an address that a later
// compilation's symbol may reuse) can never be read back as the later
// symbol's.
inline void reset() {
    detail::table().clear();
    detail::nonEscapeTable().clear();
    detail::receiverNonEscapeTable().clear();
}

}  // namespace bezel::refstore
