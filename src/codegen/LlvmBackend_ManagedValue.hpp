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
// `FullExprScope`, `CleanupBranchScope`) live in LlvmBackend_impl.hpp beside
// the lane-G machinery they re-express; the retain and the release of a kind
// are in RefCounting.hpp. Step P0.3 adds the type-directed ones: `rcKindOf`
// (what a value of a type carries), `componentPlanOf` (`ComponentPlan`, the
// managed leaves of an aggregate) and `emitPlanLeaves` (`LeafOp`).

#include <cstddef>
#include <cstdint>
#include <memory>
#include <set>
#include <vector>

namespace llvm {
class AllocaInst;
class Value;
}  // namespace llvm

namespace bezel::ast { struct Expr; }

namespace bezel::sema {
struct Symbol;
struct TypeRef;
struct TypeSymbol;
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

// The emission-time state of every cleanup (design note 2.4: forward at most
// once, and a region's arms merged by `CleanupBranchScope`). It holds no LLVM
// state, so its region structure is checked on its own
// (tests/codegen/managed_value_branch_regions_9543_test.cpp).
class CleanupLedger {
public:
    // A new Active cleanup. Ids start at 1; 0 is never a cleanup.
    std::uint32_t push() {
        states_.push_back(CleanupState::Active);
        return static_cast<std::uint32_t>(states_.size() - 1);
    }
    bool active(std::uint32_t id) const {
        return id != 0 && id < states_.size() &&
               states_[id] == CleanupState::Active;
    }
    // Record a forward of `id`. False, and nothing changes, when `id` is not
    // Active: a forward of a forwarded cleanup, a compiler defect.
    bool forward(std::uint32_t id) {
        if (!active(id)) return false;
        states_[id] = CleanupState::Forwarded;
        log_.push_back(id);
        return true;
    }

    // RAII around a region whose arms are mutually exclusive paths (the two
    // arms of a conditional). `nextArm()` between two arms: a cleanup that
    // existed when the region opened and that an arm forwarded is Active
    // again for the next arm, and Forwarded after the region (forwarded on
    // any path means forwarded after it; the run-time null store makes the
    // path that did not forward safe). A region with ONE arm (the right of
    // `and` / `or` / `??`, a `?.` tail) needs no scope: forwarded on its
    // one path is the state it leaves.
    class Region {
    public:
        explicit Region(CleanupLedger& l)
            : l_(l), entryId_(static_cast<std::uint32_t>(l.states_.size())),
              mark_(l.log_.size()) {}
        Region(const Region&) = delete;
        Region& operator=(const Region&) = delete;
        void nextArm() { collectArm(); }
        ~Region() {
            collectArm();
            for (std::uint32_t id : forwarded_) {
                l_.states_[id] = CleanupState::Forwarded;
                l_.log_.push_back(id);
            }
        }

    private:
        void collectArm() {
            for (std::size_t i = mark_; i < l_.log_.size(); ++i) {
                std::uint32_t id = l_.log_[i];
                if (id < entryId_ &&
                    l_.states_[id] == CleanupState::Forwarded) {
                    forwarded_.push_back(id);
                    l_.states_[id] = CleanupState::Active;
                }
            }
            l_.log_.resize(mark_);
        }
        CleanupLedger& l_;
        std::uint32_t entryId_;
        std::size_t mark_;
        std::vector<std::uint32_t> forwarded_;
    };

    // A TEST CHAIN: `if` / `elif` conditions, `case` arm tests (pattern,
    // binding, `when` guard). Test k runs on every path into its own body and
    // into every later arm (§19.4, v0.362: "Arms are evaluated in textual
    // order", so a declined arm's pattern test and guard have run before the
    // next arm is tried), so it is a PREFIX of them, not a sibling.
    // Only the bodies are siblings. So the regions NEST: `afterTest()` opens a
    // region whose arms are {body k | everything after body k}, and
    // `afterBody()` moves the innermost region to its second arm. A forward
    // made by test k therefore stays Forwarded in body k and in every later
    // test and body, while a forward made by body k does not reach body k+1.
    // The regions close innermost first (`close()` or the destructor).
    class TestChain {
    public:
        explicit TestChain(CleanupLedger& l) : l_(l) {}
        TestChain(const TestChain&) = delete;
        TestChain& operator=(const TestChain&) = delete;
        ~TestChain() { close(); }
        void afterTest() { regions_.push_back(std::make_unique<Region>(l_)); }
        void afterBody() {
            if (!regions_.empty()) regions_.back()->nextArm();
        }
        void close() {
            while (!regions_.empty()) regions_.pop_back();
        }

