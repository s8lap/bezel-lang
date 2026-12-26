#pragma once

// fix #11495 (§6.1, v0.377): the MinValue guard for an integer ABSOLUTE
// VALUE — the ONE guard the two spellings of `Abs` share.
//
// WHY A FREE FUNCTION AND NOT AN Emitter MEMBER. `class Emitter`'s member
// count is ratcheted (scripts/check_emitter_member_count.py) because every
// member is visible to every codegen file; this predicate needs only the
// operand and a builder, so it lives here, once, for BOTH spellings — the
// STATIC one (`Math.Abs`, LlvmBackend_Calls.cpp) and the INSTANCE one
// (`x.Abs()`, LlvmBackend_Exprs.cpp). One decision, both spellings: the two
// spellings of one operation must not drift apart again. MEASURED (base
// `5b51dbbaa`): the instance spelling had NO guard, so `x.Abs()` at
// `long.MinValue` returned `-9223372036854775808` (the negative minimum —
// not an absolute value at all) where `Math.Abs` raised
// `System.OverflowException`.
//
// THE DECISION. §6.1: "Operators `+`, `-`, `*`, `/`, `mod`, unary `-`, `++`,
// and `--` on integer types are checked for overflow. An operation whose
// mathematical result is not representable in the result type raises
// `OverflowException`." The absolute value of a SIGNED integer type's
// MINIMUM is not representable in that type, so the operation faults there.
//
// `v` is the operand at its own width; the condition is `v == MIN` for the
// SIGNED minimum of that width. The CALLER decides the operand's
// SIGNEDNESS: the condition is meaningful only for a signed operand — an
// unsigned value has no negative minimum, and its bit pattern would make
// the condition fire on values that are perfectly representable (byte 128
// has the bit pattern of -128), so an unsigned operand must not be asked.

#include <cstdint>
#include <limits>

#include "llvm/IR/Constants.h"
#include "llvm/IR/IRBuilder.h"
#include "llvm/IR/Value.h"

namespace bezel::codegen {

// The condition "the operand is the SIGNED minimum of its own width" — the
// one value whose absolute value is not representable in that width.
// Null when the operand is not an integer value of a width this guard
// knows (a `decimal` is a struct; a width above 64 bits has no signed
// minimum this guard can name).
inline llvm::Value* absIsMinValue(llvm::IRBuilder<>& b, llvm::Value* v) {
    if (!v || !v->getType()->isIntegerTy()) return nullptr;
    const unsigned bits = v->getType()->getIntegerBitWidth();
    if (bits == 0 || bits > 64) return nullptr;
    // The SIGNED minimum of the width: -(2^(bits-1)).
    const std::int64_t minV =
        bits == 64 ? std::numeric_limits<std::int64_t>::min()
                   : -(static_cast<std::int64_t>(1) << (bits - 1));
    llvm::Value* minConst = llvm::ConstantInt::getSigned(v->getType(), minV);
    return b.CreateICmpEQ(v, minConst, "abs.ismin");
}

}  // namespace bezel::codegen
