#pragma once

#include "llvm/IR/IRBuilder.h"

#include <algorithm>
#include <set>
#include <vector>

namespace llvm {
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
    std::set<unsigned> freedCells_;
};

}  // namespace bezel::codegen
