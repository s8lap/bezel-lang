#pragma once

#include "llvm/IR/IRBuilder.h"

#include <algorithm>
#include <map>
#include <optional>
#include <set>
#include <unordered_map>
#include <utility>
#include <vector>

namespace llvm {
class AllocaInst;
class Function;
class StructType;
class Value;
}  // namespace llvm

namespace bezel::codegen {

class RefCounting;

// What ONE state-machine frame, of an async method (§30.1) or of an iterator
// (§29.3), owns through its fields and its teardown must give back: function
// values (§28.9) and capture cells (§27.5). The class knows the fields, not the
// language rules that make the frame an owner: the emitter registers a field
// when it stores a reference there.
//
// It is plain data plus the code it emits, so the emitter saves, resets and
// restores it with the rest of the frame (BEZEL_SM_FRAME_MEMBERS).
class FrameReferences {
public:
    // Where the frame keeps `slot`, a slot of the body: in a field (never
    // field 0, the vtable), or in its spill area (`field` is 0).
    struct Place {
        llvm::AllocaInst* slot = nullptr;
        unsigned field = 0;
        bool operator==(const Place& o) const {
            return field == o.field && (field || slot == o.slot);
        }
    };
    // A function value that the scope end of the body's variable (or temporary)
    // releases. A variable that no lambda captures has it in `place`. A
    // captured one has its capture cell there (§27.5), once the capture site has
    // run, and `own` is the variable's own slot.
    struct Local {
        Place place;
        bool cell = false;
        std::optional<Place> own;
        // The own slot holds a reference beside the cell's. Otherwise it holds
        // the value only while there is no cell, and is stale after that.
        bool ownCounted = false;
    };

    FrameReferences() = default;
    explicit FrameReferences(llvm::StructType* frameTy) : frameTy_(frameTy) {}

    // PARAMETER HOLDS. The frame outlives the call that made it, so it holds
    // each function-typed parameter for its own life (§28.14, frame residence).
    void addParameterHold(unsigned field) { holds_.push_back(field); }
    bool holdsParameter(unsigned field) const {
        return std::find(holds_.begin(), holds_.end(), field) != holds_.end();
    }

    // `frame` is a byte copy of another frame of this type: give it a
    // reference of its own on each parameter.
    void emitRetainParameterHolds(llvm::IRBuilder<>& b, RefCounting& refs,
                                  llvm::Value* frame) const;
    // Release each parameter and null its field.
    void emitReleaseParameterHolds(llvm::IRBuilder<>& b, RefCounting& refs,
                                   llvm::Value* frame) const;

    // LOCALS. A suspension copies the body's slots into the fields, and from then
    // on the frame owns the references; a resume copies them back, and this
    // moves the ownership back with them. So a field is non-null only while the
    // frame owns what it holds. A slot in the spill area needs nothing: it IS
    // the body's slot, and a release nulls it.
    void emitTakeBack(llvm::IRBuilder<>& b, llvm::Value* frame,
                      const std::vector<Local>& locals) const;
    // `l` is live at a suspension the enumeration can be abandoned at. The
    // teardown releases every registered local, whichever suspension it finds:
    // the fields of the others are null. So its slot starts null here, for the
    // suspensions on paths that never declare it.
    void addLocal(const Local& l);
    // The teardown function being emitted works on copies of the fields, which
    // a `finally` it replays may assign. A local is released from its copy.
    void beginTeardown() { copies_.clear(); }
    void addTeardownCopy(unsigned field, llvm::AllocaInst* copy) {
        copies_[field] = copy;
    }
    // The spill area hangs off field `ptrField`; `fields` maps a slot that was
    // moved there to its type and index.
    struct SpillArea {
        unsigned ptrField;
        const std::unordered_map<llvm::AllocaInst*,
                                 std::pair<llvm::StructType*, unsigned>>& fields;
    };
    // Release every local, the last registered first, and null what held it.
    void emitReleaseLocals(llvm::IRBuilder<>& b, RefCounting& refs,
                           llvm::Function* releaseCellFn, llvm::Value* frame,
                           const SpillArea& spill) const;

    // CAPTURE CELLS that the scope end of the captured variable FREES (#10451).
    // That scope end nulls the field, so a field still set at the teardown is
    // the cell of a scope that never ended: the enumeration was abandoned
    // (§29.7). A COUNTED cell is released instead, and is not registered here.
    void addFreedCell(unsigned field) { freedCells_.insert(field); }
    // Free each cell and null its field. Runs after every disposal the frame
    // owes, because those read the captured value through the cell.
    void emitFreeCells(llvm::IRBuilder<>& b, llvm::Function* freeFn,
                       llvm::Value* frame) const;

private:
    llvm::StructType* frameTy_ = nullptr;
    std::vector<unsigned> holds_;
    std::vector<Local> locals_;
    std::set<llvm::AllocaInst*> nullAtEntry_;
    std::map<unsigned, llvm::AllocaInst*> copies_;
    std::set<unsigned> freedCells_;
};

}  // namespace bezel::codegen