    private:
        CleanupLedger& l_;
        std::vector<std::unique_ptr<Region>> regions_;
    };

private:
    std::vector<CleanupState> states_{CleanupState::Active};  // [0] unused
    // The ids forwarded since the innermost open region began, so it can merge.
    std::vector<std::uint32_t> log_;
};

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
    // #9543 step F1: no cleanup releases this reference any more (there
    // was no block to park it in, or it is the kept value of a root cleanup
    // scope), so the first slot that takes it ADOPTS it: `retainFnValue` and
    // `forward` emit no retain for it.
    bool adopt_ = false;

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
    // Owned by a cleanup this value can still be handed to.
    bool parked() const { return own_ == Ownership::Owned && cleanup_.valid(); }
    bool adopts() const { return adopt_; }
    ManagedValue adopted() const {
        ManagedValue m = *this;
        m.adopt_ = true;
        return m;
    }
    // The same reference under another value (the `Object` view of a
    // function value is the cell's own reference).
    ManagedValue rebased(llvm::Value* v) const {
        ManagedValue m = *this;
        m.v_ = v;
        return m;
    }
};

// `retainForSlot`'s two writes: an Init stores into a slot that holds
// nothing; an Assign releases what the slot held, after the store.
enum class SlotWrite : std::uint8_t { Init, Assign };

// The operations on the managed leaves of an aggregate (design note 2.7, step
// P0.3): the COPY retains every leaf; the RELEASE releases every leaf and
// stores null into its slot. COUNT (fix #8101) changes nothing: it counts the
// string leaves that are a given string (`LeafCount`). PASS, KEEP and SETTLE
// (fix #6288, §37.8, v0.387) act on string leaves only: the function that
// returns the aggregate gives up its reference to each (PASS leaves a string
// with no other holder floating, KEEP leaves it counted), and SETTLE is for a
// receiver that does not count what it keeps (see bezel_runtime.h).
enum class LeafOp : std::uint8_t {
    Retain, Release, Count, Pass, Keep, Settle
};

// What `LeafOp::Count` looks for, and the i64 slot it adds one to for each leaf
// that is that string (the same reference, not equal text).
struct LeafCount {
    llvm::Value* str = nullptr;
    llvm::Value* countSlot = nullptr;
};

// A string temporary given to a call (fix #8101), and the number of references
// to it before the call; null when the result holds no string.
struct StringArgTemp {
    llvm::Value* str = nullptr;
    llvm::Value* refs = nullptr;
};

// The calls whose result one expression or statement only reads or drops
// (`Emitter::k8ResultReadCalls_`), claimed while it is lowered.
struct ResultReadClaims {
    explicit ResultReadClaims(std::set<const ast::Expr*>& all) : all(all) {}
    ResultReadClaims(const ResultReadClaims&) = delete;
    ResultReadClaims& operator=(const ResultReadClaims&) = delete;
    ~ResultReadClaims() {
        for (const ast::Expr* c : mine) all.erase(c);
    }
    void add(const ast::Expr* call) {
        if (call && all.insert(call).second) mine.push_back(call);
    }
    std::set<const ast::Expr*>& all;
    std::vector<const ast::Expr*> mine;
};

// Which leaves of ONE kind a walk of a component plan visits. (A walk of the
// kind Aggregate visits every managed leaf; see `ComponentPlan::everyLeaf`.)
//  * Positions: the plan's reach for the kind (`stringReach` /
//    `closureReach`), what every scope-end release and its copy visit today.
//  * NullableStringSlots: Positions, and the slots of a `[N]string?` at the
//    walked address itself (fix #10221). Release only.
//  * EveryString: with the kind Aggregate, the `string` leaves only, wherever
//    they are (`ComponentPlan::everyString`, fix #6288).
enum class LeafReach : std::uint8_t {
    Positions, NullableStringSlots, EveryString
};

