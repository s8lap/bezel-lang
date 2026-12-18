#pragma once

// #9543 (§28.9, v0.361): the managed-value vocabulary of the uniform
// ownership design (design note `uniform-plus-one-managed-values.md`, step
// P0.1). §28.9 puts `string`, boxed values and function values in the
// runtime-managed tier and leaves the mechanism to the implementation; this
// implementation counts references. The types below make the ownership of a
// lowered value a property of the VALUE, decided once by its producer:
//
//   * a value is Owned (+1, with a cleanup that will release it), Borrowed
//     (+0: something else keeps it alive to the K8 boundary of §28.3.11) or
//     Trivial (nothing to count);
//   * a consumer takes the +1 with `forward` (an Owned value's cleanup is
//     switched off; a Borrowed value is retained), uses it at +0 with
//     `borrow`, and stores it with `retainForSlot`;
//   * a cleanup is a slot on `disposeStack_` that is null when it holds
//     nothing, so every exit edge runs the same release (load, release,
//     store null).
//
// The `Emitter` members that operate on these types (`pushCleanup`,
// `deactivateCleanup`, `forward`, `borrow`, `retainForSlot`, `releaseSlot`,
// `emitRetainValue`, `emitReleaseValue`, `FullExprScope`,
// `CleanupBranchScope`) live in LlvmBackend_impl.hpp beside the lane-G
// machinery they re-express.

#include <cstdint>

namespace llvm {
class AllocaInst;
class Value;
}  // namespace llvm

namespace bezel::sema {
struct Symbol;
}  // namespace bezel::sema

namespace bezel::codegen {

// The kind of runtime-managed reference a value carries (§28.9, v0.361).
enum class RcKind : std::uint8_t {
    None,        // not runtime-managed: ints, class references, Type, ...
    String,      // bz_string*
    Closure,     // function value
    Box,         // boxed value type (§8.6)
    ObjectView,  // static type Object / interface: referent decided at run time
    Aggregate,   // record / choice / inline array with managed components
};

enum class Ownership : std::uint8_t {
    Trivial,   // RcKind::None, or a constant (null, a string literal)
    Borrowed,  // +0: something else keeps it alive until the K8 boundary
    Owned,     // +1: this value has a cleanup that will release it
};

// Emission-time state of one cleanup (design note 2.4, invariant 4). A
// cleanup is Active from its push until a consumer forwards it; forwarding
// a Forwarded cleanup, or borrowing one, is a compiler defect.
enum class CleanupState : std::uint8_t { Active, Forwarded };

// A position on the cleanup stack. `scope` / `index` locate its `Disposal`
// on `disposeStack_` (both ~0u for a cleanup parked where no scope is open,
// until step P0.2 opens a root scope in every body); `id` keys its
// emission-time `CleanupState`; `slot` is the cleanup's slot, null when the
// cleanup is inactive at run time.
struct CleanupHandle {
    std::uint32_t scope = ~0u;
    std::uint32_t index = ~0u;
    std::uint32_t id = 0;
    llvm::AllocaInst* slot = nullptr;
    bool valid() const { return slot != nullptr && id != 0; }
};

// A lowered value with its ownership. A cheap, copyable value type: two
// copies name the same cleanup, so forwarding is CHECKED (each cleanup may be
// forwarded at most once), not trusted.
class ManagedValue {
    llvm::Value* v_ = nullptr;
    RcKind kind_ = RcKind::None;
    Ownership own_ = Ownership::Trivial;
    // Borrowed from this stable local's slot (design note 2.5, rule P1);
    // null otherwise. No producer sets it before step F1.
    const sema::Symbol* slotRoot_ = nullptr;
    CleanupHandle cleanup_;  // valid iff own_ == Owned

public:
    static ManagedValue trivial(llvm::Value* v) {
        ManagedValue m;
        m.v_ = v;
        return m;
    }
    static ManagedValue borrowed(llvm::Value* v, RcKind k,
                                 const sema::Symbol* slotRoot = nullptr) {
        ManagedValue m;
        m.v_ = v;
        m.kind_ = k;
        m.own_ = k == RcKind::None ? Ownership::Trivial : Ownership::Borrowed;
        m.slotRoot_ = slotRoot;
        return m;
    }
    static ManagedValue owned(llvm::Value* v, RcKind k, CleanupHandle h) {
        ManagedValue m;
        m.v_ = v;
        m.kind_ = k;
        m.own_ = Ownership::Owned;
        m.cleanup_ = h;
        return m;
    }
    llvm::Value* value() const { return v_; }  // a +0 view; never transfers
    RcKind kind() const { return kind_; }
    Ownership ownership() const { return own_; }
    bool isOwned() const { return own_ == Ownership::Owned; }
    const sema::Symbol* slotRoot() const { return slotRoot_; }
    const CleanupHandle& cleanup() const { return cleanup_; }
};

// `retainForSlot`'s two writes: an Init stores into a slot that holds
// nothing; an Assign releases what the slot held, after the store.
enum class SlotWrite : std::uint8_t { Init, Assign };

}  // namespace bezel::codegen
