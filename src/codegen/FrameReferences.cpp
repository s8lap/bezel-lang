#include "codegen/FrameReferences.hpp"

#include "codegen/RefCounting.hpp"
#include "codegen/RuntimeFunctions.hpp"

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
        storeNullAtEntry(p.slot);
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

void storeNullAtEntry(llvm::AllocaInst* slot) {
    llvm::IRBuilder<> b(slot->getParent(), std::next(slot->getIterator()));
    b.CreateStore(llvm::ConstantPointerNull::get(b.getPtrTy()), slot);
}

void emitFrameCopies(llvm::IRBuilder<>& b, llvm::StructType* frameTy,
                     llvm::Value* frame,
                     const llvm::MapVector<llvm::AllocaInst*, unsigned>& fields,
                     FrameCopy dir) {
    std::vector<std::pair<llvm::AllocaInst*, unsigned>> slots(fields.begin(),
                                                              fields.end());
    std::stable_sort(slots.begin(), slots.end(),
                     [](const auto& x, const auto& y) {
                         return x.second < y.second;
                     });
    llvm::MDNode* mark = llvm::MDNode::get(b.getContext(), {});
    for (const auto& [slot, field] : slots) {
        llvm::Value* place = b.CreateStructGEP(frameTy, frame, field);
        const bool save = dir == FrameCopy::Save;
        llvm::Value* from = save ? slot : place;
        llvm::LoadInst* value = b.CreateLoad(slot->getAllocatedType(), from);
        llvm::StoreInst* copy = b.CreateStore(value, save ? place : slot);
        value->setMetadata(kFrameCopyMark, mark);
        copy->setMetadata(kFrameCopyMark, mark);
    }
}

llvm::Function* cellDropFn(RuntimeFunctions& runtime, CellDrop how,
                           llvm::LLVMContext& ctx) {
    const char* name = how == CellDrop::Release ? "bz_cell_release"
                       : how == CellDrop::ReleaseString
                           ? "bz_cell_release_string"
                           : "free";
    return runtime.declare(name, llvm::Type::getVoidTy(ctx),
                           {llvm::PointerType::get(ctx, 0)});
}

void emitCellReleaseStrings(llvm::IRBuilder<>& b, RuntimeFunctions& runtime,
                            llvm::Value* cell, unsigned count) {
    b.CreateCall(runtime.declare("bz_cell_release_strings", b.getVoidTy(),
                                 {b.getPtrTy(), b.getInt64Ty()}),
                 {cell, b.getInt64(count)});
}

void FrameReferences::emitDropCells(llvm::IRBuilder<>& b,
                                    RuntimeFunctions& runtime,
                                    RefCounting& refs,
                                    llvm::Value* frame) const {
    for (const auto& [field, how] : cells_) {
        llvm::Value* slot =
            b.CreateStructGEP(frameTy_, frame, field, "cell.heldf");
        llvm::Value* cell = b.CreateLoad(b.getPtrTy(), slot, "cell.held");
        if (how == CellDrop::FreeString) {
            llvm::Function* fn = b.GetInsertBlock()->getParent();
            auto* live = llvm::BasicBlock::Create(b.getContext(), "cell.str", fn);
            auto* next = llvm::BasicBlock::Create(b.getContext(), "cell.drop", fn);
            b.CreateCondBr(b.CreateIsNull(cell), next, live);
            b.SetInsertPoint(live);
            refs.emitReleaseValue(b.CreateLoad(b.getPtrTy(), cell),
                                  RcKind::String, nullptr, {});
            b.CreateBr(next);
            b.SetInsertPoint(next);
        }
        b.CreateCall(cellDropFn(runtime, how, b.getContext()), {cell});
        b.CreateStore(llvm::ConstantPointerNull::get(b.getPtrTy()), slot);
    }
}

}  // namespace bezel::codegen