// What a component plan describes: a type with no components, a record (its
// storage members), a choice (each case's payload, selected by the active
// case), an inline array (each slot) or a `DictionaryEntry` (its key and
// value; the type has no declaration).
enum class PlanShape : std::uint8_t {
    Scalar, Record, Choice, InlineArray, DictEntry
};

// The managed components of a type (design note 2.7, step P0.3), built by
// `Emitter::componentPlanOf` under the substitution active where it is asked.
// It is a tree: a non-nullable record, choice or inline-array component
// carries its own plan, built under the enclosing record's substitution.
//
// A leaf is classified as written (`RcKind` of the type itself, no further
// substitution): that is the reading every component helper made before the
// plan existed, and the plan does not change what any of them emits.
//
// The REACH flags record which leaves the existing positions visit, because
// they differ by leaf kind, and the plan makes the difference visible instead
// of hiding it in each helper:
//   * `stringReach`: a `string` leaf reachable through non-nullable records,
//     choices that are not generic declarations, and inline arrays (an inline
//     array's own leaf must be non-nullable). A choice's payload that is an
//     inline array is not followed.
//   * `closureReach`: a function-typed leaf reachable through non-nullable
//     records only.
//   * `anyLeaf`: a `string` or function-typed leaf through every
//     non-nullable aggregate component, generic choices included; what
//     `rcKindOf` reads. A `DictionaryEntry` is not followed.
//   * `everyLeaf`: a `string` or function-typed leaf anywhere in the value:
//     also a slot of a `[N]string?`, the value of a nullable component (when
//     it has one), an inline array in a choice's payload, a generic choice,
//     and a `DictionaryEntry`. It is what the Aggregate walk visits: the walk
//     of a place that keeps a copy of a value and takes the copy's references
//     itself. The place takes and gives back by this one walk, so the two
//     sides cannot disagree. There are two: a box (§8.6) and a channel's item
//     cell (§30.15, fix #10880).
struct ComponentPlan {
    struct Component {
        // Resolved under the enclosing plan's substitution.
        const sema::TypeRef* type = nullptr;
        // Record: the storage member. Its struct index is read when the code
        // is emitted, after the record's layout exists.
        const sema::Symbol* member = nullptr;
        // Choice: the payload slot.
        unsigned slot = 0;
        // The component's own kind: String, Closure, ObjectView or None.
        RcKind leaf = RcKind::None;
        // The plan of a non-nullable aggregate component.
        std::shared_ptr<const ComponentPlan> nested;
        // What only `everyLeaf` counts: the plan of the value inside a nullable
        // aggregate component, or of an aggregate whose type names a type
        // parameter below its head (`[2]T`), read at the instantiation.
        std::shared_ptr<const ComponentPlan> full;
        const ComponentPlan* whole() const {
            return full ? full.get() : nested.get();
        }
    };
    struct Case {
        bool declared = false;    // the case has a declaration (tag = index)
        bool ownsString = false;  // `stringReach` of this case's payload
        std::vector<Component> payload;
    };
    PlanShape shape = PlanShape::Scalar;
    const sema::TypeRef* type = nullptr;
    const sema::TypeSymbol* decl = nullptr;  // Record / Choice
    std::vector<Component> fields;           // Record, in storage order;
                                             // DictEntry: key, value
    std::vector<Case> cases;                 // Choice, in tag order
    Component element;                       // InlineArray: every slot
    int count = -1;                          // InlineArray: N; negative if unknown
    bool generic = false;                    // Choice: a generic declaration
    bool stringReach = false;
    bool closureReach = false;
    bool anyLeaf = false;
    bool everyLeaf = false;
    bool everyString = false;                // `everyLeaf`, `string` leaves only
};

// A variable's own references to the strings of the record value it holds
// (fix #6288, §37.8, v0.387): `slot` has the value that the references were
// taken for, of type `type`, and is released where the variable's scope ends.
struct AggregateHold {
    llvm::AllocaInst* slot = nullptr;
    const sema::TypeRef* type = nullptr;
    llvm::Function* fn = nullptr;  // the function whose body has the variable
};

}  // namespace bezel::codegen
