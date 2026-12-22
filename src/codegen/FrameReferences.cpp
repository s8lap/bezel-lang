#include "codegen/FrameReferences.hpp"

#include "codegen/RefCounting.hpp"

namespace bezel::codegen {

void FrameReferences::emitRetainParameterHolds(llvm::IRBuilder<>& b,
                                               RefCounting& refs,
                                               llvm::Value* frame) const {
    for (unsigned field : holds_)
        refs.emitRetainValue(
            b.CreateLoad(b.getPtrTy(),
                         b.CreateStructGEP(frameTy_, frame, field),
                         "frame.hold"),
            RcKind::Closure, nullptr, {});
}

void FrameReferences::emitReleaseParameterHolds(llvm::IRBuilder<>& b,
                                                RefCounting& refs,
                                                llvm::Value* frame) const {
    for (auto it = holds_.rbegin(); it != holds_.rend(); ++it) {
        llvm::Value* slot = b.CreateStructGEP(frameTy_, frame, *it);
        refs.emitReleaseValue(b.CreateLoad(b.getPtrTy(), slot, "frame.hold"),
                              RcKind::Closure, nullptr, {});
        b.CreateStore(llvm::ConstantPointerNull::get(b.getPtrTy()), slot);
    }
}

void FrameReferences::emitFreeCells(llvm::IRBuilder<>& b,
                                    llvm::Function* freeFn,
                                    llvm::Value* frame) const {
    for (unsigned field : freedCells_) {
        llvm::Value* slot =
            b.CreateStructGEP(frameTy_, frame, field, "cell.heldf");
        b.CreateCall(freeFn, {b.CreateLoad(b.getPtrTy(), slot, "cell.held")});
        b.CreateStore(llvm::ConstantPointerNull::get(b.getPtrTy()), slot);
    }
}

}  // namespace bezel::codegen
