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

void FrameReferences::emitTakeBack(llvm::IRBuilder<>& b, llvm::Value* frame,
                                   const std::vector<Local>& locals) const {
    auto null = [&](const Place& p) {
        if (p.field)  // a slot in the spill area IS the body's slot
            b.CreateStore(llvm::ConstantPointerNull::get(b.getPtrTy()),
                          b.CreateStructGEP(frameTy_, frame, p.field));
    };
    for (const Local& l : locals) {
        null(l.place);
        if (l.own) null(*l.own);
    }
}

void FrameReferences::addLocal(const Local& l) {
    auto startNull = [this](const Place& p) {
        // The spill area is allocated zeroed.
        if (!p.field || !nullAtEntry_.insert(p.slot).second) return;
        llvm::IRBuilder<> b(p.slot->getParent(), std::next(p.slot->getIterator()));
        b.CreateStore(llvm::ConstantPointerNull::get(b.getPtrTy()), p.slot);
    };
    startNull(l.place);
    if (l.own) startNull(*l.own);
    // A captured variable is a plain one at the suspensions before its capture
    // site: one entry, the captured form, covers both.
    for (Local& have : locals_) {
        if (have.place == l.place && have.cell == l.cell) return;
        if (!l.cell && have.own && *have.own == l.place) return;
        if (l.cell && !have.cell && l.own && have.place == *l.own) {
            have = l;
            return;
        }
    }
    locals_.push_back(l);
}

void FrameReferences::emitReleaseLocals(llvm::IRBuilder<>& b, RefCounting& refs,
                                        llvm::Function* releaseCellFn,
                                        llvm::Value* frame,
                                        const SpillArea& spill) const {
    auto* null = llvm::ConstantPointerNull::get(b.getPtrTy());
    llvm::Value* area = nullptr;       // the spill area, once it is needed
    llvm::AllocaInst* noArea = nullptr;  // a null slot, for a frame without one
    auto spillSlot = [&](llvm::AllocaInst* slot) -> llvm::Value* {
        auto at = spill.fields.find(slot);
        if (at == spill.fields.end()) return nullptr;
        if (!area) {
            llvm::BasicBlock& entry =
                b.GetInsertBlock()->getParent()->getEntryBlock();
            llvm::IRBuilder<> eb(&entry, entry.begin());
            noArea = eb.CreateAlloca(b.getPtrTy(), nullptr, "frame.nospill");
            b.CreateStore(null, noArea);
            area = b.CreateLoad(
                b.getPtrTy(), b.CreateStructGEP(frameTy_, frame, spill.ptrField),
                "frame.spill");
        }
        return b.CreateSelect(
            b.CreateIsNull(area), noArea,
            b.CreateStructGEP(at->second.first, area, at->second.second));
    };
    auto addressOf = [&](const Place& p) -> llvm::Value* {
        if (!p.field) return spillSlot(p.slot);
        auto copy = copies_.find(p.field);
        if (copy != copies_.end()) return copy->second;
        return b.CreateStructGEP(frameTy_, frame, p.field);
    };
    auto release = [&](llvm::Value* v) {
        refs.emitReleaseValue(v, RcKind::Closure, nullptr, {});
    };
    for (auto it = locals_.rbegin(); it != locals_.rend(); ++it) {
        llvm::Value* at = addressOf(it->place);
        if (!at) continue;
        llvm::Value* held = b.CreateLoad(b.getPtrTy(), at, "frame.local");
        if (llvm::Value* own = it->own ? addressOf(*it->own) : nullptr) {
            llvm::Value* value = b.CreateLoad(b.getPtrTy(), own, "frame.own");
            release(it->ownCounted
                        ? value
                        : b.CreateSelect(b.CreateIsNull(held), value, null));
            b.CreateStore(null, own);
        }
        if (it->cell)
            b.CreateCall(releaseCellFn, {held});
        else
            release(held);
        b.CreateStore(null, at);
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
