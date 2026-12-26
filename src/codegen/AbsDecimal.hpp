#pragma once

// fix #11555 (§4.4 / §6.4, stdlib §9.3, v0.377): the absolute value of a
// `decimal` — the ONE runtime path BOTH spellings of `Abs` use.
//
// WHY A FREE FUNCTION AND NOT AN `Emitter` MEMBER. `class Emitter`'s member
// count is ratcheted (scripts/check_emitter_member_count.py) because every
// member is visible to every codegen file; this predicate needs only the
// operand, the builder, the runtime's function table and the slots it
// reads — so it lives here, once, for the STATIC spelling (`Math.Abs`,
// LlvmBackend_Calls.cpp) and the INSTANCE one (`x.Abs()`,
// LlvmBackend_Exprs.cpp). One decision, both spellings: the two spellings of
// one operation must not drift apart again.
//
// THE DECISION. A `decimal` is a STRUCT (spec §4.4), not an integer: the
// integer path's `icmp slt` and `neg` are malformed IR for it ("Both
// operands to ICmp instruction are not of the same type!"). The runtime
// owns the decimal's own arithmetic: `bz_decimal_cmp` orders two decimals
// and `bz_decimal_neg` negates one. So the absolute value is the negation
// when the value compares below zero, else the value itself — and the
// negation CANNOT overflow, because a decimal's range is symmetric about
// zero (stdlib §9.3: `MinValue` is `-MaxValue`).
//
// THE SLOTS. The runtime reads and writes its operands THROUGH pointers, so
// the operands need slots. `allocSlot` is the caller's `entryAlloca`: an
// ENTRY-BLOCK slot, so a call inside a loop body does not grow the stack on
// every iteration.

#include <llvm/IR/Constants.h>
#include <llvm/IR/IRBuilder.h>
#include <llvm/IR/Instructions.h>
#include <llvm/IR/Type.h>
#include <llvm/IR/Value.h>

#include "codegen/RuntimeFunctions.hpp"

namespace bezel::codegen {

// The absolute value of the `decimal` `x`: the runtime's negation when `x`
// compares below zero, else `x` itself.
//
// `allocSlot` allocates an entry-block slot of the given type.
template <typename AllocaFn>
inline llvm::Value* absDecimalValue(llvm::IRBuilder<>& b, RuntimeFunctions& rt,
                                     llvm::Value* x, AllocaFn allocSlot) {
    if (!x) return nullptr;
    llvm::Type* decTy = x->getType();
    llvm::LLVMContext& ctx = b.getContext();
    llvm::PointerType* ptr = llvm::PointerType::get(ctx, 0);
    // The sign: the runtime's own order, against zero.
    llvm::AllocaInst* xSlot = allocSlot(decTy);
    llvm::AllocaInst* zeroSlot = allocSlot(decTy);
    b.CreateStore(x, xSlot);
    b.CreateStore(llvm::Constant::getNullValue(decTy), zeroSlot);
    auto* cmpFn = rt.declare("bz_decimal_cmp", llvm::Type::getInt32Ty(ctx),
                              {ptr, ptr});
    llvm::Value* cmp = b.CreateCall(cmpFn, {xSlot, zeroSlot}, "abs.dec.cmp");
    llvm::Value* isNeg = b.CreateICmpSLT(
        cmp, llvm::ConstantInt::get(cmp->getType(), 0), "abs.dec.isneg");
    // The negation: the runtime's own.
    llvm::AllocaInst* outSlot = allocSlot(decTy);
    auto* negFn = rt.declare("bz_decimal_neg", llvm::Type::getVoidTy(ctx),
                              {ptr, ptr});
    b.CreateCall(negFn, {xSlot, outSlot});
    llvm::Value* neg = b.CreateLoad(decTy, outSlot, "abs.dec.neg");
    return b.CreateSelect(isNeg, neg, x, "abs.dec.result");
}

}  // namespace bezel::codegen
