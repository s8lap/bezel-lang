#include "codegen/LlvmBackend_impl.hpp"
#include "codegen/OwningReturnFaces.hpp"
#include "codegen/BuiltinFaceDispatch.hpp"
#include "codegen/InterfaceVariance.hpp"
#include "codegen/ExprQueries.hpp"  // fix #7114 round 2: indexExprInReceiverChain
#include <llvm/Support/SaveAndRestore.h>
#include "codegen/RefCounting.hpp"
#include "codegen/TypeIdentity.hpp"
#include "codegen/TypeInstantiator.hpp"
#include "codegen/WitnessResolver.hpp"
#include "codegen/LlvmBackend_ExtHeadThis.hpp"  // fix #10151: the ONE `this`-in-extension-body receiver type (§26.4 positional head binding)
#include "codegen/LlvmBackend_Console.hpp"  // fix #10608: the ONE built-in console-stream property-read classifier (the `Object` view)
#include "sema/GenericParams.hpp"  // fix #3143: the ONE both-sources generic-param walk (§14.1/§12.9/§2.5)
#include "sema/Sendability.hpp"  // isDeclarationlessBuiltinClassType
#include "sema/WithFamily.hpp"  // fix #11173: builtinRecordComponents — §9.1/§31.4/stdlib §4.8 the built-in records' DECLARED components
#include "sema/TypeSpelling.hpp"  // fix #10661: the refusal names the argument's and the formal's type

namespace bezel::codegen {

llvm::Type* Emitter::lowerPrimitive(sema::PrimitiveType p) {
    using P = sema::PrimitiveType;
    switch (p) {
        case P::Bool:   return i1();
        case P::Float:  return llvm::Type::getFloatTy(llvm_);
        case P::Double: return llvm::Type::getDoubleTy(llvm_);
        // CG25: integer widths (§5). Char is a 32-bit code point.
        case P::Byte: case P::SByte:   return llvm::Type::getInt8Ty(llvm_);
        case P::Short: case P::UShort: return llvm::Type::getInt16Ty(llvm_);
        case P::Long: case P::ULong:   return i64();
        case P::Int: case P::UInt: case P::Char:
                                       return i32();
        // §4.4 fix #521: decimal is a 128-bit value type { i32 lo, i32 mid, i32 hi, i32 flags }.
        // Layout is .NET-compatible: 96-bit mantissa (lo/mid/hi) + scale + sign in flags.
        case P::Decimal:               return runtimeTypes_.decimalStructType();
        // CG27a (§4.6): string is a reference type — pointer to bz_string.
        case P::String:                return ptrTy();
        // §8.1: Object is the universal reference root — every reference type
        // reaches it via its heap representation, so an Object-typed value is a
        // heap pointer (like string above), not a scalar. Lowering it to a
        // pointer is what lets a type test (§12.7/§17.4) on an Object/Object?
        // operand load its vtable and compare descriptors; without this the
        // operand was an i32 and the type test's ICmp against a null pointer
        // aborted the compiler (#399).
        case P::Object:                return ptrTy();
        default:                       return i32();
    }
}


bool Emitter::isUnsignedPrim(sema::PrimitiveType p) {
    using P = sema::PrimitiveType;
    return p == P::Byte || p == P::UShort || p == P::UInt ||
           p == P::ULong || p == P::Char;
}


// #814 / §6.2 / §5.1: the signedness of a binary integer OPERATION (the
// comparison predicate, the overflow/div/rem intrinsic) is the signedness of the
// COMMON (promoted) type, not "either operand is unsigned". §6.2 promotes the
// narrower operand to the larger type; the common type is unsigned ONLY when
// BOTH operands are unsigned — if either is signed, the unsigned operand widens
// to a signed type (byte→int, uint→long per the §5.1 table; `ulong + long` has
// no common integer type and is a §6.2 compile error), so the operation is
// signed. (Earlier this OR'd the operands, so `byte < int(-3)` used ICmpULT and
// `byte + int(-3)` used uadd_with_overflow — treating the negative value as a
// huge unsigned → wrong boolean / spurious OverflowException.)
//
// NOTE: per-operand WIDENING (zext vs sext of the narrower operand) and the
// fill of a right-SHIFT use a *different* signedness — each operand's own (and,
// for shift, the LEFT operand's). Those sites use isUnsignedTargetExpr directly.
bool Emitter::isUnsignedBinOperand(const ast::BinaryExpr& bin) {
    // per §8.4/§10.3 (#1189): typeRefIsUnsigned also recognises a Named-kind
    // enum operand (its signedness is its underlying primitive's), so a
    // relational comparison of two unsigned-backed enums selects icmp ult.
    auto unsignedExpr = [&](const ast::Expr* e) {
        if (!e) return false;
        // §11.8 (v0.176, #807): a T-typed operand under a constraint-operator
        // dispatch — resolve the type parameter to its concrete substitution
        // so a `T = uint/ulong` specialization selects the unsigned ops.
        return isUnsignedTargetExpr(*e);
    };
    return unsignedExpr(bin.left.get()) && unsignedExpr(bin.right.get());
}


bool Emitter::isUnsignedTargetExpr(const ast::Expr& e) {
    // per §8.4/§10.3 (#1189): include a Named-kind enum target, whose signedness
    // is that of its underlying primitive (byte/ushort/uint/ulong → unsigned).
    // §11.8 (v0.176, #807): resolve a T-typed operand through the active
    // substitution first (constraint-operator dispatch on T = uint/ulong).
    // fix #6838 (§5.4, §10.3, v0.340): sema records no exprType for `this`
    // inside an enum member (CG30), so the signedness of an unsigned-backed
    // enum receiver (`int(this)` on a byte enum's 200) was read as signed and
    // sign-extended to -56. Recover the enum the same way enumTypeOf does.
    if (!ctx_.exprType(e))
        if (const sema::TypeSymbol* et = enumTypeOf(e))
            return enumIsUnsigned(et);
    return typeRefIsUnsigned(resolveTypeParamRef(ctx_.exprType(e)));
}


bool Emitter::isCharTargetExpr(const ast::Expr& e) {
    // §6.6/§5.2 (#1961): the compound/increment write-back applies the §5.2
    // code-point narrowing only for a `char` target. Resolve a T-typed target
    // through the active substitution first (a generic body specialized on
    // T = char), mirroring isUnsignedTargetExpr.
    //
    // §7.11 (#2888): `char?` is included. The pre-#2888 `!rt->nullable` clause
    // was correct only while a `char?` LHS never reached emitCompoundOp — the
    // open-coded #1964 lifting in lowerStmt computed its own `isCharU` from the
    // target TypeRef and passed it down. emitCompoundOp now owns the lifting,
    // unwraps the `{i8, i32}` payload BEFORE its char arm and passes this flag
    // through, so excluding `char?` here would drop §5.2's code-point check on
    // the both-present branch — a silently invalid `char`, which is the
    // type-invariant violation #1961 exists to prevent. This predicate's ONLY
    // consumers are emitCompoundOp's `charTarget` argument.
    const sema::TypeRef* rt = resolveTypeParamRef(ctx_.exprType(e));
    return rt && rt->kind == sema::TypeRef::Kind::Primitive &&
           rt->primitive == sema::PrimitiveType::Char;
}


llvm::Value* Emitter::lvalueAddr(const ast::Expr& target, llvm::Type*& elemTy,
                                 llvm::Value** outRecvPtr) {
    // fix #7114 (round 2, §23.4 / §3.6 rule 2 / §14.1, v0.377): the §23.4
    // refusal for an index over a collection that declares NO indexer, in a
    // position where the index expression is NOT lowered as a value — the
    // RECEIVER of a member access. The WRITE path (`x[0].V := 9`) reaches
    // this function and never reaches the collection path, so the question
    // is asked here, through the ONE checked resolver the collection path
    // uses — the same one `lowerExprInner`'s READ path uses
    // (`src/codegen/LlvmBackend_Exprs.cpp`), whose own comment carries the
    // measurement and the legal twins.
    if (const ast::IndexExpr* ix = expr_queries::indexExprInReceiverChain(&target)) {
        bool refused = false;
        collectionIndexerReceiverTypeChecked(*ix, &refused);
        if (refused) return nullptr;
    }
    // fix #3090 (§12.7 / §8.6, v0.252): a §12.7 value-narrowed identifier
    // denotes the boxed VALUE, so its address is the box payload — not the
    // `Object` slot, whose bytes are the box POINTER. Checked FIRST, ahead of
    // the ref-param and local-slot arms, because those are exactly the arms
    // that would otherwise hand back the reference slot: `o[0]` inside
    // `if o is [3]int then … end` reached the inline-array arm below with
    // `elemTy == ptr`, failed its `dyn_cast<ArrayType>`, and the whole read
    // dropped (#3079's "argument failed to lower" note, or #2434's
    // zero-initialized slot). Declines — returning nullptr — for every read
    // that is not one, so no other lvalue changes.
    //
    // A direct reassignment `o := …` cannot reach this arm: §12.7's
    // "Reassignment within the controlled block invalidates the narrowing" is
    // implemented in sema by erasing the narrowing BEFORE the assignment
    // target is visited (ExprTypecheck.cpp's AssignmentStmt arm), so the
    // target identifier carries its declared `Object` type and the predicate
    // declines. A `ref`/`out` argument is likewise erased (#1188).
    //
    // A write THROUGH the narrowed binding (`o[0] := 9`, whose lvalue chain is
    // rooted here) does reach this arm, and lands in the box payload — coherent
    // (readable back through the same binding) but not something §12.7 or §8.6
    // decides; §23.5 rejects the structurally identical indexer-result shape.
    // Recorded as a spec question rather than settled in code: **#3117**.
    //
    // ⚠ NOTE FOR THE NEXT READER: this arm EMITS IR (one `load` of the slot and
    // one `GEP`) before the pure-lookup arms below, so `lvalueAddr` is no longer
    // side-effect-free to ask "is this an lvalue?" of. It is harmless — the load
    // reads the slot the un-narrowed read would have read anyway and never
    // dereferences the box, so a caller that discards the answer leaves dead but
    // valid instructions, and LLVM CSEs duplicates from repeated queries on the
    // same operand. It fires only for a §12.7 value-narrowed identifier; every
    // other target returns nullptr before any instruction is built.
    if (llvm::Value* p = narrowedBoxPayloadAddr(target, elemTy)) return p;
    // CG50: a ref/out parameter — its address is the incoming pointer.
    if (llvm::Value* a = refParamAddr(target, elemTy)) return a;
    if (llvm::AllocaInst* slot = localSlot(target)) {
        // §27.5: a captured ("boxed") local's address is its shared cell.
        return boxedStorage(slot, elemTy);
    }
    if (auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(&target)) {
        // fix #4646 (§22.16, v0.307): forward the #1039 receiver out-parameter
        // so an `obj.P := v` caller can name the receiver the §22.16 setter
        // boundary must evaluate the invariant over. `fieldAddr` lowers
        // `ma->target` exactly once and hands back that same pointer, so the
        // boundary check and the field store observe one evaluation of the
        // receiver expression — re-lowering it at the call site would duplicate
        // its side effects. Null for every other caller (the default), which is
        // what `fieldAddr` already does with a null `outRecvPtr`.
        if (llvm::Value* a = fieldAddr(*ma, elemTy, outRecvPtr)) return a;
    }
    if (llvm::GlobalVariable* gv = staticFieldGlobal(target)) {
        // #720 / §22.13 / #1513: a static-field lvalue (write or compound
        // assign) is a "first use" — lazily initialize the owning type (or,
        // for a generic instantiation's per-instantiation global, the SHARED
        // cross-module instantiation state, §2.8.3 rule 4) BEFORE the access,
        // so a write-before-read is not later clobbered by the lazy initializer.
        if (auto giIt = genericInstGlobalKeyOf_.find(gv);
            giIt != genericInstGlobalKeyOf_.end()) {
            emitEnsureGenericInstStaticInit(giIt->second);
        } else if (auto* sym = ctx_.exprSymbol(target)) {
            emitEnsureStaticInit(memberOwner(sym));
        }
        elemTy = gv->getValueType();
        return gv;
    }
    // §15.1: inline array element lvalue `a[i]`.
    if (auto* ix = dynamic_cast<const ast::IndexExpr*>(&target)) {
        if (ix->target && !ix->indices.empty() && ix->indices[0].value) {
            llvm::Type* arrSlotTy = nullptr;
            llvm::Value* arrAddr = lvalueAddr(*ix->target, arrSlotTy);
            if (arrAddr && arrSlotTy) {
                if (auto* arrTy = llvm::dyn_cast<llvm::ArrayType>(arrSlotTy)) {
                    llvm::Value* idx = lowerExpr(*ix->indices[0].value);
                    if (idx) {
                        // Bounds check (§15.1): IndexOutOfRangeException.
                        uint64_t sz = arrTy->getNumElements();
                        llvm::Value* idx64 = idx->getType()->isIntegerTy(64)
                            ? idx : builder_.CreateSExt(idx, i64());
                        llvm::Value* oor = builder_.CreateICmpUGE(
                            idx64, builder_.getInt64(sz), "arr.wr.oor");
                        emitGuardThrow(oor, "IndexOutOfRangeException");
                        elemTy = arrTy->getElementType();
                        return builder_.CreateGEP(
                            arrTy, arrAddr, {builder_.getInt64(0), idx});
                    }
                }
            }
        }
    }
    return implicitFieldAddr(target, elemTy);
}


llvm::Value* Emitter::emitImplicitOne(llvm::Type* t) {
    if (!t) return nullptr;
    if (t->isFloatingPointTy()) return llvm::ConstantFP::get(t, 1.0);
    // §6.4: `decimal` is a STRUCT-typed primitive — `ConstantInt::get` does not
    // build a constant of that type at all.
    if (t == runtimeTypes_.decimalStructType()) return emitDecimalOne();
    if (t->isIntegerTy()) return llvm::ConstantInt::get(t, 1);
    // §7.11 (#2888): for a nullable value LHS the implicit `1` is the BARE
    // payload `1`, not a wrapped `T?`. §7.11, verbatim: "A mixed expression in
    // which one operand is `T?` and the other is the non-nullable `T` lifts as
    // well — the non-nullable operand is treated as present (never `null`)" —
    // which is exactly how emitCompoundOp's lifting arm reads a non-tagged
    // right operand. (`n++` on a `null` `int?` therefore stays `null`, per
    // §17.6's identification of `x++` with `x := x + 1`.)
    if (llvm::Type* pay = nullableValuePayloadTy(t)) return emitImplicitOne(pay);
    return nullptr;
}


// fix #2904 / §25.1 / §25.2 / §6.6: see the declaration comment in
// LlvmBackend_impl.hpp. §25.2 "Resolution", verbatim: "For `a <op> b` on
// non-primitive operands, the candidate set is the union of the `operator <op>`
// overloads declared on the **static types of both operands, including
// declarations inherited from their base classes** … Parameters match operands
// **in order** — there is no automatic commutation". So the target's type is
// searched first (the common LHS-declared case) and then the value's (#2156's
// RHS-declared shape, e.g. `operator *(int, Scale)` living on `Scale`), each
// through its own base chain.
sema::MethodSymbol* Emitter::findCompoundOperatorOverload(
        const std::string& binOp, const sema::TypeRef* leftTy,
        const sema::TypeRef* rightTy, const sema::Symbol* recorded) {
    if (binOp.empty()) return nullptr;
    // fix #2932 (§25.2, v0.240): the CLASS base chain of a type symbol, walked
    // by `classBaseOf`. `baseTypes` carries interfaces too; only a CLASS base
    // participates here (§11.8's static interface members are the
    // type-parameter path, resolved at instantiation, not this one).
    auto classBaseOf = [](const sema::TypeSymbol* t) -> const sema::TypeSymbol* {
        if (!t) return nullptr;
        for (const sema::TypeSymbol* b : t->baseTypes)
            if (b && b->kind == ast::TypeDeclKind::Class) return b;
        return nullptr;
    };
    // §25.2: match the operator's parameter types against the operand types IN
    // ORDER (left→param0, right→param1). Sema has already validated that the
    // compound is well-typed, so this only DISAMBIGUATES when one type declares
    // several overloads of the same token. A Primitive parameter matches a
    // Primitive operand by identity or §5.1 widening (fix #5063: NOT by kind
    // alone — see the note on the Primitive arm of `paramMatches` below for
    // why kind-only broke sema/codegen agreement on which overload is used).
    //
    // fix #2932 (§25.2, v0.240): a Named parameter matches a Named operand by
    // declaration OR by the operand's CLASS BASE CHAIN — §25.2, verbatim: "A
    // derived-typed operand satisfies a base-typed parameter by the ordinary
    // argument rules." The exact-declaration test this had was half of why
    // `n += d` with `operator +(int, Base)` and `d: Derived` aborted the
    // compile: even reaching the declaration on `Base`, `Derived` did not match
    // its `Base`-typed parameter. (Interface conformance is deliberately NOT
    // admitted here: the measured defect is the class chain, and widening to
    // interfaces would newly SELECT operators for shapes nothing has measured.)
    auto paramMatches = [&](sema::Symbol* paramSym,
                            const sema::TypeRef* operandTy,
                            bool exactOnly) -> bool {
        auto* ps = dynamic_cast<sema::ParameterSymbol*>(paramSym);
        if (!ps) return false;
        sema::TypeRef* pt = ps->declType ? ctx_.resolvedType(*ps->declType)
                                         : ps->resolvedDeclType;
        if (!pt || !operandTy) return false;
        if (pt->kind == sema::TypeRef::Kind::Named) {
            if (operandTy->kind != sema::TypeRef::Kind::Named) return false;
            // fix #6004 (§31.4 / §25.2, v0.338): a BUILT-IN exception type
            // (`Exception`, `ArgumentException`, …) has no TypeSymbol, so the
            // declaration test below can never match it — `v += d` with
            // `operator +(V, Exception)` found no overload here and fell into
            // emitCompoundOp's integer tail, which IR-verifier-aborted on the
            // record. Match by NAME, walking the operand's built-in base chain
            // (`ArgumentException` -> `Exception`): §25.2's "a derived-typed
            // operand satisfies a base-typed parameter", the same rule the
            // class chain below applies. The explicit `v := v + d` never
            // reached this search (lowerBinary reads sema's recorded operator).
            // fix #6004 (narrow, v0.338 §22.6 exact-beats-convert): `exactOnly`
            // admits only the operand's OWN type; the base-chain walk below is
            // the second pass, run only when no exact overload exists.
            if (!pt->declaration && !operandTy->declaration) {
                if (!isBuiltinExceptionTypeRef(pt) ||
                    !isBuiltinExceptionTypeRef(operandTy))
                    return false;
                // fix #6004 (narrow, v0.338 §22.6): nullability is part of the
                // match. The exact pass needs `T?`/`T` to agree; the base pass
                // also takes a `T?` parameter for a non-null operand as a
                // CONVERT candidate (nullable-widening), never the reverse.
                const bool nullMatch = pt->nullable == operandTy->nullable;
                const bool nullConvert =
                    !exactOnly && pt->nullable && !operandTy->nullable;
                if (!nullMatch && !nullConvert) return false;
                const std::string want(pt->astNode->name->parts.back());
                std::string cur(operandTy->astNode->name->parts.back());
                for (std::size_t guard = 0; !cur.empty() && guard < 64; ++guard) {
                    if (cur == want) return true;
                    if (exactOnly) return false;
                    std::string next;
                    for (const auto& [child, parent] : builtinExceptionHierarchy())
                        if (cur == child) { next = parent; break; }
                    cur = std::move(next);
                }
                return false;
            }
            if (!pt->declaration || !operandTy->declaration)
                return false;
            if (exactOnly) return pt->declaration == operandTy->declaration;
            std::unordered_set<const sema::TypeSymbol*> seen;
            for (const sema::TypeSymbol* t = operandTy->declaration;
                 t && seen.insert(t).second; t = classBaseOf(t))
                if (t == pt->declaration) return true;
            return false;
        }
        if (pt->kind == sema::TypeRef::Kind::Primitive) {
            if (operandTy->kind != sema::TypeRef::Kind::Primitive) return false;
            // fix #5063 (§5.1/§25.2/§22.6, v0.307): this used to match by KIND
            // ALONE ("numeric widening is downstream"), so this independent
            // codegen-side re-derivation could pick a DIFFERENT overload than
            // sema did whenever a type declares more than one primitive-
            // parameterized overload of the same operator token. Sema now runs
            // a two-pass "exact beats convert" search (§22.6) for the compound-
            // assignment path too, and — critically — only RETYPES the operand
            // expression via §5.1 constant narrowing when narrowing was the
            // candidate it actually chose; an exact match leaves the operand's
            // recorded type untouched. `rightTy`/`leftTy` here are read from
            // `ctx_.exprType(*as->value)` (see the three call sites in
            // LlvmBackend_Assign.cpp / LlvmBackend_Stmts.cpp), i.e. sema's
            // POST-narrowing type — so a kind-only match here could still
            // select an earlier-declared narrower-typed overload sema had
            // already passed over, leaving the operand at its wider,
            // un-narrowed width: `v *= 2` against BOTH `operator *(V, byte)`
            // and `operator *(V, int)` had sema resolve the exact `int`
            // overload (leaving the literal `int`-typed) while this search,
            // unchanged, still matched the `byte`-param overload FIRST by
            // declaration order — "Call parameter type does not match
            // function signature! i32 2 ... i8". Requiring identity or
            // widening (no narrowing — sema already applied any narrowing
            // needed, if at all) keeps this search's outcome consistent with
            // sema's.
            return pt->primitive == operandTy->primitive ||
                   sema::primitiveImplicitlyWidens(operandTy->primitive,
                                                    pt->primitive);
        }
        return false;
    };
    // fix #2932 (§25.2, v0.240): "including declarations inherited from their
    // base classes (a derived-typed operand reaches its base's operators …)".
    // The scan this function was extracted from (`#610`/`#2156`) looked at a
    // type's OWN members only, so a DERIVED-typed operand contributed no
    // candidates at all: measured on 20cc955, `n += d` with
    // `operator +(int, Base)` declared on `d`'s base ABORTED the compile
    // ("Call parameter type does not match function signature! … call
    // { i32, i1 } @llvm.sadd.with.overflow.i32(i32 %56, ptr %55)") while the
    // plain binary `n + d` one line above was correct — `lowerBinary` walks the
    // chain and this did not. §12.2's no-hiding rule "prevents a derived class
    // from redeclaring an operator token its base declares, so one chain
    // contributes no duplicate candidates" — so the FIRST match up the chain is
    // THE match and there is no ambiguity to resolve. The visited set guards a
    // malformed cyclic chain.
    // Every candidate on the chain of `ts`, in declaration order.
    auto hitsOnType = [&](const sema::TypeSymbol* ts, bool exactOnly) {
        std::vector<sema::MethodSymbol*> hits;
        std::unordered_set<const sema::TypeSymbol*> seen;
        for (const sema::TypeSymbol* t = ts; t && seen.insert(t).second;
             t = classBaseOf(t)) {
            for (sema::Symbol* m : t->members) {
                auto* ms = dynamic_cast<sema::MethodSymbol*>(m);
                if (ms && ms->isOperator && ms->operatorToken == binOp &&
                    ms->params.size() == 2 &&
                    paramMatches(ms->params[0], leftTy, exactOnly) &&
                    paramMatches(ms->params[1], rightTy, exactOnly))
                    hits.push_back(ms);
            }
        }
        return hits;
    };
    // fix #5205 (§22.6/§25.2, v0.313): sema ranked the overloads (exact beats
    // convert, ties rejected) and recorded the winner; honour it when it is an
    // operator of this token whose parameters accept the operands, so the two
    // searches cannot pick different overloads. Otherwise (generic-body
    // instantiations re-resolve) fall back to the search below.
    if (auto* rm = dynamic_cast<const sema::MethodSymbol*>(recorded))
        if (rm->isOperator && rm->operatorToken == binOp &&
            rm->params.size() == 2 &&
            paramMatches(rm->params[0], leftTy, /*exactOnly=*/false) &&
            paramMatches(rm->params[1], rightTy, /*exactOnly=*/false))
            return const_cast<sema::MethodSymbol*>(rm);
    // fix #6656 (§25.2 / §6.6, v0.339): the structural search above (and the
    // match it re-runs on the recorded winner) only understands user-declared
    // Named, primitive and built-in-exception parameters. A STDLIB, interface
    // or `Object` parameter (`operator +(V, StringBuilder)`, `(V, IEnumerable<int>)`,
    // `(V, IDisposable)`) matches nothing here, so the statement fell into
    // emitCompoundOp's integer tail and IR verification failed on a record
    // handed to llvm.sadd.with.overflow. Sema already ranked the overloads and
    // recorded the winner; when the search below finds no candidate of its
    // own, that recorded operator IS the answer.
    const sema::MethodSymbol* recordedOp = nullptr;
    if (auto* rm = dynamic_cast<const sema::MethodSymbol*>(recorded))
        if (rm->isOperator && rm->operatorToken == binOp && rm->params.size() == 2)
            recordedOp = rm;
    // fix #6004 (§22.6 exact-beats-convert, §25.2): a derived-typed operand
    // matches a base-typed parameter only when no overload takes the operand's
    // OWN type. Pass 1 admits exact matches only (on both operand types);
    // pass 2 admits the base-chain matches. Without the split, the first
    // declared base-typed overload won: `operator +(V, Exception)` declared
    // before `operator +(V, ArgumentException)` took an ArgumentException
    // operand, where sema's exact overload is the answer.
    const sema::TypeSymbol* lDecl =
        (leftTy && leftTy->kind == sema::TypeRef::Kind::Named)
            ? leftTy->declaration : nullptr;
    const sema::TypeSymbol* rDecl =
        (rightTy && rightTy->kind == sema::TypeRef::Kind::Named)
            ? rightTy->declaration : nullptr;
    //
    // fix #6004 (narrow): two base-chain candidates for a BUILT-IN exception
    // operand are ambiguous (`v := v + e` on the same overloads is sema-rejected
    // as ambiguous, §22.6), and the compound path has no sema check for such an
    // operand. Declining here (no overload) keeps the compile from picking by
    // declaration order; the caller then fails the same way the base did.
    // Two hits for a built-in operand are ambiguous in EITHER pass: sema's
    // compound path skips built-in parameters (the #5205 check), so codegen
    // must not pick one by declaration order. (Nullability-only overloads land
    // here: an exact pass sees both.)
    const bool builtinOperand =
        (leftTy && isBuiltinExceptionTypeRef(leftTy)) ||
        (rightTy && isBuiltinExceptionTypeRef(rightTy));
    for (const bool exactOnly : {true, false}) {
        for (const sema::TypeSymbol* d : {lDecl, rDecl}) {
            if (!d) continue;
            auto hits = hitsOnType(d, exactOnly);
            if (hits.empty()) continue;
            if (hits.size() > 1 && builtinOperand) return nullptr;
            return hits.front();
        }
    }
    return const_cast<sema::MethodSymbol*>(recordedOp);
}


// fix #2904 / §25.1 / §25.2 / §6.6: `emitCompoundOp` with the §25 overload arm
// in front of it — see the declaration comment in LlvmBackend_impl.hpp. The
// lookup must run BEFORE emitCompoundOp, not after it: emitCompoundOp's integer
// tail hands a record struct to `llvm.sadd.with.overflow`, which the IR verifier
// rejects, so the compile ABORTS rather than falling through to anything.
llvm::Value* Emitter::emitCompoundOpTyped(const std::string& op, llvm::Value* l,
                                          llvm::Value* r,
                                          const sema::TypeRef* leftTy,
                                          const sema::TypeRef* rightTy, bool fp,
                                          bool uns, bool charTarget,
                                          bool rUns,
                                          const sema::Symbol* recorded,
                                          const ast::Expr* rightExpr) {
    // fix #3924 (§6.6/§7.11/§17.6, v0.288): every accessor-mediated compound
    // assignment (block-form property, virtual/interface property, imported
    // indexer) funnels through this ONE function, but each caller lowers `r`
    // straight from its own RHS expression with no unwrap — so #3830's sema
    // change (reading a compound assignment's §7.4-NARROWED operand type)
    // reaches here too: `b.NP += m` for a narrowed-nullable local `m` handed
    // the still-tagged `{i8, T}` struct down to `emitCompoundOp`'s integer/
    // decimal tails exactly as the local/field/static call site in
    // LlvmBackend_Stmts.cpp did before its own #3924 fix (measured: a
    // block-form `int` property IR-verifier-aborted identically — "Call
    // parameter type does not match function signature!"). `rightTy` is
    // already the RHS's declared (un-narrowed) sema type every caller
    // threads in for the §25.2 overload lookup just below, so
    // `unwrapNarrowedNullableOperand`'s TypeRef overload needs no new
    // plumbing. Placed after the overload lookup: a user operator may take the
    // `T?` itself (fitUserOperatorArgs).
    if (sema::MethodSymbol* om =
            findCompoundOperatorOverload(op, leftTy, rightTy, recorded)) {
        // §25.1 / §25.2: dispatch to the user-defined binary operator with the
        // arguments in SOURCE order {target, value} — the §25.2 in-order match.
        // A failed call DECLINES (returns null) so the caller reports its own
        // diagnostic; falling through to emitCompoundOp would abort the compile
        // on malformed IR, which is the very defect this arm exists to remove.
        std::vector<llvm::Value*> args{l, r};
        // fix #6831 (§6.6, §7.11, §7.4, v0.340): a §7.4-narrowed nullable
        // record operand reaches a non-nullable formal as its payload.
        // §14.1: at the instantiation a derived operand names (see
        // `fitUserOperatorArgs`).
        TypeSubstitution::Scope operatorInst(
            subst_,
            fitUserOperatorArgs(om, args,
                                {leftTy, rightTy},
                                /*unwrap=*/true, {nullptr, rightExpr}));
        return emitMethodCall(om, args, /*baseQualified=*/false);
    }
    r = unwrapNarrowedNullableOperand(r, rightTy);
    // fix #8245 (stdlib §2.5, v0.355; §6.6): thread the operands' SEMA
    // types into `emitCompoundOp` so its DateTime / TimeSpan arm can see
    // them — the tick-domain check is a property of the TYPES, and the
    // lowered i64 word alone cannot say whether it is a DateTime or a plain
    // `long`. A null type on either side (the `++`/`--` spelling has no RHS
    // node) simply finds no stdlib value builtin, so the arm declines.
    return emitCompoundOp(op, l, r, fp, uns, charTarget, rUns, leftTy, rightTy);
}


// fix #8245 (stdlib §2.5, v0.355; §6.6): the COMPOUND form of stdlib §2.5's
// DateTime / TimeSpan operators — the arm `emitCompoundOp` dispatches to.
//
// §6.6, verbatim: "the statement `x op= e` is equivalent to `x := x op e` with
// the target evaluated once". The compound form IS the binary operator's
// computation, so it carries the binary operator's tick-domain check.
//
// stdlib §2.5, verbatim: "The `Add*` family, `Add`, `Subtract(span:
// TimeSpan)`, and `DateTime.FromTicks` raise `OverflowException` when the
// result falls outside `MinValue..MaxValue`: the condition is a data-dependent
// overflow of the tick domain" and "`DateTime.MinValue` is `0001-01-01T00:00:00`
// (`Ticks` 0) and `MaxValue` is the last tick of `9999-12-31` (`Ticks`
// 3155378975999999999), so every valid set of components names a value between
// them."
//
// And of the operators' `Kind` rule: "The `Add*` family, `Add`, `Subtract(span)`
// and the `+`/`-` operators with a `TimeSpan` keep the `DateTime` operand's
// `Kind`" — so the compound form's result keeps it too.
//
// THE TWO SHAPES. A `DateTime` is one i64 — the tick count in bits 0..61 and
// the `Kind` in bits 62..63 (dtTicksOf / dtKindBitsOf) — so the arithmetic runs
// over the TICK COUNTS and the result is re-composed with the operand's kind
// bits. A `TimeSpan` is one i64 too, but a PLAIN tick count (its domain is
// the whole signed 64-bit range: `MinValue` is `FromTicks(long.MinValue)` and
// `MaxValue` is `FromTicks(long.MaxValue)`), so its check is the ordinary i64
// overflow check the binary operator applies.
//
// The bounds are computed in i64 -- EXACT, where a double bound would round at
// these magnitudes -- so an admitted result can never wrap: `base + delta` is
// in the domain exactly when `delta` is in [-base, MaxValue - base], and
// `base - delta` is in the domain exactly when `delta` is in [base - MaxValue,
// base]. This is the very arithmetic `lowerBinary`'s DateTime arm performs
// (LlvmBackend_Exprs.cpp), which is why the two agree by construction.
//
// Returns null when the operands are not a stdlib value builtin pair — the
// ordinary compound path then owns the computation.
llvm::Value* Emitter::emitCompoundDateTimeTimeSpan(const std::string& op,
                                                    llvm::Value* l, llvm::Value* r,
                                                    const sema::TypeRef* leftTy,
                                                    const sema::TypeRef* rightTy) {
    if (!l || !r) return nullptr;
    if (!leftTy || !rightTy) return nullptr;
    if (op != "+" && op != "-") return nullptr;
    // A DateTime / TimeSpan is one i64 (a tick count); anything else is not
    // this arm's computation.
    if (!l->getType()->isIntegerTy(64) || !r->getType()->isIntegerTy(64))
        return nullptr;
    const sema::TypeRef* lt = resolveTypeParamRef(leftTy);
    const sema::TypeRef* rt = resolveTypeParamRef(rightTy);
    if (!lt || !rt) return nullptr;
    const std::string_view ln = builtinTypeName(lt);
    const std::string_view rn = builtinTypeName(rt);
    if (ln.empty() || rn.empty()) return nullptr;
    const bool dtOpSpan = (ln == "DateTime" && rn == "TimeSpan");
    const bool spanOpSpan = (ln == "TimeSpan" && rn == "TimeSpan");
    if (!dtOpSpan && !spanOpSpan) return nullptr;
    if (dtOpSpan) {
        // DateTime +- TimeSpan: the tick domain is [0, MaxValue] and the
        // result keeps the DateTime operand's Kind.
        llvm::Value* base = dtTicksOf(l);
        llvm::Value* delta = r;
        llvm::Value* ticks = nullptr;
        if (op == "+") {
            llvm::Value* lo = builder_.CreateNeg(base, "dt.cplus.lo");
            llvm::Value* hi = builder_.CreateSub(
                builder_.getInt64(kDateTimeMaxTicks), base, "dt.cplus.hi");
            llvm::Value* inRange = builder_.CreateAnd(
                builder_.CreateICmpSGE(delta, lo),
                builder_.CreateICmpSLE(delta, hi));
            emitGuardThrow(builder_.CreateNot(inRange), "OverflowException");
            ticks = builder_.CreateAdd(base, delta, "dt.cplus");
        } else {
            llvm::Value* lo = builder_.CreateSub(
                base, builder_.getInt64(kDateTimeMaxTicks), "dt.cminus.lo");
            llvm::Value* inRange = builder_.CreateAnd(
                builder_.CreateICmpSGE(delta, lo),
                builder_.CreateICmpSLE(delta, base));
            emitGuardThrow(builder_.CreateNot(inRange), "OverflowException");
            ticks = builder_.CreateSub(base, delta, "dt.cminus");
        }
        return dtCompose(ticks, dtKindBitsOf(l));
    }
    // TimeSpan +- TimeSpan: the domain IS the signed 64-bit tick range, so the
    // check is the i64 overflow check the binary operator applies (stdlib
    // §2.5's "the fault `TimeSpan`'s arithmetic above already raises").
    return op == "+"
               ? emitCheckedArith(llvm::Intrinsic::sadd_with_overflow, l, r)
               : emitCheckedArith(llvm::Intrinsic::ssub_with_overflow, l, r);
}

llvm::Value* Emitter::emitCompoundOp(const std::string& op, llvm::Value* l,
                            llvm::Value* r, bool fp, bool uns, bool charTarget,
                            bool rUns, const sema::TypeRef* leftTy,
                            const sema::TypeRef* rightTy) {
    // §7.11 (#2888): a nullable VALUE left operand. It must be tested FIRST —
    // ahead of the char arm, which would otherwise hand the whole tagged struct
    // to emitCharRangeCheck, and ahead of the integer tail, which handed it to
    // `llvm.sadd.with.overflow` (an IR-verifier abort:
    // "Call parameter type does not match function signature! … { i8, i32 }").
    //
    // §7.11, verbatim (the document's inline section links rendered as bare
    // `§N`): "A lifted binary operator produces `null` if *either* operand is
    // `null`", and "The runtime checks each operator already performs —
    // `OverflowException` on integer overflow (§6.1), `DivideByZeroException`
    // on integer or `decimal` division/`mod` by zero (§6.1) — apply only when
    // both operands are present (non-null); when the lifted result is `null` by
    // reason of a null operand, no underlying operation runs and no check
    // fires." That is a CONTROL-FLOW construct: a
    // hasValue-guarded branch whose present arm runs the ordinary checked
    // operation on the unwrapped payloads and rewraps, joined by a PHI with a
    // `null` incoming from the guard.
    //
    // THE ARM LIVES HERE, in the one function every compound/increment lowering
    // funnels through, rather than at the callers (#2888). It was open-coded in
    // exactly ONE of them — lowerStmt's `#1964` AssignmentStmt block — so every
    // ACCESSOR-mediated and COLLECTION spelling was a live defect: `b.NP += 3`
    // (lowerPropertyCompound), `b[0] += 4` (lowerIndexerCompoundCore),
    // `iface.P += 5.0` (the #481 arm of lowerStmt), the imported-property path
    // (lowerImportedPropertyCompoundCore) and `arr[0] += 3` / `dict[k] += 4`
    // (lowerCollectionIndexerCompound) all aborted the compile on malformed IR.
    // Putting it in the callers would have made SIX copies of one rule; #2883
    // had just made the same call for the `decimal` arm below.
    //
    // §7.11's "A mixed expression in which one operand is `T?` and the other is
    // the non-nullable `T` lifts as well — the non-nullable operand is treated
    // as present (never `null`)": a right operand that is not itself tagged
    // contributes a constant-true tag. For a `decimal?` LHS "is the RHS tagged"
    // cannot be "is it a struct", because the bare `decimal` payload is ALSO a
    // struct — it is "a struct that is not the bare `%bz.decimal`" (#2149),
    // which covers both a `decimal?` RHS and a nullable-INT RHS.
    if (llvm::Type* payTy = nullableValuePayloadTy(l->getType())) {
        llvm::Type* nty = l->getType();
        const bool decimalPayload = (payTy == runtimeTypes_.decimalStructType());
        llvm::Value* lTag = nullablePrimHasValue(l);   // i1
        llvm::Value* lPay = nullablePrimValue(l);      // payTy
        const bool rNullable =
            decimalPayload ? (r->getType()->isStructTy() &&
                              r->getType() != runtimeTypes_.decimalStructType())
                           : r->getType()->isStructTy();
        llvm::Value* rTag = rNullable ? nullablePrimHasValue(r)
                                      : builder_.getTrue();
        llvm::Value* rPay = rNullable ? nullablePrimValue(r) : r;
        llvm::Value* both = builder_.CreateAnd(lTag, rTag, "ncmp.both");
        auto* entryBB = builder_.GetInsertBlock();
        auto* opBB = llvm::BasicBlock::Create(llvm_, "ncmp.op", currentFn_);
        auto* endBB = llvm::BasicBlock::Create(llvm_, "ncmp.end", currentFn_);
        builder_.CreateCondBr(both, opBB, endBB);
        // --- opBB: BOTH present → the ordinary checked operation on payloads.
        builder_.SetInsertPoint(opBB);
        llvm::Value* pay = nullptr;
        if (decimalPayload) {
            // §6.4/§5.1 (#2141): an integer RHS (`d += 5`, or the unwrapped
            // payload of an `int?` RHS — #2149) §5.1-converts to `decimal`; a
            // decimal RHS is used as-is. §6.2 admits no decimal/binary-float
            // mixing, so sema has already rejected anything else.
            rPay = coerceNumericToType(rPay, runtimeTypes_.decimalStructType(), rUns);
            if (rPay->getType() == runtimeTypes_.decimalStructType())
                pay = emitDecimalArith(op, lPay, rPay);
        } else {
            // §5.1 widening of the RHS payload to the LHS payload width
            // (int→i64, int→double, float→double). Integer same-width and
            // narrowing cases are handled by the recursion itself, exactly as
            // on the non-nullable path.
            rPay = coerceNumericToType(rPay, payTy, rUns);
            // fix #8245 (stdlib §2.5, v0.355): the operands' TYPES travel down
            // the recursion, so the DateTime / TimeSpan arm below sees them on
            // the PAYLOADS (the lifted `DateTime?` / `TimeSpan?` pair) and
            // applies the §2.5 tick-domain check to the unwrapped values —
            // §7.11's lifting lifts the OPERATOR, so it lifts its check too.
            pay = emitCompoundOp(op, lPay, rPay, payTy->isFloatingPointTy(),
                                 uns, charTarget, rUns, leftTy, rightTy);
        }
        // The payload op may have spun off guard-throw blocks (§6.1 overflow,
        // §5.2 char range, §6.1 divide-by-zero), so the PHI's predecessor is
        // the CURRENT block, not opBB.
        llvm::Value* wrapped = nullptr;
        if (pay) {
            wrapped = builder_.CreateInsertValue(
                llvm::UndefValue::get(nty),
                llvm::ConstantInt::get(nullablePrimHasValTy(), 1), {0u});
            wrapped = builder_.CreateInsertValue(wrapped, pay, {1u});
        }
        auto* opEndBB = builder_.GetInsertBlock();
        builder_.CreateBr(endBB);
        builder_.SetInsertPoint(endBB);
        // A payload the underlying op cannot lower DECLINES (the caller reports
        // its own "could not lower the RHS/operator" diagnostic). Returning a
        // PHI whose present arm is `null` would be a SILENT wrong value — the
        // program would store `null` where §7.11 defines a value.
        if (!pay) return nullptr;
        llvm::PHINode* res = builder_.CreatePHI(nty, 2, "ncmp.res");
        res->addIncoming(wrapped, opEndBB);
        // Null-by-null-operand: the lifted result is `null`, and no underlying
        // operation ran on this edge.
        res->addIncoming(llvm::ConstantAggregateZero::get(nty), entryBB);
        return res;
    }
    // §6.6/§5.2 (#1961): a `char` LHS compound assignment/increment desugars to
    // `c := char(c OP e)` — the arithmetic runs at int width with the §6.1/§6.2
    // checked posture (as for any integer), and the result is narrowed back to
    // char by the §5.2 code-point check: a value outside U+0000–U+10FFFF or in
    // the surrogate range U+D800–U+DFFF raises OverflowException rather than
    // storing an invalid char. `char` lowers to i32 exactly like int/uint, so
    // emitCompoundOp cannot see the char-ness from the operands — the caller
    // flags it. Recurse for the arithmetic (charTarget=false) and route the
    // result through the same §5.2 helper the explicit `char(n)` cast uses, so
    // the write-back and the cast enforce the identical contract. Before this
    // fix the compound/increment path skipped the check and produced an invalid
    // char (a type-invariant violation).
    //
    // §6.2 (#1963): the arithmetic itself runs SIGNED. `char` implicitly
    // converts to `int` (§5.1), a signed type, so in `c OP e` the char promotes
    // to `int` and the operation is signed — exactly what the explicit
    // `char(c OP e)` cast computes (an `int` add/sub/mul, then the range check).
    // The caller's `uns` is `isUnsignedPrim(char) == true` (char is unsigned for
    // the sub-i32 widening / right-shift / cast paths), but for the char
    // compound ARITHMETIC it must NOT select the unsigned overflow intrinsic:
    // `char(5) += -1` under `uadd.with.overflow(5, 0xFFFFFFFF)` reports overflow
    // and raises, when §6.6/§6.2 give `char(5 + (-1)) = char(4)`. Force signed
    // arithmetic; the §5.2 code-point range is 0–U+10FFFF, well within `int`'s
    // range, so signed i32 arithmetic never spuriously overflows before the
    // §5.2 range check (which still fires for a genuinely out-of-range result).
    if (charTarget) {
        // §6.6/§5.2 (#1996): the arithmetic must run at the WIDER of char's i32
        // and the RHS width so a RHS that exceeds i32 range reaches the §5.2
        // range check UNTRUNCATED. `char` lowers to i32; the recursion below
        // otherwise coerces the RHS to i32 FIRST (the #1042 width-match at the
        // end of this function), so `char(0) += 2^32` (a `long` RHS) truncated
        // 2^32 → 0 and stored char(0) with no raise — while the explicit
        // `char(c + 2^32L)` cast correctly raises. Widen the char operand to the
        // RHS width (`char` is non-negative in 0..U+10FFFF, so sign/zero extend
        // agree) so the op runs at the full width; emitCharRangeCheck then sees
        // the true i64 result (its SExt is a no-op at that width) and truncates
        // back to i32 only after the range check passes. Matches the explicit-
        // cast form exactly (the #1996 compound-vs-cast parity gap).
        llvm::Value* lw = l;
        if (l->getType()->isIntegerTy() && r->getType()->isIntegerTy() &&
            r->getType()->getIntegerBitWidth() >
                l->getType()->getIntegerBitWidth())
            lw = builder_.CreateSExt(l, r->getType(), "char.wide");
        llvm::Value* res = emitCompoundOp(op, lw, r, /*fp=*/false, /*uns=*/false);
        if (!res) return nullptr;
        return emitCharRangeCheck(res);
    }
    // §6.4/§5.1 (#2883): `decimal` is a STRUCT-typed primitive (`%bz.decimal`),
    // not a scalar — every arm below assumes a scalar, and the integer tail
    // hands the struct straight to `llvm.sadd.with.overflow`, which the IR
    // verifier rejects ("Intrinsic has incorrect return type!") so the compile
    // ABORTS on a legal program. Route it to the §6.4 decimal helper, which
    // carries §6.4's "raises `OverflowException` on overflow and
    // `DivideByZeroException` on division by zero" — exactly what the LOCAL
    // `d += x` / `d++` statement paths already do (LlvmBackend_Stmts.cpp).
    //
    // The arm lives HERE rather than at each caller because the hole was one
    // missing arm reached from FOUR call sites, each a separate live ICE:
    // `d.P += 1m` on a block-form property (lowerPropertyCompound),
    // `d[0] += 1m` / `d[0]++` on an indexer (lowerIndexerCompoundCore, whose
    // own `lowerRhs` already synthesized `emitDecimalOne()` one line earlier),
    // `i.P += 1m` through a virtual/interface property (the #481 arm of
    // lowerStmt), and the imported-property path #2862 had to open-code a
    // caller-side check to dodge — that check is deleted with this fix.
    //
    // §5.1/§6.2: an integer RHS widens to `decimal` (`d.P += 5`). The local
    // path pre-coerces the RHS to the slot type before it reaches this function
    // (`coerceNumericToType(rhs, elemTy, …)`), but the property/indexer callers
    // pass the RHS at its own natural width, so the widening is applied here —
    // without it `emitDecimalArith` would store an i32 into a `%bz.decimal`
    // slot. If the RHS is still not a decimal afterwards, DECLINE (a diagnostic
    // beats malformed IR); §6.2 admits no decimal/binary-float mixing, so sema
    // has already rejected any program that could reach that.
    if (l->getType() == runtimeTypes_.decimalStructType()) {
        r = coerceNumericToType(r, runtimeTypes_.decimalStructType(), rUns);
        if (r->getType() != runtimeTypes_.decimalStructType()) return nullptr;
        return emitDecimalArith(op, l, r);
    }
    // fix #8245 (stdlib §2.5, v0.355; §6.6): the COMPOUND form of stdlib
    // §2.5's DateTime / TimeSpan operators.
    //
    // §6.6, verbatim: "the statement `x op= e` is equivalent to `x := x op e`
    // with the target evaluated once" — so the compound form IS the binary
    // operator's computation and must carry the binary operator's
    // tick-domain check.
    //
    // stdlib §2.5, verbatim: "The `Add*` family, `Add`, `Subtract(span:
    // TimeSpan)`, and `DateTime.FromTicks` raise `OverflowException` when the
    // result falls outside `MinValue..MaxValue`" — and the `+`/`-` operators
    // with a `TimeSpan` are the operator spelling of `Add` / `Subtract(span:
    // TimeSpan)`, so the compound form of them raises on the same condition.
    //
    // WHY THE ARM LIVES HERE. The check was on the BINARY operator's arm only
    // (LlvmBackend_Exprs.cpp's `lowerBinary`), and the LOCAL spelling reached
    // it only because sema's #8059 rewrite lowers a bare identifier's
    // `x op= e` into `x := x op e` — a rewrite it deliberately limits to bare
    // identifiers, because §6.6 requires the target to be evaluated exactly
    // once and a field / property / element target's receiver cannot be
    // evaluated twice. Every OTHER lvalue kind therefore computed a raw i64
    // tick addition and stored the out-of-range word (MEASURED on r30-c1:
    // `h.D += span` on a `DateTime.MaxValue` field stored
    // 3155378976000000000 — MaxValue + 1 tick — with no raise, while the
    // local spelling raised). This function is the ONE funnel every compound
    // assignment already passes through, so the arm belongs here.
    //
    // The types are the CALLER's to supply (the lowered i64 word cannot say
    // whether it is a DateTime or a plain `long`); a caller with none — the
    // `++`/`--` spelling, whose operand sema restricts to the built-in
    // numerics — simply finds no stdlib value builtin and the arm declines.
    if (llvm::Value* v =
            emitCompoundDateTimeTimeSpan(op, l, r, leftTy, rightTy))
        return v;
    // §4.6 (#857): string compound concatenation when BOTH operands are string
    // pointers (e.g. an indexer/property `s[i] += t`). A string is a pointer, not
    // a number, so the integer checked-add intrinsic below emits malformed IR.
    // The main local/field `s += t` path intercepts before this with full sema
    // types (and the value-conversion / refcount discipline); this is the safety
    // net for the remaining call sites — value-correct concat. (Only fires for
    // `+`; other ops on a string pointer never typecheck.)
    if (op == "+" && l->getType()->isPointerTy() && r->getType()->isPointerTy())
        return emitStringConcat(l, r);
    if (fp) {
        if (op == "+") return builder_.CreateFAdd(l, r);
        if (op == "-") return builder_.CreateFSub(l, r);
        if (op == "*") return builder_.CreateFMul(l, r);
        if (op == "/") return builder_.CreateFDiv(l, r);
        return nullptr;
    }
    // §6.6/§6.2 (#1043, #2140): an ARITHMETIC compound assignment on an integer
    // LHS whose §6.2-promoted result width EXCEEDS the LHS width runs the op at
    // the promoted width and CHECKED-narrows back to the LHS type. Two triggers:
    // a SUB-i32 LHS (`byte`/`sbyte`/`short`/`ushort`) promotes to at least `int`
    // (#1043 — `byte b := 5; b += 300` must raise, not truncate 300→44); and ANY
    // LHS with a strictly WIDER RHS (`int += long`, `uint += ulong`,
    // `byte += long`) promotes to the RHS type (#2140). Below the promoted width
    // the #1042 tail's `CreateIntCast(r, l->getType())` silently TRUNCATED a wide
    // RHS — `i += 2^32L` dropped the high bits and stored 0 with no raise, and
    // `i += (2^32+65)L` stored a wrong in-range 65 — while the sub-i32 extend-to-
    // i32 emitted an INVALID narrowing ZExt/SExt on an i64 RHS (malformed IR /
    // assert crash). Same defect class #1996 fixed for `char` (0535081); this is
    // its integer-family sibling.
    //
    // Per §6.2 the arithmetic runs in the WIDER operand's type with THAT type's
    // signedness (`arithUns`): each operand is first extended to the promoted
    // width by ITS OWN signedness (LHS by `uns`, RHS by `rUns`), so a byte's
    // 0..255 value ZExts and a signed `long` RHS SExts. `byte(5) += -1L` then
    // computes signed `5 + (-1) = 4` (not a spurious unsigned overflow) and
    // narrows to `byte(4)`. The result is narrowed back to the LHS type by the
    // §5.2 CHECKED narrowing (`uns`): a trunc whose sign/zero re-extension differs
    // from the wide value is out of range → OverflowException (never a silent
    // truncation, §6.1). (`mod` has no compound form, §6.6; listed for parity.)
    //
    // §6.6/§6.5 (#2147): the non-shift BITWISE ops (`&`/`|`/`^`) take this same
    // branch when the RHS is strictly WIDER — they promote per §6.2 exactly like
    // arithmetic (§3.5: "operand-type combinations follow the numeric-promotion
    // rules in §6"), so `int & long : long` and the compound needs the §5.2
    // checked write-back: `int(-1) &= 2^32L` is SExt(-1) & 2^32 = 2^32, out of
    // int range → OverflowException. (The #1042 tail truncated the wide RHS
    // FIRST and stored 0 with no raise; `|`/`^` with set high bits, and `&`
    // against a sign-extended negative operand, likewise reached a wider-than-
    // LHS result silently truncated.) Unlike arithmetic, `&`/`|`/`^` cannot
    // overflow the PROMOTED width itself, so the recursed wide op is the plain
    // And/Or/Xor — only the final narrow back to T is checked. Two differences
    // from the arithmetic trigger: no i32 floor (a same-width pair keeps its
    // type — `byte ^ byte : byte`, §6.6's `checksum ^= b` cell — and the exact
    // LHS-width op needs no check), and SHIFTS stay on the LHS-width path
    // below: a shift's result already has the left operand's type (§6.5). The
    // count is NO LONGER masked — since #3045 (§6.5, v0.242) an out-of-domain
    // count is a fault, so a shift CAN raise OverflowException; the guard is
    // emitted by emitShiftCountInDomain above, ahead of the #1042 coercion.
    bool wideBitwise = (op == "&" || op == "|" || op == "^");
    if (l->getType()->isIntegerTy() && !l->getType()->isIntegerTy(1) &&
        r->getType()->isIntegerTy() && !r->getType()->isIntegerTy(1) &&
        (op == "+" || op == "-" || op == "*" || op == "/" || op == "mod" ||
         wideBitwise)) {
        llvm::Type* dstTy = l->getType();
        unsigned lBits = dstTy->getIntegerBitWidth();
        unsigned rBits = r->getType()->getIntegerBitWidth();
        unsigned promo = lBits;
        if (rBits > promo) promo = rBits;
        // §6.2/#1043: arithmetic on a sub-i32 LHS floors at i32 (`byte + int
        // literal` runs in int); bitwise does NOT — `byte & byte : byte` is
        // exact at the LHS width and §6.6's write-back never applies (#2147).
        if (promo < 32 && !wideBitwise) promo = 32;
        if (promo > lBits) {
            llvm::Type* wideTy = llvm::Type::getIntNTy(llvm_, promo);
            // §6.2: the op's type is the wider operand's — the RHS when it is
            // strictly wider, else the LHS (a sub-i32 LHS floored to i32, or a
            // same-width pair; §6.2 admits no mixed-signedness same-width pair, so
            // `uns` == `rUns` there).
            bool arithUns = (rBits > lBits) ? rUns : uns;
            auto widen = [&](llvm::Value* v, bool vUns) -> llvm::Value* {
                if (v->getType() == wideTy) return v;
                return vUns ? builder_.CreateZExt(v, wideTy)
                            : builder_.CreateSExt(v, wideTy);
            };
            llvm::Value* wide = emitCompoundOp(op, widen(l, uns), widen(r, rUns),
                                               /*fp=*/false, arithUns);
            if (!wide) return nullptr;
            // §5.2 checked narrowing: trunc, extend back with the LHS
            // signedness, compare to the wide value — a mismatch means out of
            // range.
            llvm::Value* trunc = builder_.CreateTrunc(wide, dstTy);
            llvm::Value* back = uns ? builder_.CreateZExt(trunc, wideTy)
                                    : builder_.CreateSExt(trunc, wideTy);
            emitGuardThrow(builder_.CreateICmpNE(back, wide),
                           "OverflowException");
            return trunc;
        }
    }
    // §6.5 / §6.6 (v0.242, #3045): `x <<= k` / `x >>= k` "inherit §6.5's
    // count-domain rule through the desugaring" (§6.6) — the count's domain is
    // `0 .. width−1` of the TARGET's type, and an out-of-domain runtime count
    // raises `OverflowException` (§31.4) instead of being reduced modulo the
    // width. This arm must run BEFORE the #1042 tail below, which coerces the
    // RHS to the LHS width: a `long` count of 2^40 truncates to 0 in i32 and
    // would then read as in-domain. (Before v0.242 the arm at the bottom of
    // this function masked the count `& (bits-1)`, the #1041 fix; the mask is
    // gone with the rule it implemented.)
    if ((op == "<<" || op == ">>") && l->getType()->isIntegerTy() &&
        r->getType()->isIntegerTy()) {
        llvm::Value* cnt = emitShiftCountInDomain(l, r, rUns);
        if (op == "<<") return builder_.CreateShl(l, cnt);
        return uns ? builder_.CreateLShr(l, cnt) : builder_.CreateAShr(l, cnt);
    }
    // #1042: the compound result has the LHS type, and the checked-arith
    // intrinsics / shifts below require both operands to share that integer
    // type. The RHS is lowered at its own natural width (an `int` literal/value
    // is i32), so a sub-i32 LHS (`byte`/`sbyte`/`short`/`ushort`) gave a width
    // mismatch — e.g. `byte b += 3` called `llvm.uadd.with.overflow.i8` with an
    // i32 arg → malformed IR. Coerce the RHS to the LHS integer type so the
    // operation runs at the LHS width with the correct (LHS-width) overflow
    // check — exactly how `b++`/`b--` build their `1` operand at the target
    // width (those already worked; the explicit `b += v` form crashed). A wider
    // LHS (`long x += short`) already arrives pre-widened (l == r), so this is a
    // no-op there.
    if (l->getType()->isIntegerTy() && r->getType()->isIntegerTy() &&
        l->getType() != r->getType())
        r = builder_.CreateIntCast(r, l->getType(), /*isSigned=*/!uns);
    if (op == "+")
        return emitCheckedArith(uns ? llvm::Intrinsic::uadd_with_overflow
                                    : llvm::Intrinsic::sadd_with_overflow,
                                l, r);
    if (op == "-")
        return emitCheckedArith(uns ? llvm::Intrinsic::usub_with_overflow
                                    : llvm::Intrinsic::ssub_with_overflow,
                                l, r);
    if (op == "*")
        return emitCheckedArith(uns ? llvm::Intrinsic::umul_with_overflow
                                    : llvm::Intrinsic::smul_with_overflow,
                                l, r);
    if (op == "/" || op == "mod") {
        emitGuardThrow(builder_.CreateICmpEQ(r, zeroLike(r)),
                       "DivideByZeroException");
        if (uns)
            return op == "/" ? builder_.CreateUDiv(l, r)
                             : builder_.CreateURem(l, r);
        // Signed INT_MIN op -1 (§6.1): only division overflows; modulo is 0 and
        // must not raise. srem of INT_MIN,-1 is UB, so force divisor to 1 and
        // select 0 on that path. (The `mod` arm became reachable at v0.242
        // with the `mod=` compound form — §6.6/A.6, #3052; it was already
        // reachable through `x := x mod y` in the plain-assignment lowering.)
        llvm::Value* negOne = llvm::ConstantInt::getSigned(r->getType(), -1);
        llvm::Value* isMinNegOne =
            builder_.CreateAnd(builder_.CreateICmpEQ(l, minIntLike(r)),
                               builder_.CreateICmpEQ(r, negOne));
        if (op == "/") {
            emitGuardThrow(isMinNegOne, "OverflowException");
            return builder_.CreateSDiv(l, r);
        }
        llvm::Value* safeR = builder_.CreateSelect(
            isMinNegOne, llvm::ConstantInt::getSigned(r->getType(), 1), r);
        llvm::Value* rem = builder_.CreateSRem(l, safeR);
        return builder_.CreateSelect(
            isMinNegOne, llvm::ConstantInt::get(r->getType(), 0), rem);
    }
    if (op == "&") return builder_.CreateAnd(l, r);
    if (op == "|") return builder_.CreateOr(l, r);
    if (op == "^") return builder_.CreateXor(l, r);
    // (§6.5's shift arm ran above, before the #1042 RHS coercion — see there.)
    return nullptr;
}


llvm::Type* Emitter::lowerType(const ast::Type* t) {
    if (!t) return llvm::Type::getVoidTy(llvm_);
    return lowerTypeRef(ctx_.resolvedType(*t));
}


bool Emitter::isNullablePrimTy(const sema::TypeRef* rt) {
    if (!rt || !rt->nullable ||
        rt->kind != sema::TypeRef::Kind::Primitive) return false;
    using P = sema::PrimitiveType;
    switch (rt->primitive) {
        case P::Bool:
        case P::Byte: case P::SByte:
        case P::Short: case P::UShort:
        case P::Int: case P::UInt:
        case P::Long: case P::ULong:
        case P::Float: case P::Double:
        // fix #849 / §7.1: `char` is a value type (lowered to i32), so `char?`
        // is a nullable VALUE type with the {i8 hasValue; i32} tagged-struct
        // representation, exactly like `int?`. It was previously excluded
        // (lumped with the reference primitives String/Object) → `char?` was
        // classified as NEITHER a nullable value NOR a nullable reference, so
        // its representation was inconsistent across code paths: a null `char?`
        // interpolated as a NUL byte instead of "null", and `c ?? x` crashed
        // with a PHI type mismatch (the struct vs the bare i32).
        case P::Char:
        // per §4.4 / fix #663: decimal is a 16-byte struct value type
        // (§4.4, #521) — not a scalar, but still a nullable value type that
        // needs the {i8 hasValue; %bz.decimal value} tagged-struct representation
        // (exactly as int? / double? use {i8, i32} / {i8, double}).
        // Before this fix `decimal?` fell through to the default → isNullableValueTy
        // returned false → `return null` emitted `ret ptr null` against the struct
        // return type (IR-verify abort, r04e), and the null tag was never set
        // (null-comparison always failed, r04b/r04g).
        case P::Decimal:
            return true;
        default: return false;  // String, Char, Object, None
    }
}


// per §10 / issue #364: a NULLABLE ENUM (a nullable Named TypeRef whose
// declaration is an enum) is a value type that lacked a null representation —
// a non-nullable enum lowers to its underlying integer (i32), so `enum?` stayed
// i32 and `null` collided with the value-0 member. It now lowers, like the
// value primitives, to the tagged {i8 hasValue; i32 value} struct, so null is
// representable and distinct from every enum value.
bool Emitter::isNullableEnumTy(const sema::TypeRef* rt) {
    return rt && rt->nullable &&
           rt->kind == sema::TypeRef::Kind::Named && rt->declaration &&
           rt->declaration->kind == ast::TypeDeclKind::Enum;
}


// per §7.2 / §8.6 / issue #416: a NULLABLE RECORD (a nullable Named TypeRef
// whose declaration is a record) is a value type that lacked a null
// representation — a non-nullable record lowers to a bare by-value struct
// (§9.4), so `record?` stayed the bare struct and `null` collided with a real
// value. It now lowers, like the value primitives and enums, to the tagged
// {i8 hasValue; <record payload>} struct, so null is representable and distinct
// from every record value (lowerTypeRef / nullableValueStructTy below).
bool Emitter::isNullableRecordTy(const sema::TypeRef* rt) {
    return rt && rt->nullable &&
           rt->kind == sema::TypeRef::Kind::Named && rt->declaration &&
           rt->declaration->kind == ast::TypeDeclKind::Record;
}


// fix #8232 (stdlib §4.8 / §5, v0.355): the NULLABLE `DictionaryEntry<K, V>`
// -- see the declaration comment in LlvmBackend_impl.hpp.
//
// Two TypeRef shapes spell the type, and both are declaration-less: the
// SYNTHETIC one sema builds for a dictionary's §5 element type
// (`ExprTypecheck_Calls.cpp`'s `entryTy` block and `ExprTypecheck.cpp`'s
// §4.8 for-in case: `importedName == "DictionaryEntry"`, no astNode), and the
// WRITTEN one a user annotation resolves to (`TypeResolution_Names.cpp`'s
// `builtinTypeArity` admits `DictionaryEntry` at arity 2 with NO TypeSymbol:
// it carries an astNode, and its `declaration` stays null). `headName()`
// reads either spelling (the astNode's head for the written form, the
// importedName for the synthetic one) -- the same test `lowerTypeRef`'s
// `{K, V}` arm uses, so the nullable form's PAYLOAD is that same struct for
// both, and a synthetic `d.ElementAtOrNull(0)` passed to a written
// `DictionaryEntry<K, V>?` parameter is the SAME LLVM type on both sides.
bool Emitter::isNullableDictEntryTy(const sema::TypeRef* rt) {
    if (!rt || !rt->nullable) return false;
    if (rt->kind != sema::TypeRef::Kind::Named) return false;
    if (rt->declaration) return false;
    if (rt->headName() != "DictionaryEntry") return false;
    if (rt->genericArgs.size() < 2) return false;
    return rt->genericArgs[0] != nullptr && rt->genericArgs[1] != nullptr;
}

// fix #10168 (stdlib §4.8 / §4.20, spec §9.1 / §8.3 / §9.3, v0.361): the
// builtin `DictionaryEntry<K, V>` — stdlib §4.8's POSITIONAL RECORD
// (`public record DictionaryEntry<K, V>(Key: K, Value: V);`) — as a
// NON-NULLABLE value. See the declaration comment in LlvmBackend_impl.hpp for
// the full rationale (the builtin has no TypeSymbol, so the record-equality
// machinery never saw it and the entry's `Key` compared by POINTER).
//
// The shape test is the one `isNullableDictEntryTy` above uses — the
// declaration-less Named TypeRef whose head is "DictionaryEntry" — minus the
// nullable spelling (whose LLVM layout is the tagged `{i8 hasValue; {K, V}}`
// struct, NOT the bare `{K, V}` this predicate's components describe).
bool Emitter::isDictEntryRecordTy(const sema::TypeRef* rt) {
    if (!rt || rt->nullable) return false;
    if (rt->kind != sema::TypeRef::Kind::Named) return false;
    if (rt->declaration) return false;
    if (rt->headName() != "DictionaryEntry") return false;
    if (rt->genericArgs.size() < 2) return false;
    return rt->genericArgs[0] != nullptr && rt->genericArgs[1] != nullptr;
}


// fix #2447 / §35.9 / §7.2: a NULLABLE CHOICE (a nullable Named TypeRef
// whose declaration is a choice) is a value type that lacked a null
// representation — see the declaration comment in LlvmBackend_impl.hpp for
// the full rationale. The choice analogue of isNullableRecordTy just above.
bool Emitter::isNullableChoiceTy(const sema::TypeRef* rt) {
    return rt && rt->nullable &&
           rt->kind == sema::TypeRef::Kind::Named && rt->declaration &&
           rt->declaration->kind == ast::TypeDeclKind::Choice;
}


// per §2.5–§2.6 / issue #1954: is rt a NULLABLE VALUE-BUILTIN (DateTime/TimeSpan/
// DateOnly/TimeOnly/Guid)? See the declaration comment in LlvmBackend_impl.hpp for
// why these need the tagged-struct nullable lowering (esp. the multi-field Guid
// {i64,i64}, whose bare lowering has no null representation → the malformed
// nullable-wrapper GEP crash). valueBuiltinName resolves the name across all three
// TypeRef shapes ignoring nullability, so gate on rt->nullable here.
//
// fix #8298 (stdlib §6.1, spec §7.2, v0.363): the nullable `CancellationToken`
// is a member too. stdlib §6.1 declares `public record CancellationToken`, a
// VALUE type, so `CancellationToken?` is §7.2's optional value type ("it
// either holds a value or `null`"). Its payload is the token HANDLE, and the
// handle of `CancellationToken.None` is the null pointer (the never-cancels
// sentinel: `bz_ctoken_is_cancelled(NULL)` is false), so a bare pointer cannot
// tell the None token from the absent value; the tagged carrier can. The name
// is read through `builtinTypeName` so a user type of the same name (#2997) is
// not a member. It is NOT added to the box-key set `valueBuiltinName` reads:
// the token is not boxable (§8.6). `CancellationTokenSource` is a class and
// keeps its nullable-reference lowering.
bool Emitter::isNullableValueBuiltinTy(const sema::TypeRef* rt) {
    if (!rt || !rt->nullable) return false;
    if (valueBuiltinName(rt) != nullptr) return true;
    return builtinTypeName(rt) == "CancellationToken";
}


// fix #2763 / §7.2 / §2.5–§2.6 / §4.14–§4.15 / §2.15 / §9.8 / §31.4: is rt a
// NULLABLE VALUE-STRUCT BUILTIN? Spans (§4.14/§4.15/§3.3) — Span/ReadOnlySpan/
// ArraySpan/ReadOnlyArraySpan/ReadOnlyStringSpan — and JsonOptions (§2.15),
// ExceptionInfo (§31.4), and Range (§9.8) all lower to bare STRUCT value types
// where no field records "this is null"; a `Range<int>? := 1..5;` would
// overwrite the 24-byte Range payload into a placeholder slot and the
// `= null` check would read a wrong element. The same family as the five
// value-builtins (isNullableValueBuiltinTy) but with their OWN set — adding
// them to valueBuiltinBoxNameStr (the BOX-key set) would route their Object
// boxing to a missing primBoxDesc_ entry and silently break boxing. Resolves
// the name across the three TypeRef shapes (declaration, astNode head,
// importedName) the same way isRangeType / isSpanLikeTypeName do, and gates on
// rt->nullable so the non-nullable case keeps its bare-struct lowering.
bool Emitter::isNullableValueStructBuiltinTy(const sema::TypeRef* rt) {
    if (!rt || !rt->nullable || rt->kind != sema::TypeRef::Kind::Named)
        return false;
    std::string_view n;
    if (rt->declaration) {
        n = rt->declaration->name;
    } else if (rt->astNode && rt->astNode->name &&
               !rt->astNode->name->parts.empty()) {
        n = rt->astNode->name->parts[0];
    } else if (!rt->importedName.empty()) {
        n = rt->importedName;
    } else {
        return false;
    }
    // §4.14 / §4.15 / §3.3 — the array-span value-struct family (owning +
    // borrowing + the string-backed read-only twin); all share the
    // arraySpanStructType {ptr,i32,i32} shape.
    if (n == "Span" || n == "ReadOnlySpan" ||
        n == "ArraySpan" || n == "ReadOnlyArraySpan" ||
        n == "ReadOnlyStringSpan") return true;
    // §9.8 — Range<T> with its {i64,i64,i64,i8} struct shape.
    if (n == "Range")
        return !rt->declaration || rt->declaration->isBuiltinRangeSym();
    // §2.15 — JsonOptions, the 5-field compiler-known value record.
    if (n == "JsonOptions") return true;
    // §31.4 — ExceptionInfo, the {ptr,ptr,ptr} causechain element.
    if (n == "ExceptionInfo") return true;
    return false;
}


// per §8.3/§9.1: a nullable reference type lowers to a plain `ptr` whose null
// is a real null pointer (no hasValue tag). The synthesized value-semantics
// members must null-guard a field of such a type before dereferencing it.
bool Emitter::isNullableRefTy(const sema::TypeRef* rt) {
    if (!rt || !rt->nullable) return false;
    using K = sema::TypeRef::Kind;
    using P = sema::PrimitiveType;
    // string? and Object? are reference primitives that lower to ptr.
    if (rt->kind == K::Primitive)
        return rt->primitive == P::String || rt->primitive == P::Object;
    // Nullable class/interface field (a named class or interface type).
    if (rt->kind == K::Named && rt->declaration)
        return rt->declaration->kind == ast::TypeDeclKind::Class ||
               rt->declaration->kind == ast::TypeDeclKind::Interface;
    return false;
}


llvm::StructType* Emitter::nullablePrimStructTy(sema::PrimitiveType pt) {
    return llvm::StructType::get(llvm_, {nullablePrimHasValTy(), lowerPrimitive(pt)});
}


llvm::Value* Emitter::wrapNullablePrim(sema::PrimitiveType pt, llvm::Value* val) {
    auto* st = nullablePrimStructTy(pt);
    auto* hasValTy = nullablePrimHasValTy();
    llvm::Value* result =
        builder_.CreateInsertValue(llvm::UndefValue::get(st),
            llvm::ConstantInt::get(hasValTy, 1), {0u});
    return builder_.CreateInsertValue(result, val, {1u});
}


llvm::Type* Emitter::lowerTypeRef(const sema::TypeRef* rt) {
    if (!rt) return i32();
    // CG-nullable: nullable value type (prim or enum) → {i8 hasValue; T value}.
    // For an enum the value slot is its underlying integer (i32 — CG44); per
    // issue #364 this gives `enum?` a null distinct from the value-0 member.
    if (isNullableValueTy(rt)) return nullableValueStructTy(rt);
    // fix #568 / §14.1 / §7.1: a nullable BARE TYPE-PARAMETER (`T?` where `T` is
    // a generic param with no declaration) inside a generic method body.
    // isNullableValueTy is false for it (`T` resolves to no known value type), so
    // without this it would fall through to the generic-subst branch below, which
    // resolves `T` → its concrete LLVM type and DROPS the nullability — typing a
    // `T?` (T=int) return as i32. The body's `return null` then emits
    // `ret ptr null` against an i32 return type (IR-verify failure). Two shapes:
    //   * MONOMORPHIZED body (subst_.semaTypes() active): when the concrete
    //     substitution is a VALUE type, lower to the SAME nullable struct the
    //     value-type `T?` would produce — resolve the parameter to its concrete
    //     sema type (the #567 mechanism) and lower its nullable variant. A param
    //     bound to a REFERENCE type (string/class) keeps the reference `?`
    //     lowering (a plain ptr) — handled by the fall-through.
    //   * UNSPECIALIZED TEMPLATE body (no active subst, emitFunctionBody — the
    //     "dead" template #567 also has to keep IR-valid): the concrete T is
    //     unknown, so lower `T?` to the placeholder nullable value struct
    //     {i8, i32}. `return null` then emits a valid zeroinitializer struct and
    //     `return v` (v:T lowered to the i32 placeholder) wraps as tag=1. The
    //     template is never called; only the per-instantiation specialization is.
    //
    // fix #10443 / #10234 (§7.2 / §7.4 / §14.1 / §2.8.3 rule 4, v0.361): the
    // arm recognized ONLY the PARSED shape of a nullable bare type parameter
    // (`T?` carrying an `astNode`). An IMPORTED generic's `T?` FIELD reaches
    // codegen with NO `astNode` — the loader restores the parameter NAME in
    // `importedName` (#428's shape) — so the arm was SKIPPED and the field
    // fell through to the Named case below, which resolves the name through
    // `subst_.llvmTypes()` and DROPS the nullability. The importer's `T?` slot
    // then became the bare `int` (4 bytes) where the EXPORTER's erased template
    // keeps the `{i8, i32}` carrier (8 bytes), and the two layouts disagreed:
    //   * the `!` / `??` unwrap (#7.4) read an `i32` where sema says `int?`,
    //     so `CreateExtractValue` was handed a non-aggregate: its result type
    //     is null and the COMPILER SEGFAULTED inside
    //     `Emitter::nullablePrimHasValue` (#10443);
    //   * `instanceLayoutDiffersFromErasedTemplate` compared the importer's
    //     two WRONG layouts ({i32} against {i32}), concluded "identical", and
    //     let the EXPORTER's erased body into the dispatch slot — a body that
    //     GEPs the exporter's offsets, so the class's own `int` field was read
    //     as 0 (#10234).
    // One root, two symptoms. The imported shape must lower EXACTLY as the
    // parsed one does, which is what the second disjunct below admits: the
    // `importedName` shape #428's Named-case arm already resolves for the
    // NON-nullable `T`.
    //
    // The imported disjunct is the parsed one with its AST replaced by the
    // loader's `importedName`, so it keeps the parsed shape's SINGLE-PART
    // requirement: a type parameter is one identifier, and a dotted
    // `importedName` is a qualified user type (or a type this importer cannot
    // resolve), never a parameter.
    if (rt->nullable && rt->kind == sema::TypeRef::Kind::Named &&
        !rt->declaration &&
        ((rt->astNode && rt->astNode->name &&
          rt->astNode->name->parts.size() == 1) ||
         (rt->astNode == nullptr && !rt->importedName.empty() &&
          rt->importedName.find('.') == std::string_view::npos)) &&
        !isBuiltinTypeRefName(rt->headName())) {
        // fix #6870 (§14.2 / §11.8, v0.343): a type parameter whose
        // constraints make it a REFERENCE (§14.2's `class` arm, or a
        // class-type bound) is erased to a `ptr` in the ERASED TEMPLATE, not
        // to the `int` placeholder — so its nullable companion `T?` is a
        // nullable REFERENCE, i.e. a plain pointer (§7.1), not the
        // `{i8, i32}` tagged value struct. Read the same predicate the
        // non-nullable arm reads (typeParamErasedAsReference), and only
        // where no active substitution binds the name — every specialization
        // resolves the name through `subst_` first.
        if (subst_.llvmTypes().find(rt->headName()) == subst_.llvmTypes().end() &&
            typeParamErasedAsReference(rt->headName()))
            return ptrTy();
        if (!subst_.semaTypes().empty()) {
            sema::TypeRef nv;
            if (nullableTypeParamConcrete(rt, nv)) {
                if (isNullableValueTy(&nv)) return nullableValueStructTy(&nv);
                // fix #2743 / §14.1: the substitution may map this parameter onto
                // ANOTHER, still-unbound type parameter (`T → U`). That happens
                // when a specialization of an inner generic is built lazily from
                // inside an OUTER generic's unspecialized TEMPLATE body — e.g.
                // `Outer<U>.Head(): U?` forwarding `return g.Head();` to
                // `Inner<T>.Head(): T?` builds `Inner$Head$spec` under {T → U}.
                // `nv` is then not a value type, but it is NOT a reference type
                // either: T's concrete form is still unknown, so the TEMPLATE rule
                // applies exactly as in the no-binding branch below. Falling
                // through instead resolved `T` to U's PLACEHOLDER LLVM type (i32)
                // and DROPPED the nullability — the pseudo-specialization was
                // typed `i32` while its body's `return null` emitted `ret ptr null`
                // (IR-verify failure, `bezelc -c` exit 1). The same placeholder
                // struct the template `bz$M.Inner$Head` already uses keeps the
                // signature and every return in that body consistent.
                if (isBareTypeParamRef(&nv)) {
                    // fix #6870 (§14.2 / §11.8, v0.343): the
                    // substitution may map this parameter onto ANOTHER, still-
                    // unbound type parameter (`T → U`) — the pseudo-
                    // specialization of an inner generic built from inside an
                    // OUTER generic's body. When THAT parameter is itself
                    // reference-constrained (`where U: class`), the nullable
                    // form is a nullable REFERENCE (§7.1) — a plain pointer —
                    // not the `{i8, i32}` tagged value struct the placeholder
                    // arm below returns. The two must agree: the erased body
                    // reads the value as the pointer the pseudo-
                    // specialization's signature declares.
                    if (typeParamErasedAsReference(nv.headName()))
                        return ptrTy();
                    return nullablePrimStructTy(sema::PrimitiveType::Int);
                }
                // resolved to a reference type → plain ptr `?` lowering.
            } else {
                // a type param with no active binding — fall to template rule.
                return nullablePrimStructTy(sema::PrimitiveType::Int);
            }
        } else {
            // unspecialized template body: placeholder nullable value struct.
            return nullablePrimStructTy(sema::PrimitiveType::Int);
        }
    }
    switch (rt->kind) {
        case sema::TypeRef::Kind::Unit:
            // §4.7: the NON-nullable unit type. `void` is right here and only
            // here — it is what a unit-returning function returns. It is NOT a
            // valid `alloca`/parameter/struct-member type, so a storage position
            // must substitute the one-byte placeholder (`unitPlaceholderTy`).
            //
            // ⚠ WHICH positions do, stated as a LIST rather than as "every one",
            // because the list is not complete and a reader must not take the
            // stronger claim on trust (#3098 follow-up review): `lowerLocalDecl`
            // (the #1619 guard), the method/constructor signature builders and
            // their imported faces (`lowerParamType` / `lowerParamTypeRef`), the
            // lambda parameter list, and — structurally, so a missed site is a
            // placeholder rather than a hardware trap — `entryAlloca` itself.
            // Five signature-building sites still call the RAW lowerings and
            // would type a `()` slot `void`: the extern/FFI parameter list and
            // the static-auto-property global (this file's `declareFunctions` /
            // static-global loop), the imported indexer's parameter and `value`
            // lists, and the function-VALUE call's own parameter list
            // (LlvmBackend_Calls2.cpp — that one is #3137). All are pre-existing
            // and none is reachable by a program measured so far; `entryAlloca`
            // keeps each of them out of the SIGILL class regardless.
            //
            // fix #3095 / §4.7: `()?` never reaches here — `isNullableValueTy`
            // at the top of this function claims it first and returns the
            // tagged `{i8 hasValue, i8}` optional (nullableValueStructTy).
            // Before that, this arm answered `void` for `()?` as well, which
            // SIGILL'd `bezelc` at a `()?` parameter (CreateAlloca(void)).
            return llvm::Type::getVoidTy(llvm_);
        case sema::TypeRef::Kind::Primitive:
            return lowerPrimitive(rt->primitive);
        case sema::TypeRef::Kind::Named:
            // CG-generic: a Named type with null declaration may be a generic
            // type parameter (e.g. T in Box<T>). If there's an active
            // substitution and the single-part name is a bound parameter,
            // resolve to its concrete type.
            //
            // issue #420: only RETURN here when the name actually resolves to a
            // bound parameter — fall through otherwise so the builtin / FFI /
            // declaration checks below run. Previously this returned i32() for
            // ANY no-declaration Named type while a substitution was active,
            // which clobbered the heap-collection (Array<T>/OwningArray<T>/…),
            // dictionary, and FFI (IntPtr/CString/…) lowerings to i32 inside a
            // monomorphized generic body. For a generic method returning
            // `owned Array<T>` (§14.1, lowered by emitGenericSpecialization),
            // the specialized function was then typed to return i32; the bare
            // bz_array_t* pointer was truncated to 32 bits on the return and
            // re-extended on the caller-side store, so the §28.3 using-var
            // scope-end disposal loaded a corrupt pointer and crashed in
            // bz_array_free. A bare unresolved type parameter (`T` with no
            // substitution) still reaches the value-kind i32 fallback at the
            // end of this switch, so that behavior is unchanged.
            // per §2.2 (v0.313), fix #5241: an alias-qualified built-in
            // (`D.Stopwatch`) is never the same-named type parameter.
            // fix #8174 (§14.1, v0.355): and a spelling that is ALSO a
            // built-in's name is the type parameter only when the resolver
            // bound it to one (`mayNameBoundTypeParam`) — a built-in `Guid`
            // reached from another declaration (`Holder.G: Guid` read inside
            // `class Box<Guid>`) is not captured by Box's substitution.
            if (!rt->declaration && !subst_.llvmTypes().empty() &&
                rt->astNode && rt->astNode->name &&
                rt->astNode->name->parts.size() == 1 &&
                !rt->astNode->aliasQualifiedBuiltin &&
                mayNameBoundTypeParam(rt)) {
                auto sit = substLlFind(rt);
                if (sit != subst_.llvmTypes().end())
                    return sit->second;
            }
            // #428 / §14.1 / §2.5: an imported generic-record field whose
            // type is a type parameter carries NO astNode (there is no AST
            // in the importer), but the parameter name is in importedName
            // (set by ModuleLoader.cpp Loader::convert for the Named/no-decl
            // case). A single-part name in importedName with no declaration
            // and no astNode is a type-parameter reference — look it up in the
            // active subst_ exactly as the astNode path above does.
            if (!rt->declaration && !subst_.llvmTypes().empty() &&
                rt->astNode == nullptr && !rt->importedName.empty()) {
                auto sit = subst_.llvmTypes().find(rt->importedName);
                if (sit != subst_.llvmTypes().end())
                    return sit->second;
            }
            // narrow #7792 (stdlib §2.1 / §7.4, v0.355): the built-in
            // `TextWriter` is the i32 descriptor of its standard stream
            // (`Console.Out` = 1, `Console.Error` = 2). Its nullable form is
            // the `{i8, i32}` carrier, taken by the isNullableValueTy arm at
            // the top. Until this arm the non-nullable form reached the i32
            // only through the bare-type-parameter fallback at the end of this
            // switch; now that isBuiltinTypeRefName names it (so it is never a
            // type parameter), it is lowered here on purpose.
            if (!rt->nullable && isBuiltinTextWriterTypeRef(rt)) return i32();
            // §32.5 / §32.7 / stdlib §10: FFI-boundary types. IntPtr and
            // UIntPtr are pointer-sized integers — on the host target that is
            // 64-bit, so they lower to i64. CString/WString/RawBytes are
            // opaque pointers at the C boundary (char*, wchar*, void*).
            if (!rt->declaration && rt->astNode && rt->astNode->name &&
                !rt->astNode->name->parts.empty()) {
                auto fn = rt->headName();
                if (fn == "IntPtr" || fn == "UIntPtr")
                    return i64();  // per §32.7: pointer-sized integer (i64 host)
                if (fn == "CString" || fn == "WString" || fn == "RawBytes")
                    return ptrTy();  // per §32.5: opaque C-boundary pointer
            }
            // §2.5: DateTime and TimeSpan are value types stored as a scalar
            // int64 tick count — NOT heap-allocated pointers. Lower to i64 so
            // they pass through function arguments and return values correctly.
            // This applies to both the "no-declaration" (parsed annotation)
            // and the "builtinClassSym" (returned by Now/UtcNow/From*) shapes.
            if (!rt->declaration && rt->astNode && rt->astNode->name &&
                !rt->astNode->name->parts.empty()) {
                auto n0 = rt->headName();
                if (n0 == "DateTime" || n0 == "TimeSpan") return i64();
                // per §2.5 / #1357: DateOnly and TimeOnly are i32 value types.
                // DateOnly: day number since 0001-01-01; TimeOnly: ms since midnight.
                if (n0 == "DateOnly" || n0 == "TimeOnly") return i32();
            }
            // fix #7948 (§11.3 / §2.3 / §2.5, v0.355): the DECLARATION-shaped
            // value-builtin arms must recognise the BUILT-IN and not a USER type
            // that merely shares the spelling.
            //
            // The discriminator is `builtinTypeName(rt)` — the ONE chokepoint
            // that answers "does this TypeRef name a compiler BUILT-IN?" — and
            // it is the #2997 rule: a `builtinClassSym` is shaped
            // `decl == nullptr && moduleName.empty()`, so an IMPORTED user type
            // (the very same null-decl shape, but with a populated `moduleName`)
            // is NOT mistaken for one.
            //
            // `!rt->declaration->decl` alone was NOT that discriminator: an
            // imported type has no `ast::TypeDecl` either, so a dependency
            // module's own `public record TimeSpan` was lowered as the BUILT-IN
            // TimeSpan (i64) while the exporter laid it out as a record
            // (`%record.TimeSpan = { i32 }`). The importer then declared
            // `bz$Lib.TimeSpan$CompareTo` with an `i64` second parameter while
            // its own call site passed the record — "Call parameter type does
            // not match function signature!", an IR-verify failure with no
            // diagnostic naming the cause.
            //
            // §11.3 reserves no names, so a dependency module is free to export
            // a record called `TimeSpan` / `DateTime` / `Guid`; §2.3 says every
            // always-available name but §3.4's may be shadowed. The built-in's
            // OWN spellings are unaffected: the compiler-synthesized
            // `builtinClassSym("TimeSpan")` has an empty `moduleName`, and the
            // qualified spellings (`System.TimeSpan`) are stripped to the bare
            // built-in by #6040/#4698 before they reach here.
            if (rt->declaration &&
                (builtinTypeName(rt) == "DateTime" ||
                 builtinTypeName(rt) == "TimeSpan")) {
                return i64();
            }
            // per §2.5 / #1357: DateOnly / TimeOnly — builtinClassSym shape
            // (TypeRef produced by DateOnly.Parse / TimeOnly.Parse / ToDateTime
            // return types, and DateTime.Date / DateTime.TimeOfDay properties).
            // Must be i32, not ptrTy() — they are scalar value types, not heap ptrs.
            // fix #7948: the same user-type discriminator as the arm above.
            if (rt->declaration &&
                (builtinTypeName(rt) == "DateOnly" ||
                 builtinTypeName(rt) == "TimeOnly")) {
                return i32();
            }
            // fix #499 / §9.8: Range<T> is a compiler-intrinsic value-type
            // record. Lower it to { i64 start, i64 end, i64 step, i8 flags }
            // where flags bit 0 = IsEndInclusive (1 = `..`, 0 = `..<`).
            // Using i64 for start/end (independent of T's width) keeps the
            // struct layout uniform across Range<int>/Range<long>/etc.
            if (rt->declaration && rt->declaration->isBuiltinRangeSym()) {
                return runtimeTypes_.rangeStructType();
            }
            // §3 stdlib: collection and IO built-in classes (no user TypeDecl).
            // All are heap-allocated opaque pointers to runtime structs.
            // per stdlib §2.6: Guid is a 128-bit value type — { i64 lo, i64 hi }.
            // Unlike collections (heap pointers), a Guid lowers to the inline struct.
            if (!rt->declaration && rt->astNode && rt->astNode->name &&
                !rt->astNode->name->parts.empty() &&
                rt->headName() == "Guid") {
                return runtimeTypes_.guidStructType();
            }
            // §4.15 (#549) / §4.14 (#779): ArraySpan/ReadOnlyArraySpan (borrowing)
            // and Span/ReadOnlySpan (owning) are value structs
            // { ptr source, i32 start, i32 length } — no heap pointer.
            if (!rt->declaration && rt->astNode && rt->astNode->name &&
                !rt->astNode->name->parts.empty() &&
                (rt->headName() == "ArraySpan" ||
                 rt->headName() == "ReadOnlyArraySpan" ||
                 rt->headName() == "Span" ||
                 rt->headName() == "ReadOnlySpan" ||
                 // §3.3 (#883): ReadOnlyStringSpan shares the {ptr,i32,i32} shape
                 // (field 0 is a string pointer, not an array pointer).
                 rt->headName() == "ReadOnlyStringSpan")) {
                return runtimeTypes_.arraySpanStructType();
            }
            // §2.15 / issue #687: JsonOptions is a compiler-known value record.
            // { i1 Indented, i32 IndentWidth, i1 AllowTrailingCommas,
            //   i1 IgnoreUnknownFields, i32 MaxDepth }
            if (!rt->declaration && rt->astNode && rt->astNode->name &&
                !rt->astNode->name->parts.empty() &&
                rt->headName() == "JsonOptions") {
                return runtimeTypes_.jsonOptionsStructType();
            }
            if (!rt->declaration && rt->astNode && rt->astNode->name &&
                !rt->astNode->name->parts.empty()) {
                auto n = rt->headName();
                // #1414 stage 3: the shared heap-pointer reference-builtin name
                // set now lives in the registry (one home, snapshot-pinned).
                // This is the miss-a-list class behind #1390 (serializer pointer
                // truncation) and #1406 (SortedDictionary i32). §4.14
                // OwningBuffer<T> (bz_array_t*) is an astNode-path-only addition
                // — the FFI class names on the imported path have no local
                // astNode counterpart (they are handled by the i64/ptr branch
                // above) — so it stays an explicit delta here.
                // stdlib §7.1 (v0.360, #1394): a `Stream`-typed parameter,
                // local or field holds the object reference of whatever
                // concrete stream it was bound to (a `FileStream` or a user
                // `Stream` subclass), so it is pointer-shaped too.
                if (common::isHeapPointerReferenceBuiltin(n) ||
                    n == "OwningBuffer" || n == "Stream") {
                    return ptrTy();
                }
            }
            // §6.1 / §30.8: a CancellationToken-typed variable produced by
            // cts.Token has a non-null builtinClassSym declaration (used to
            // carry the type name through sema); recognise it by declaration name
            // so lowerTypeRef returns ptrTy() for it.
            // fix #7948: the user-type discriminator as above (an imported
            // `class CancellationToken` is a user class — it lowers to a heap
            // pointer by the class arm anyway, so this arm is unchanged for it).
            if (rt->declaration &&
                (builtinTypeName(rt) == "CancellationToken" ||
                 builtinTypeName(rt) == "CancellationTokenSource" ||
                 // stdlib §6.10 (v0.175, #808): TaskScope via builtinClassSym.
                 builtinTypeName(rt) == "TaskScope")) {
                    return ptrTy();
            }
            // per stdlib §2.6: Guid typed via builtinClassSym (declaration->name ==
            // "Guid", null decl) → value struct { i64, i64 }.
            // fix #7948: an imported user `record Guid` is a RECORD, not the
            // built-in's 128-bit value struct — same discriminator as above.
            if (rt->declaration && builtinTypeName(rt) == "Guid") {
                return runtimeTypes_.guidStructType();
            }
            // §2.5 / §29.3 (issue #495): imported TypeRefs for builtin stdlib
            // types (IEnumerable<T>, Array<T>, Task, etc.) carry the type name
            // in importedName (set by ModuleLoader — no astNode exists for
            // imported types). Recognise all the heap-allocated builtin names here
            // so they lower to ptrTy() rather than the i32 default.  The same
            // name set as the !rt->declaration && rt->astNode path above — both
            // are pointer-sized heap objects.  Value-type builtins (DateTime,
            // TimeSpan, Guid, Range) must be listed first (they fall through here
            // only if importedName is set AND the guards above did not match).
            if (!rt->declaration && !rt->astNode && !rt->importedName.empty()) {
                auto n = rt->importedName;
                // Value types — mirror the astNode guards above.
                if (n == "DateTime" || n == "TimeSpan") return i64();
                // fix #2829 / §32.7 / stdlib §10.0: IntPtr/UIntPtr are
                // pointer-sized INTEGER value types (i64 on the host), not
                // C-boundary reference types — mirror the astNode arm at
                // line ~944-945 (IntPtr/UIntPtr → i64()).
                if (n == "IntPtr" || n == "UIntPtr") return i64();
                if (n == "Guid")  return runtimeTypes_.guidStructType();
                if (n == "Range") return runtimeTypes_.rangeStructType();
                // §4.15 (#549) / §4.14 (#779) / §3.3 (#883): span value structs.
                if (n == "ArraySpan" || n == "ReadOnlyArraySpan" ||
                    n == "Span" || n == "ReadOnlySpan" ||
                    n == "ReadOnlyStringSpan")
                    return runtimeTypes_.arraySpanStructType();
                // Heap-pointer types — all stdlib collection/interface/task names.
                // #1414 stage 3: the shared set lives in the registry (one home,
                // snapshot-pinned). The FFI class names are an imported-path-only
                // delta (their astNode counterparts lower to i64/ptr in the
                // FFI branch above, which imported types never reach), so they
                // stay explicit here. (This path has no OwningBuffer entry —
                // preserved: it was never in the imported list.)
                if (common::isHeapPointerReferenceBuiltin(n) ||
                    // §32.5 / stdlib §10: imported FFI-boundary REFERENCE types
                    // — opaque pointers at the C boundary (char*, wchar*, void*).
                    // IntPtr/UIntPtr are deliberately absent: per §32.7 and stdlib
                    // §10.0 they are pointer-sized INTEGER value types (i64 on the
                    // host), lowered above by the value-types branch.
                    // fix #2829 / §32.7 / stdlib §10.0: lumping IntPtr/UIntPtr in
                    // here returned `ptr` on the imported-name path, mismatching
                    // the astNode-path `i64` and tripping ICmpInst::AssertOK /
                    // cast<IntegerType> at the caller.
                    n == "CString" || n == "WString" || n == "RawBytes" ||
                    // stdlib §7.1 (v0.360, #1394): mirror the astNode arm.
                    n == "Stream") {
                    return ptrTy();
                }
            }
            // #405 / §31.1 / §31.4: a built-in exception type (Exception or a
            // §31.4 subtype) has no user TypeDecl but IS a reference type — a
            // heap-allocated object (vtable + message). It must lower to a
            // pointer; without this it fell through to the i32 value default,
            // truncating the exception pointer wherever a built-in exception was
            // a field / local / parameter / return (so an owned field/local of
            // built-in-exception type stored a clobbered half-pointer that the
            // §28.4 / §28.10 auto-dispose then freed at the wrong address).
            //
            // #1621: the name comes from `headName()` (astNode's syntactic name
            // when the type was written directly in source, falling back to
            // `importedName`) rather than requiring `rt->astNode` — a multi-type
            // catch-arm binding's nearest-common-base can be a SYNTHETIC
            // built-in-ancestor TypeRef (`ExprTC::builtinAncestorTypeRef`, minted
            // when the NCB is reached only via the built-in exception hierarchy
            // table, e.g. the `Exception` common to sibling `OverflowException`
            // and `ArgumentException`) which carries no astNode at all; without
            // this fallback it fell through to the i32 default below — the exact
            // pointer-truncation bug this check exists to prevent.
            if (!rt->declaration) {
                auto exName = rt->headName();
                if (!exName.empty() &&
                    builtinVtable_.find(std::string(exName)) !=
                        builtinVtable_.end())
                    return ptrTy();
            }
            if (rt->declaration &&
                (rt->declaration->kind == ast::TypeDeclKind::Class ||
                 rt->declaration->kind == ast::TypeDeclKind::Interface)) {
                return ptrTy();  // reference types are heap pointers
            }
            // §9.4: a record is a value type, lowered to a first-class
            // LLVM struct value.
            if (rt->declaration &&
                rt->declaration->kind == ast::TypeDeclKind::Record) {
                // issue #460: a CONCRETE generic-record instantiation appearing
                // as a type annotation (a method return / parameter / field of
                // `Box<string>`) must lower to the SAME specialized struct the
                // construction + field-access sides produce, or the function
                // signature ({i32} placeholder) disagrees with the body
                // (specialized) and the return/store IR is malformed. Set up a
                // temporary substitution from the record's concrete type args
                // (resolved under any OUTER subst, so `Box<T>` inside a
                // `Pair<string>` body maps T → its concrete type), and lower
                // the record struct under it. A non-generic record (no
                // genericArgs) keeps the unspecialized struct.
                // fix #3143 (§14.1 / §2.5, v0.254): parameter names through the
                // one both-sources walk. Read off the AST decl alone, an
                // IMPORTED generic record named as a method PARAMETER or RETURN
                // type fell to `recordStruct(...)` below — the erased
                // `%record.R = { i32, i32 }` placeholder — while every other
                // spelling of the same value in the same program produced
                // `%record.R$spec0`: measured on a real two-module build as
                // "Function return type does not match operand type of return
                // inst!" and "Call parameter type does not match function
                // signature!".
                const std::vector<std::string_view> rGpNames =
                    rt->genericArgs.empty()
                        ? std::vector<std::string_view>{}
                        : sema::genericParamNames(rt->declaration);
                if (!rGpNames.empty() &&
                    rGpNames.size() == rt->genericArgs.size()) {
                    // fix #428 phase a / §14.2 / §9.4: a GENERIC RECORD's type
                    // annotation (`Box<T>` as a method return or param type) should
                    // lower to the SAME struct the body will use.  When all type
                    // args are UNRESOLVED type-parameters (no declaration, single-
                    // part name, not bound in the outer subst_), lowering
                    // each arg with the current (possibly empty) substitution
                    // produces the i32 placeholder — identical in value to the
                    // concrete `int` arg but a different LLVM named struct type
                    // (e.g. %record.Box$spec0 vs %record.Box).  The template body
                    // uses the UNSPECIALIZED %record.Box (classStruct with no
                    // active subst), so the two differ and LLVM rejects the `ret`
                    // instruction.  Skip specialization when every arg is still an
                    // unbound placeholder; the caller (declareFunctions, template
                    // body) is building the unspecialized template and must use the
                    // same base struct as the template body.
                    // An unbound type param: Named kind, no declaration,
                    // single-part name, no generic args of its own (#787), NOT
                    // bound in the current outer subst, and NOT a builtin class
                    // name (#5242: `Box<Stopwatch>` is concrete). The predicate
                    // is shared with lowerNew (LlvmBackend_Exprs2.cpp) via
                    // isUnboundTemplateArg so the two cannot disagree (#3143).
                    bool allUnbound = true;
                    for (const auto& arg : rt->genericArgs) {
                        if (!isUnboundTemplateArg(arg)) {
                            allUnbound = false;
                            break;
                        }
                    }
                    if (allUnbound)
                        return recordStruct(rt->declaration);  // unspecialized

                    auto savedSubst = subst_.llvmTypes();
                    auto savedSemaTy = subst_.semaTypes();
                    std::unordered_map<std::string_view, llvm::Type*> newSubst;
                    std::unordered_map<std::string_view, const sema::TypeRef*>
                        newSema;
                    for (std::size_t gi = 0; gi < rGpNames.size(); ++gi) {
                        newSubst[rGpNames[gi]] =
                            lowerTypeRef(rt->genericArgs[gi]);
                        // §14.1 (#766): resolve a generic ARGUMENT that is itself
                        // a bare type parameter of an enclosing scope (the `T` in
                        // `new R<T>()` inside `Make<T>()`) through the active
                        // outer substitution, so the inner record's sema-type map
                        // holds the CONCRETE type (`int`), not the unresolved
                        // `T`. Otherwise the field layout uses the i32 placeholder
                        // while the value is the 8-byte nullable struct → an
                        // 8-into-4 stack write (SIGSEGV). A concrete arg is
                        // returned unchanged.
                        newSema[rGpNames[gi]] =
                            resolveTypeParamRef(rt->genericArgs[gi]);
                    }
                    subst_.unscopedWrite().llvmTypes = std::move(newSubst);
                    subst_.unscopedWrite().semaTypes = std::move(newSema);
                    llvm::StructType* spec = recordStruct(rt->declaration);
                    subst_.unscopedWrite().llvmTypes = std::move(savedSubst);
                    subst_.unscopedWrite().semaTypes = std::move(savedSemaTy);
                    return spec;
                }
                return recordStruct(rt->declaration);
            }
            // §10.3 (#740): an enum lowers to its underlying integer type
            // (default i32; `: byte|short|long|...` widen/narrow accordingly).
            if (rt->declaration &&
                rt->declaration->kind == ast::TypeDeclKind::Enum)
                return enumLlvmType(rt->declaration);
            // §35 (v0.200, #2045): a choice lowers to a value-type struct
            // `{ i32 tag, case0_payload, case1_payload, ... }` — see
            // choiceStruct for the layout rationale. This is the
            // non-nullable form; the nullable `C?` wraps this struct in
            // nullableValueStructTy's `{ i8 hasValue, <choice struct> }` —
            // fix #2447 / §35.9: this branch is reached ONLY for a
            // non-nullable choice, because isNullableValueTy (consulted at
            // the top of this function) now recognizes a nullable choice
            // via isNullableChoiceTy and routes it through
            // nullableValueStructTy before control ever reaches here. Before
            // #2447, isNullableValueTy did NOT recognize choices, so a
            // nullable choice fell through to THIS branch regardless of
            // `rt->nullable` — returning the bare struct with no null
            // representation, contradicting this very comment (a
            // long-standing aspirational note that was never actually
            // wired up) and crashing the first time downstream code tested
            // a (non-existent) hasValue tag.
            if (rt->declaration &&
                rt->declaration->kind == ast::TypeDeclKind::Choice) {
                // #2047: a CONCRETE generic-choice annotation (`Result<C,
                // string>` as a local/param/field type) must lower to the SAME
                // specialized struct construction/match/disposal produce — mirror
                // the record branch above: install a temporary substitution from
                // the choice's concrete type args (resolved under any outer
                // subst) and lower under it, unless every arg is still an unbound
                // template parameter (then the caller is the unspecialized
                // template and must share its base struct).
                // fix #3143 (§14.1 / §2.5, v0.254): parameter names through the
                // one both-sources walk — the choice twin of the record branch
                // above, so an imported generic choice annotation lowers to the
                // same specialized struct its construction/match sides produce.
                const std::vector<std::string_view> cGpNames =
                    rt->genericArgs.empty()
                        ? std::vector<std::string_view>{}
                        : sema::genericParamNames(rt->declaration);
                if (!cGpNames.empty() &&
                    cGpNames.size() == rt->genericArgs.size()) {
                    // fix #5242 (§14.1, v0.313): the shared predicate (see the
                    // record branch above).
                    bool allUnbound = true;
                    for (const auto& arg : rt->genericArgs) {
                        if (!isUnboundTemplateArg(arg)) {
                            allUnbound = false;
                            break;
                        }
                    }
                    if (allUnbound)
                        return choiceStruct(rt->declaration);  // unspecialized
                    auto savedSubst = subst_.llvmTypes();
                    auto savedSemaTy = subst_.semaTypes();
                    std::unordered_map<std::string_view, llvm::Type*> newSubst;
                    std::unordered_map<std::string_view, const sema::TypeRef*>
                        newSema;
                    for (std::size_t gi = 0; gi < cGpNames.size(); ++gi) {
                        newSubst[cGpNames[gi]] =
                            lowerTypeRef(rt->genericArgs[gi]);
                        newSema[cGpNames[gi]] =
                            resolveTypeParamRef(rt->genericArgs[gi]);
                    }
                    subst_.unscopedWrite().llvmTypes = std::move(newSubst);
                    subst_.unscopedWrite().semaTypes = std::move(newSema);
                    llvm::StructType* spec = choiceStruct(rt->declaration);
                    subst_.unscopedWrite().llvmTypes = std::move(savedSubst);
                    subst_.unscopedWrite().semaTypes = std::move(savedSemaTy);
                    return spec;
                }
                return choiceStruct(rt->declaration);
            }
            // fix #1220 (residual) / stdlib §4.8 / §5 / issue #2794:
            // DictionaryEntry<K,V> is the element type for a Dictionary LINQ
            // pipeline. Pre-#2794 it was a synthetic Named TypeRef
            // (importedName="DictionaryEntry", no declaration/astNode) with
            // genericArgs=[K,V]; #2794 added it to `builtinTypeArity` so it
            // resolves as a WRITTEN type annotation too — that written form
            // carries an astNode, so the guard had to be relaxed to match
            // either path via headName() (which reads astNode->name->parts[0]
            // for written refs and falls back to importedName for synthetic).
            // DrainedEntry<K,V> is the OwningDictionary.Drain() iterator's
            // element type — same shape, same lowering. Both lower as a
            // 2-field struct {K, V} — the layout lowerDictEntryFor,
            // lowerDictDrainFor, and lowerExpr's DictionaryEntry GEP path
            // expect. Without this it fell to `i32`, so lowerLazyLinqFor
            // allocated a 4-byte slot and the loop-body GEP on the
            // DictionaryEntry fields crashed or loaded garbage.
            if (!rt->declaration &&
                (rt->headName() == "DictionaryEntry" ||
                 rt->headName() == "DrainedEntry") &&
                rt->genericArgs.size() >= 2 &&
                rt->genericArgs[0] && rt->genericArgs[1]) {
                llvm::Type* kTy = lowerTypeRef(rt->genericArgs[0]);
                llvm::Type* vTy = lowerTypeRef(rt->genericArgs[1]);
                if (kTy && vTy)
                    return llvm::StructType::get(llvm_, {kTy, vTy});
            }
            // §31.4: ExceptionInfo(TypeName, Message, StackTrace) — the built-in
            // record element of Exception.CauseChain. No user TypeSymbol
            // (declaration == null); recognise it by name (astNode or
            // importedName == "ExceptionInfo") and lower it to three consecutive
            // bz_string* — a 24-byte {ptr,ptr,ptr} value, the layout the runtime
            // snapshot (bz_exc_causechain_link) writes and the field-access
            // codegen reads. Gives Array<ExceptionInfo> an element size of 24.
            if (!rt->declaration &&
                ((rt->astNode && rt->astNode->name &&
                  !rt->astNode->name->parts.empty() &&
                  rt->astNode->name->parts.back() == "ExceptionInfo") ||
                 rt->importedName == "ExceptionInfo")) {
                return llvm::StructType::get(llvm_, {ptrTy(), ptrTy(), ptrTy()});
            }
            // stdlib §5 (#758): a lazy-LINQ enumerable sentinel TypeRef (Named
            // kind, null declaration/astNode, empty importedName, non-empty
            // genericArgs) is a heap `bz_lazy_t*`, not a value type — it falls
            // through every guard above to this value-kind fallback and would
            // wrongly lower to i32, declaring a SelectMany-style selector lambda
            // `(n) => arr.Where(...)` with an i32 return while its body returns
            // a `ptr` (the IR_FAIL "return type does not match operand type").
            // Lower it to a pointer. // per stdlib §5
            if (isLazyEnumerableType(rt)) return ptrTy();
            // fix #3577 (§2.8.3 rule 3, v0.286): the RESIDUE of the path
            // #3540 closed for the §11.6 case. A `Kind::Named` TypeRef that
            // survives every prior arm — no Class/Interface/Record
            // declaration, no builtin name match (DateTime/TimeSpan/Guid/
            // Range/Span/.../isHeapPointerReferenceBuiltin/builtinVtable_/
            // lazy-enumerable), no generic-subst binding — and carries an
            // IMPORTED QUALIFIED PATH NAME (importedName non-empty AND
            // contains a `.`) is a type from another module that the
            // loader could not resolve. Silently lowering it to i32 is the
            // bug: a pointer-sized type (a class or interface) gets
            // truncated to 32 bits and survives until the IR verifier
            // happens to catch the type mismatch at a function signature
            // (#3540), or — the unlucky case in #495 — does not, and is
            // later stored as a truncated half-pointer in a struct field
            // (SIGSEGV) or used in a load (SIGABRT). The spec asks for a
            // diagnostic naming the type (§2.8.3 rule 3, "a build whose
            // closure contains disagreeing descriptions … is ill-formed,
            // with a diagnostic naming the artifacts and recommending
            // recompilation of the dependents"); emit one and return the
            // i32 placeholder so the caller still has a Type* to thread
            // through (hasErrors() rejects the module at the end of
            // emission per #628).
            //
            // ⚠ SCOPE: the `.`-contains predicate is the §11.6 QUALIFIED
            // PATH discriminator the issue's analysis recommends
            // (verbatim: "A narrower predicate — 'reject when the
            // unresolved name contains a `.`' — would work for the
            // nested-type family specifically"). An `importedName`-empty
            // shape (a bare unbound type parameter `T` in an
            // UNSPECIALIZED generic-method TEMPLATE body) is intentionally
            // NOT diagnosed: the template body is emitted as "dead" IR per
            // #567 and the i32 placeholder is what keeps the template's
            // signatures consistent with its per-instantiation
            // specializations (#460). An `importedName`-set but
            // dot-free shape (a CROSS-MODULE generic-method type parameter
            // like `T`, where the loader correctly carries the parameter
            // NAME across the artifact boundary but cannot bind it to a
            // local declaration — the substitution is applied at the
            // consumer's monomorphization site, not here) is also NOT
            // diagnosed: diagnosing it would reject every cross-module
            // program that uses a generic method on a generic class.
            // // per §2.8.3 rule 3
            if (!rt->importedName.empty() &&
                rt->importedName.find('.') != std::string_view::npos &&
                !ctx_.diagnostics().hasErrors()) {
                SourceLocation at = rt->astNode ? rt->astNode->span.begin
                                                : SourceLocation{};
                std::string name(!rt->headName().empty()
                                     ? std::string(rt->headName())
                                     : std::string("<unnamed>"));
                ctx_.diagnostics().report(
                    Severity::Error, at,
                    std::string("cannot lower imported Named type `") + name +
                        "`: the type is unresolved at codegen (no "
                        "declaration matched any builtin arm — DateTime/"
                        "TimeSpan/Guid/Range/Span/heap-pointer builtins/"
                        "exception vtable — and no generic substitution "
                        "applied); §2.8.3 rule 3 requires the artifact "
                        "interface to carry enough to reconstruct every "
                        "public signature. Without that, i32 is the silent "
                        "fallback and a pointer-sized type is truncated to "
                        "32 bits (#3577, residue of #3540).");
            }
            // fix #6870 (§14.2 / §11.8, v0.343): a bare
            // type parameter whose constraints make it a REFERENCE (§14.2's
            // `class` arm, or a class-type bound) is erased to a `ptr` in the
            // ERASED TEMPLATE, not to the `int` (i32) placeholder.
            //
            // WHY the placeholder was wrong here. The erased template is the
            // body a caller runs when it instantiates the declaration at `int`;
            // the placeholder therefore has to be able to hold what the
            // substitution holds. For `where T: class` / `where T: SomeClass`
            // `int` is NOT a legal substitution at all (§14.2's table) — so the
            // placeholder is not a conservative stand-in for the parameter, it
            // is a representation the parameter can never hold.
            //
            // An INTERFACE bound (`where T: IFoo`) is deliberately NOT covered
            // here: §14.2 admits a RECORD for it as well as a class, and a
            // record arrives BY VALUE where a class arrives as a pointer, so
            // there is no single uniform erased representation and erasing
            // the parameter as a pointer would be unsound. That shape is the
            // remaining part of #6870.
            //
            // The erasure was observable: with `T` at i32, a `T`-typed
            // receiver is an i32, so the interface/vtable dispatch has nothing
            // to dispatch on (issue #484's non-pointer-receiver guard) and the
            // member call did not lower at all — the compile stopped on the
            // internal "#1386" diagnostic. With the reference erasure the
            // receiver is a `ptr` and the member call dispatches through the
            // runtime itable (`bz_itable_lookup`), exactly as the
            // per-instantiation specialization does.
            //
            // ONLY the erased template is affected: a specialization resolves
            // the name through `subst_` (the arm above) before reaching
            // this fallback, so its concrete type is untouched.
            if (subst_.llvmTypes().find(rt->headName()) == subst_.llvmTypes().end() &&
                typeParamErasedAsReference(rt->headName()))
                return ptrTy();
            return i32();  // value-kind named — int
        case sema::TypeRef::Kind::InlineArray: {
            // §15.1: [N]T is an LLVM fixed-size array [N x elemType].
            // N is an IntLiteralExpr, or a folded compile-time size (#734:
            // arraySizeValue, set by sema for a member-`const` size); element
            // type recurses.
            // fix #3183 (§15.1 / §2.8.3 rule 4, v0.254): admit a size that
            // survived as a FOLDED VALUE with no AST node behind it — which is
            // every IMPORTED inline array, whose `arraySizeValue` the loader now
            // restores from the metadata. The old guard demanded the `ast::Expr`
            // and so gave up before ever reaching the `arraySizeValue` arm
            // fifteen lines below, returning the bare `i32` placeholder: a
            // 4-byte layout against the exporter's `N * sizeof(elem)`, measured
            // as an ASan stack-buffer-overflow on construction.
            //
            // These two lines are now EXACTLY
            // `sema::serializationComponentTypeIsEmittable`'s condition
            // (SymbolCollection.cpp), whose comment already claimed to state
            // that condition "once, here, so the two cannot drift". They HAD
            // drifted — harmlessly, only because no importer ever set
            // `arraySizeValue` — and #3183 is what makes the difference
            // observable. A size that is neither an AST expression nor a folded
            // value still falls to the placeholder, which is what keeps an
            // unfoldable size failing loudly rather than silently.
            if (!rt->arrayElement) return i32();
            if (!rt->arraySize && rt->arraySizeValue < 0) return i32();
            // fix #3528 (§4.7 / §15.1, v0.286): `unitStorageTy`, the ONE
            // spelling of "the storage form of a lowered type" (#3527). §15.1's
            // element-type rule reads over the total, disjoint §3.2
            // classification ("value type" / "class type" / "runtime-managed
            // reference type") with no unit-type carve-out — unlike the
            // explicit `[N][M]T` multi-dimensional exclusion beside it — and
            // §4.7/§3.2 both classify the unit type as a value type, so `[N]()`
            // is an admitted element shape, not a rejection. `lowerTypeRef`
            // answers `void` for exactly the unit type's `Kind::Unit` arm, and
            // `void` is not a legal LLVM array ELEMENT type any more than it is
            // a legal alloca/parameter/struct-member type: `ArrayType::get`
            // does not itself validate this in a release (assertions-off)
            // LLVM, so the trap surfaced one level up, inside
            // `DataLayout::getPrefTypeAlign` at the array's OWN alloca —
            // `entryAlloca` already substitutes its TOP-level type, but a `[3
            // x void]` array is not void at the top level, so that guard never
            // saw it (measured rc=132, SIGILL, no diagnostic, for both a local
            // `var a: [3]() := [(), (), ()];` and a parameter `(a: [2]())`).
            // Every existing storage substitution in this family tests the
            // TOP-level lowered type; this is the first one applied one level
            // down, at the ELEMENT — the same fix `unitStorageTy` exists to
            // keep from being re-derived at a ninth site.
            llvm::Type* elem = unitStorageTy(lowerTypeRef(rt->arrayElement));
            // fix #2936: decode the lexeme with the ONE literal parser. This
            // was `std::stoull(text)` — base 10 — so `[0x5]int` became a
            // 0-element array and `[5_0]int` a 5-element one, SILENTLY. Note
            // this arm is tried BEFORE the folded `arraySizeValue` below, so a
            // bare literal never reached sema's (correct) fold: `[0x3 + 2]int`
            // was right while `[0x5]int` was wrong, which is what made the
            // split visible.
            if (auto* lit =
                    dynamic_cast<const ast::IntLiteralExpr*>(rt->arraySize))
                return llvm::ArrayType::get(
                    elem,
                    static_cast<std::uint64_t>(parseIntLiteral(lit->text)));
            if (rt->arraySizeValue >= 0)  // #734: folded member-const size
                return llvm::ArrayType::get(
                    elem, static_cast<uint64_t>(rt->arraySizeValue));
            return i32();
        }
        case sema::TypeRef::Kind::Function:
            // CG60: a function type `(T1, …) -> R` — stored as an opaque
            // pointer to the function body (a plain function pointer in
            // the non-capturing / single-representation case).
            return ptrTy();
        default:
            return i32();
    }
}


llvm::Type* Emitter::storageType(const sema::Symbol* m) {
    // fix #2533 (§24/§22.8/§2.8.2 clause 1, v0.236): an event's backing
    // storage is a runtime `EventSource<T>` (`AsyncEventSource<T>` for async)
    // referenced by an OPAQUE POINTER (§24), NOT the event's payload type.
    // The wire-carried MetaMember::type for an IMPORTED event is its `: T`
    // PAYLOAD type (e.g. `EvB2421` in the issue's repro), not the EventSource
    // storage type — so the imported-member-type fallback below would happily
    // pick that payload type up and LAY the struct out with the payload record
    // in the event slot, mis-aligning the importer's struct relative to the
    // exporter's. Concretely: the exporter's BaseWithEvt2421 struct is `{ ptr,
    // i8, ptr }` (vtable, disposed flag, EventSource ptr) at offset 16; the
    // importer's Derived2421 struct, with the event laid out as the payload
    // record `EvB2421`, became `{ ptr, i8, %EvB2421 }` (where %EvB2421 is a
    // `{ i32 }` payload record, alignment 4) — the EventSource landed at
    // offset 12 inside that struct. The exporter's `bz$<Base>$init` (called
    // via `emitImportedBaseFieldInit`) writes the EventSource at offset 16
    // per the exporter's struct, but the importer's itable accessor
    // (`bz$Derived2421$Ready$evtget`) reads at offset 12 per the importer's
    // struct — the byte read is not the EventSource, so `bz_event_add`
    // dereferences a junk pointer and SEGVs (#2533). This check has to come
    // BEFORE the imported-member-type fallback (and the fd/pd branches, which
    // are also decl-dependent) so EVERY event — local or imported, sync or
    // async, payload or unit — gets the same opaque pointer storage the
    // exporter uses. The `isEventStatic`/`isEventAsync` wire bits
    // (added by #2421) carry the sync/async classification that determines
    // whether the slot is initialized at all (`collectInstanceStorage` /
    // `emitOwnFieldInit` gate on `eventIsStatic`); the storage TYPE itself is
    // always `ptr` regardless of either bit.
    if (dynamic_cast<const sema::EventSymbol*>(m))
        return ptrTy();
    // §9.1: a record's positional field carries its type on the
    // originating Param, not a FieldDecl (its `decl` is the TypeDecl).
    // fix #2516: for an IMPORTED positional field the importer synthesizes a
    // null-type ast::Param so `fs->posParam != nullptr` distinguishes
    // positional from body fields at the sema layer (SymbolCollection.cpp /
    // ModuleLoader.cpp) — but the type itself is NOT recoverable from that
    // synthetic Param. Fall through to the importedMemberType side table so
    // the layout gets the real field type from `fieldTypes_`.
    if (auto* fs = dynamic_cast<const sema::FieldSymbol*>(m))
        if (fs->posParam && fs->posParam->type)
            // fix #3527 (§4.7 / §9.1, v0.283): `unitStorageTy`, like the body-
            // field and auto-property arms below. #2827 added the `()`→one-byte
            // substitution to those two and not to this one, so a §9.1
            // POSITIONAL field of unit type stayed `void` and `recordStruct`
            // laid the record out with a `void` MEMBER. `setupBoxDescriptors`
            // mints a ToString thunk for every record in the module and that
            // thunk LOADS the record value, so merely DECLARING `record R(A:
            // int, U: ());` — with no value of it anywhere — killed `bezelc`
            // with SIGILL and no diagnostic (measured rc=132 on ef339fa).
            return unitStorageTy(lowerType(fs->posParam->type.get()));
    // §2.5 / §22.8 (issue #328 FINDING [7]): an IMPORTED instance field has no
    // ast::FieldDecl — its resolved type rides the importedMemberType side table
    // (ModuleLoader). Without consulting it, an imported field of a non-int type
    // (string/class/long/double) would fall through to the i32 default below,
    // giving the imported instance the WRONG layout (size + every field offset
    // after it), so a cross-module `new` + field read would load garbage. The
    // field type is needed for the instance layout the constructor and field
    // accesses depend on; this is the layout half of the FINDING [7] fix.
    if (auto* mem = dynamic_cast<const sema::MemberSymbol*>(m))
        if (mem->decl == nullptr)
            if (sema::TypeRef* tr = ctx_.importedMemberType(mem))
                return lowerTypeRef(tr);
    if (auto* fd = dynamic_cast<const ast::FieldDecl*>(m->decl)) {
        // fix #2827 (§14.2 / §4.7, v0.282): a field whose declared type is
        // the NON-nullable unit type (`()`) must substitute the §4.7 one-byte
        // placeholder (`unitPlaceholderTy`) — `lowerType`'s `Kind::Unit` arm
        // returns `void`, and `void` is unsized, so a struct field typed
        // `void` produces a GEP into an unsized type and the IR verifier
        // aborts. Concretely:
        //   `public class Holder<T> { public v: T; }
        //    using var h := new Holder<()>();`
        // emitted `getelementptr … %"class.Holder$spec0", ptr %1, i32 0, i32
        // 0` on a `void`-typed field 0 — MEASURED on d34c8b4. The substitution
        // is the SAME `unitPlaceholderTy()` swap the §4.7 local-decl path
        // (`lowerLocalDecl`, #1619) and the parameter-signature builders
        // (#1619 / #3105 / #4493) already make — each unit field occupies
        // one inert byte, and §4.7's "one value" property means no byte
        // pattern distinguishes it from another, so the placeholder is
        // faithful. A `()?` target never reaches here (`isNullableValueTy`
        // claims `()?` first and returns the tagged `{i8, i8}` optional — a
        // real first-class type, no substitution needed).
        // fix #3527: asked through `unitStorageTy` rather than spelled inline,
        // so this arm and the two beside it cannot drift again.
        return unitStorageTy(lowerType(fd->type.get()));
    }
    if (auto* pd = dynamic_cast<const ast::PropertyDecl*>(m->decl)) {
        // Same #2827 substitution as the field arm above — an auto-property
        // with `()?`-shaped backing storage is reduced by `lowerType` to its
        // declared type's LLVM type, which is `void` for `()`. Gated
        // identically.
        // fix #3527: same one spelling as the two arms above.
        return unitStorageTy(lowerType(pd->type.get()));
    }
    return i32();
}


// fix #2889 (§14.1 "Generic declarations" / §12 "Inheritance and Dispatch" /
// §22.8 "Field initializers", v0.240). See the declaration comment in
// LlvmBackend_impl.hpp.
//
// The layout/substitution machinery keys type-parameter bindings by PARAMETER
// NAME in one flat map. When `t` is a GENERIC class, every site that installs a
// substitution for it binds `t`'s OWN parameter names only (`lowerNew` from the
// `new` site's type arguments, method emission from the receiver's). Storage
// INHERITED from a generic ancestor is declared in terms of the ANCESTOR's
// parameter names, so unless `t` happens to spell the base's argument with the
// same name (`class D<T> : B<T>` — the one shape that worked), no binding named
// it and `storageType` fell to its i32 placeholder for every inherited
// parameter-typed field.
//
// This composes the missing half: for each generic ancestor on `t`'s class base
// chain, ask `computeAncestorGenericSubst` (the shared #2840 helper #2860/#2873/
// #2882 already use, which resolves each level's base arguments through the
// level below and refuses rather than guessing) for that ancestor's own
// parameter bindings, and report the ones the active substitution does not
// already carry.
//
// MOST-DERIVED WINS. The chain is walked outward-in and a name already bound —
// by the active substitution, or by a nearer ancestor — is never overwritten.
// That keeps `t`'s own parameters meaning `t`'s own type arguments for `t`'s own
// fields. It also means a base that REUSES a derived parameter's spelling for a
// different argument (`class D<T> : B<string>` where `B`'s parameter is also
// named `T`) keeps today's behaviour: one flat name-keyed map cannot represent
// two bindings of `T` at once. That is a pre-existing limitation of the
// substitution representation, not of this composition — filed separately rather
// than papered over here.
//
// fix #10010 (§14.1 / §12.1, v0.361): this is the ALLOCATION face, and it is
// NOT where the reader-side symptom of a reused spelling was decided — the
// inherited slot's LAYOUT is resolved per declaring class by
// `instanceStorageTypes` (#2897, Phase 1/Phase 2), and the READER face now
// takes the base's own parameter binding from the ancestor's map
// (`computeAncestorGenericSubst`, keyed by the BASE's own parameter names)
// rather than from this flat map. So the limitation above is confined to the
// flat map itself.
bool Emitter::ancestorGenericSubstAdditions(
        const sema::TypeSymbol* t,
        std::unordered_map<std::string_view, llvm::Type*>& addSubst,
        std::unordered_map<std::string_view, const sema::TypeRef*>& addSema) {
    if (!t || t->genericParams.empty() || subst_.llvmTypes().empty()) return false;
    sema::TypeRef synth;
    synth.kind = sema::TypeRef::Kind::Named;
    synth.declaration = const_cast<sema::TypeSymbol*>(t);
    for (const sema::TypeSymbol* anc = symbol_queries::baseClassOf(t); anc;
         anc = symbol_queries::baseClassOf(anc)) {
        if (anc->genericParams.empty()) continue;
        std::unordered_map<std::string_view, llvm::Type*> ancSubst;
        std::unordered_map<std::string_view, const sema::TypeRef*> ancSema;
        if (!computeAncestorGenericSubst(&synth, anc, ancSubst, ancSema))
            continue;
        for (const auto& [nm, ty] : ancSubst) {
            if (subst_.llvmTypes().count(nm) || addSubst.count(nm)) continue;
            addSubst[nm] = ty;
            auto sit = ancSema.find(nm);
            if (sit != ancSema.end()) addSema[nm] = sit->second;
        }
    }
    return !addSubst.empty();
}


// fix #2897 (§14.1 "Generic declarations" / §12 "Inheritance and Dispatch" /
// §22.8 "Field initializers", v0.240). See the declaration comment in
// LlvmBackend_impl.hpp.
std::vector<const sema::TypeSymbol*> Emitter::instanceStorageOwners(
        const sema::TypeSymbol* t, std::size_t n) {
    // Default every slot to `t` itself, so a slot no level claims (which the
    // prefix accounting below cannot produce, but a future change might) is
    // resolved exactly as today rather than under some ancestor's map.
    std::vector<const sema::TypeSymbol*> owners(n, t);
    std::vector<const sema::TypeSymbol*> chain;
    for (const sema::TypeSymbol* c = t; c; c = symbol_queries::baseClassOf(c))
        chain.push_back(c);
    // Root-first: `collectInstanceStorage(L)` is L's ancestors' storage followed
    // by L's own (§ prefix layout), so the slots it adds beyond the level above
    // are exactly the ones L declares.
    std::size_t prev = 0;
    for (auto it = chain.rbegin(); it != chain.rend(); ++it) {
        std::vector<const sema::Symbol*> s;
        collectInstanceStorage(*it, s);
        for (std::size_t i = prev; i < s.size() && i < n; ++i) owners[i] = *it;
        prev = s.size();
    }
    return owners;
}


// fix #2897 (§14.1 / §12 / §22.8, v0.240). See the declaration comment in
// LlvmBackend_impl.hpp.
std::vector<llvm::Type*> Emitter::instanceStorageTypes(
        const sema::TypeSymbol* t) {
    std::vector<const sema::Symbol*> storage;
    collectInstanceStorage(t, storage);
    std::vector<llvm::Type*> tys(storage.size(), nullptr);
    if (storage.empty()) return tys;
    if (subst_.llvmTypes().empty()) {
        for (std::size_t i = 0; i < storage.size(); ++i)
            tys[i] = storageType(storage[i]);
        return tys;
    }
    const std::vector<const sema::TypeSymbol*> owners =
        instanceStorageOwners(t, storage.size());

    // Phase 1: each generic ANCESTOR's OWN parameter bindings, resolved while the
    // ACTIVE substitution is still installed — `computeAncestorGenericSubst`
    // seeds a bare synthesized receiver out of it (#2889) and re-derives every
    // level POSITIONALLY from the base clause, which is why a shared parameter
    // spelling cannot confuse it. An ancestor it cannot resolve is left out and
    // keeps the flat map, exactly as today.
    std::vector<const sema::TypeSymbol*> ancs;
    std::vector<std::unordered_map<std::string_view, llvm::Type*>> ancSubsts;
    std::vector<std::unordered_map<std::string_view, const sema::TypeRef*>>
        ancSemas;
    sema::TypeRef synth;
    synth.kind = sema::TypeRef::Kind::Named;
    synth.declaration = const_cast<sema::TypeSymbol*>(t);
    for (const sema::TypeSymbol* o : owners) {
        if (!o || o == t || o->genericParams.empty()) continue;
        bool seen = false;
        for (const sema::TypeSymbol* a : ancs) if (a == o) { seen = true; break; }
        if (seen) continue;
        std::unordered_map<std::string_view, llvm::Type*> s;
        std::unordered_map<std::string_view, const sema::TypeRef*> sm;
        if (!computeAncestorGenericSubst(&synth, o, s, sm)) continue;
        ancs.push_back(o);
        ancSubsts.push_back(std::move(s));
        ancSemas.push_back(std::move(sm));
    }
    if (ancs.empty()) {
        for (std::size_t i = 0; i < storage.size(); ++i)
            tys[i] = storageType(storage[i]);
        return tys;
    }

    // Phase 2: each member under its declaring class's substitution. `installed`
    // tracks which map is currently in place (ancs.size() == the caller's own),
    // so the maps are copied only when the declaring class actually changes —
    // storage is grouped by level, so that is once per level.
    auto savedSubst = subst_.llvmTypes();
    auto savedSema = subst_.semaTypes();
    std::size_t installed = ancs.size();
    for (std::size_t i = 0; i < storage.size(); ++i) {
        std::size_t ai = ancs.size();
        for (std::size_t k = 0; k < ancs.size(); ++k)
            if (ancs[k] == owners[i]) { ai = k; break; }
        if (ai != installed) {
            if (ai == ancs.size()) {
                subst_.unscopedWrite().llvmTypes = savedSubst;
                subst_.unscopedWrite().semaTypes = savedSema;
            } else {
                subst_.unscopedWrite().llvmTypes = ancSubsts[ai];
                subst_.unscopedWrite().semaTypes = ancSemas[ai];
            }
            installed = ai;
        }
        tys[i] = storageType(storage[i]);
    }
    subst_.unscopedWrite().llvmTypes = std::move(savedSubst);
    subst_.unscopedWrite().semaTypes = std::move(savedSema);
    return tys;
}


// fix #2896 (§14.1 "Generic declarations" / §12 "Inheritance and Dispatch" /
// §22.8 "Field initializers", v0.240). See the declaration comment in
// LlvmBackend_impl.hpp.
//
// The active substitution is composed with whatever `t` inherits from a generic
// ancestor before the comparison (`mergeAncestorGenericSubst`, #2889) for the
// same reason `emitBaseDisposeChain` does it: without that, a generic derived
// class over a generic base measures the SAME erased placeholder on both sides
// for the inherited slots and the test wrongly concludes "identical".
bool Emitter::instanceLayoutDiffersFromErasedTemplate(const sema::TypeSymbol* t) {
    if (!t || t->genericParams.empty() || subst_.llvmTypes().empty()) return false;
    auto savedSubst = subst_.llvmTypes();
    auto savedSema = subst_.semaTypes();
    mergeAncestorGenericSubst(t);
    std::vector<llvm::Type*> specLayout = instanceStorageTypes(t);
    subst_.unscopedWrite().llvmTypes.clear();
    subst_.unscopedWrite().semaTypes.clear();
    std::vector<llvm::Type*> tmplLayout = instanceStorageTypes(t);
    subst_.unscopedWrite().llvmTypes = std::move(savedSubst);
    subst_.unscopedWrite().semaTypes = std::move(savedSema);
    return tmplLayout != specLayout;
}


// fix #4933 (§11.2 "Interface declaration" / §14.1 "Generic declarations" /
// §12.1, v0.307). See the declaration comment in LlvmBackend_impl.hpp.
//
// The repro is `class E: B<string>` with `B<T>: I<T>` and `B.Get(): T`. §14.1
// makes the base clause an instantiation site of `B<string>`, and §11.2 says
// `B<string>.Get` implements `I<string>.Get` "under the interface's
// substitution" — so the itable slot `E` publishes for `I` must run the body
// at T = string. declareVtables Pass D has no substitution active and fills the
// slot with the erased `bz$<B>$Get` (T lowered as the i32 placeholder, #2896),
// and the per-instantiation repair in `specializedVtableFor` is reached only
// under an active substitution, i.e. never for the non-generic `E`. A direct
// `e.Get()` / `B<string>` call already specializes through
// computeAncestorGenericSubst (#585/#902); only the interface face was left on
// the template, which read the string handle back as an i32 and printed "".
//
// For each itable of a NON-GENERIC local class, each METHOD / PROPERTY /
// INDEXER slot whose implementation is declared on a GENERIC ancestor is
// re-lowered under that ancestor's substitution (derived from the base-clause
// chain by computeAncestorGenericSubst), using the same builders
// `specializedVtableFor` uses for a generic class. Only a slot still holding
// the erased template is replaced, so a #1139 nullable-widening thunk or an
// override declared on a non-generic class is never touched.
//
// WHICH SLOTS — fix #4950 (§22.12 "Each distinct instantiation has its own
// static state", §14.1, §2.8.3 rule 4, v0.307): EVERY such slot, with no
// "signature or instance layout differs" prefilter. #4933 re-lowered a slot
// only when `T` moved the signature or the layout, on the premise that the
// erased body is otherwise exact. It is not: `T` can reach the body without
// touching either, and the one measured case is a §22.12 per-instantiation
// static. `B<T>.Bump()` doing `B<T>._c := B<T>._c + 1` compiles, erased, to
// the placeholder-level cell `bz$M.B$_c`, which belongs to no instantiation;
// only a body lowered under `{T -> string}` reaches `bz$M.B$string$_c`
// (staticFieldGlobal's per-instantiation redirect). So `E: B<string>` bumped
// through `I<string>` wrote the wrong cell. Worse, the erased body's own
// ensureinit ran the template sfinit, which also re-zeroes the instantiation
// cells a direct `e.Bump()` had already advanced, so the issue printed
// `1, 1, 0, 0` for `1, 2, 2, 0`. The `int` twin is wrong the same way:
// `bz$M.B$_c` is not `bz$M.B$int$_c` even though every LLVM type agrees, so
// a type-valued predicate cannot see it. Nothing short of inspecting the body
// can prove the erased body exact, and a per-(class, slot) specialization is
// cheap and already shared with the call-site specialization through
// buildSpecializedMethodFn's cache.
//
// Runs after every ordinary method body is emitted: a specialization is a full
// body emission, and #2759 records why no body may be lowered before Pass D has
// created every vtable global. Rewriting the initializer in place keeps every
// reference to the itab global (itmap entries, the imported mirror) valid.
void Emitter::patchConcreteDerivedGenericBaseItables() {
    // Deterministic order (#3020): itables_ is keyed by pointers.
    std::vector<std::pair<std::pair<const sema::TypeSymbol*,
                                    const sema::TypeSymbol*>,
                          llvm::GlobalVariable*>>
        work;
    for (const auto& [key, gv] : itables_) {
        const sema::TypeSymbol* ts = key.first;
        if (!ts || !gv || !ts->genericParams.empty()) continue;
        if (ts->kind != ast::TypeDeclKind::Class || ctx_.isImported(ts))
            continue;
        if (!gv->hasInitializer()) continue;
        work.push_back({key, gv});
    }
    std::sort(work.begin(), work.end(), [](const auto& a, const auto& b) {
        return a.second->getName() < b.second->getName();
    });

    auto savedSubst = subst_.llvmTypes();
    auto savedSema = subst_.semaTypes();
    // fix #6377: the instantiation of the generic ancestor `anc` that `ts`'s
    // own base clauses name is `baseInstantiation`'s — the SAME reading the
    // class-VTABLE twin below, the constructors and the static cells take, so
    // no two of them can drift on what "the substitution `ts` supplies to
    // `anc`" means. FALSE (substitution untouched) is the refusal: a
    // non-generic `anc`, or a chain that does not settle every argument.
    auto installAncestorSubst = [&](const sema::TypeSymbol* ts,
                                    const sema::TypeSymbol* anc) {
        std::optional<TypeSubstitution::Bindings> inst =
            baseInstantiation(ts, anc);
        if (!inst) return false;
        subst_.unscopedWrite() = std::move(*inst);
        return true;
    };
    auto restore = [&]() {
        subst_.unscopedWrite().llvmTypes = savedSubst;
        subst_.unscopedWrite().semaTypes = savedSema;
    };

    for (const auto& [key, gv] : work) {
        const sema::TypeSymbol* ts = key.first;
        const sema::TypeSymbol* iface = key.second;
        auto* init = llvm::cast<llvm::ConstantArray>(gv->getInitializer());
        unsigned numSlots = init->getType()->getNumElements();
        std::vector<llvm::Constant*> elems;
        elems.reserve(numSlots);
        for (unsigned i = 0; i < numSlots; ++i)
            elems.push_back(init->getAggregateElement(i));
        bool changed = false;

        // METHOD slots: I's non-static methods in declaration order — the same
        // enumeration Pass D fills (and every dispatch site indexes) with.
        unsigned mi = 0;
        for (sema::Symbol* m : iface->members) {
            auto* im = dynamic_cast<sema::MethodSymbol*>(m);
            if (!im || symbol_queries::isStaticMethod(im)) continue;
            unsigned slot = mi++;
            if (slot >= numSlots) break;
            sema::MethodSymbol* impl = witnesses_->findInterfaceImpl(ts, im);
            if (!impl || !impl->parent) continue;
            auto mit = methodFns_.find(impl);
            if (mit == methodFns_.end() ||
                elems[slot] != llvm::cast<llvm::Constant>(mit->second))
                continue;  // not the erased template (thunk, null, …)
            if (!installAncestorSubst(ts, impl->parent)) continue;
            llvm::Function* specFn = nullptr;
            llvm::FunctionType* concFnTy = methodFnType(impl);
            CallableInfo ci;
            // fix #4950 (§22.12 / §14.1, v0.307): no signature / layout
            // prefilter. See the "WHICH SLOTS" note above.
            if (concFnTy && callableInfo(impl, ci)) {
                std::vector<llvm::Type*> paramTys(concFnTy->param_begin(),
                                                  concFnTy->param_end());
                specFn = buildSpecializedMethodFn(impl, ci, paramTys);
            }
            restore();
            if (specFn) {
                elems[slot] = llvm::cast<llvm::Constant>(specFn);
                changed = true;
            }
        }

        // PROPERTY / INDEXER slots, at the indices Pass D and every dispatch
        // site agree on (ifacePropertyGetIndex_ / ifacePropertySetIndex_).
        for (sema::Symbol* m : iface->members) {
            auto* ip = dynamic_cast<sema::PropertySymbol*>(m);
            if (!ip) continue;
            const sema::PropertySymbol* pimpl =
                ip->isIndexer ? classIndexerImplementing(ts, ip)
                              : classPropertyByName(ts, ip->name);
            if (!pimpl || !pimpl->parent) continue;
            // No AST read here (the #3152 imported-symbol seam): an accessor
            // declared on an IMPORTED generic base must be patched too, and
            // the only guards are templateAccessorFn / buildSpecializedAccessorFn
            // answering null or the template itself. fix #4950: like the
            // METHOD slots, no signature / layout / "argument erases to i32"
            // prefilter — see the "WHICH SLOTS" note above.
            if (!installAncestorSubst(ts, pimpl->parent)) continue;
            auto patchSlot = [&](bool isSet, unsigned si) {
                if (si >= numSlots) return;
                llvm::Function* canon = templateAccessorFn(pimpl, isSet);
                if (!canon) return;
                // fix #4952 (§4.6/§28.3/§28.9, v0.307): the generic-instantiation
                // twin of the itable/vtable getter-fill fix a few hundred lines
                // up in LlvmBackend_Setup.cpp — the slot Pass D actually
                // installed for the TEMPLATE (tag 0) may itself be the
                // ownership-normalizing thunk over `canon`, not `canon`
                // directly, when `canon` is a non-nullable `string` getter.
                // Reconstruct that exact value here (rather than comparing
                // against the raw `canon`) so the "still template-installed"
                // guard below does not spuriously mismatch and skip every
                // later, genuinely-needed layout/method specialization for
                // this slot. Getter-only (indexers excluded by the thunk's
                // own `impl->isIndexer` guard).
                llvm::Function* installedCanon =
                    (!isSet && !pimpl->isIndexer)
                        ? ensureVirtualStringGetterOwnershipThunk(pimpl, canon,
                                         /*allowNullableResult=*/true)  // fix #5320
                        : canon;
                if (elems[si] != llvm::cast<llvm::Constant>(installedCanon))
                    return;
                llvm::Function* specFn =
                    buildSpecializedAccessorFn(ts, pimpl, isSet);
                if (!specFn) return;
                if (!isSet && !pimpl->isIndexer)
                    specFn = ensureVirtualStringGetterOwnershipThunk(pimpl, specFn,
                                       /*allowNullableResult=*/true);  // fix #5320
                if (specFn == installedCanon) return;
                elems[si] = llvm::cast<llvm::Constant>(specFn);
                changed = true;
            };
            if (auto git = ifacePropertyGetIndex_.find(ip);
                git != ifacePropertyGetIndex_.end())
                patchSlot(/*isSet=*/false, git->second);
            if (auto sit = ifacePropertySetIndex_.find(ip);
                sit != ifacePropertySetIndex_.end())
                patchSlot(/*isSet=*/true, sit->second);
            restore();
        }

        if (changed)
            gv->setInitializer(llvm::ConstantArray::get(init->getType(), elems));
    }

    // §14.1: the same for a built-in interface that the class lists through a
    // generic base and whose member it answers itself (BuiltinFaceDispatch.hpp).
    std::vector<const sema::TypeSymbol*> faceClasses;
    for (const auto& [ts, gv] : vtables_)
        if (ts && gv && gv->hasInitializer() && ts->genericParams.empty() &&
            ts->kind == ast::TypeDeclKind::Class && !ctx_.isImported(ts) &&
            builtin_face::listsAny(ts))
            faceClasses.push_back(ts);
    std::sort(faceClasses.begin(), faceClasses.end(),
              [&](const sema::TypeSymbol* a, const sema::TypeSymbol* b) {
                  return vtables_[a]->getName() < vtables_[b]->getName();
              });
    for (const sema::TypeSymbol* ts : faceClasses)
        builtin_face::patchItables(
            *module_, ctx_, ts,
            [&](sema::MethodSymbol* m) -> llvm::Constant* {
                if (!installAncestorSubst(ts, m->parent)) return nullptr;
                llvm::FunctionType* fty = methodFnType(m);
                CallableInfo ci;
                llvm::Function* spec = nullptr;
                if (fty && callableInfo(m, ci))
                    spec = buildSpecializedMethodFn(
                        m, ci, {fty->param_begin(), fty->param_end()});
                restore();
                return spec;
            });
}


// fix #6377 (§14.1 / §12.1 / §23.4 / §2.8.3 rule 4, v0.338). See the
// declaration comment in LlvmBackend_impl.hpp.
//
// WHAT §14.1, §12.1, §23.4 AND §2.8.3 rule 4 SAY. §14.1 makes `E1`'s base
// clause `B<Array<int>>` an INSTANTIATION of `B<T>` with `Array<int>` bound for
// `T`, and §2.8.3 rule 4 gives that instantiation its own runtime identity;
// §12.1 makes `B`'s `virtual property [i: int]: T` the member `E1` inherits;
// §23.4 says an indexer participates in `virtual`/`override` like a method. So
// the accessor `E1` dispatches is `B`'s, running at T = Array<int>.
//
// THE DEFECT — a SILENT WRONG ANSWER, the top defect class in this repository.
// MEASURED on this fix's parent (staging 27f35b9b) on the issue's own repro,
// with BEZEL_DUMP_IR=1:
//
//   %class.B          = type { ptr, i8, i32 }
//   %"class.B$spec0"  = type { ptr, i8, ptr }
//   @"vt$M.B"  = internal constant [7 x ptr] [..., ptr @"bz$indexer$get"]
//   @"vt$M.E1" =             constant [7 x ptr] [..., ptr @"bz$indexer$get"]
//   @"vt$M.E2" =             constant [7 x ptr] [..., ptr @"bz$indexer$get"]
//   define internal i32 @"bz$indexer$get"(ptr %0, i32 %1) {
//     %3 = getelementptr inbounds nuw %class.B, ptr %0, i32 0, i32 2
//     %4 = load i32, ptr %3, align 4
//     ret i32 %4
//   }
//   ... %15 = call ptr %idxget(ptr %12, i32 0)
//
// ONE i32-returning accessor, GEPing the ERASED `%class.B`, in THREE vtables,
// and called through `%idxget` as if it returned a POINTER. The objects are
// `%"class.E1$spec0"` / `%"class.E2$spec0"`, whose field 2 is a `ptr` at byte
// 16; the accessor reads an `i32` at byte 12 — the PADDING between the `i8`
// disposed flag and the `ptr`. `lowerNew` callocs the object, so the padding is
// deterministically ZERO: the program compiles, links, runs and exits 0,
// printing 0 where 3 and 9 are expected. No diagnostic, no IR-verifier abort
// (the mistyped call is INDIRECT — through a vtable slot LLVM loaded as `ptr` —
// so the verifier never sees a signature to reject), no sanitizer report.
//
// WHY NOBODY REPAIRED IT. `specializedVtableFor` is the per-instantiation
// vtable repair, and it is reached only under an active substitution
// (`if (!shared || subst_.llvmTypes().empty()) return shared;`). At `new E1()`
// no substitution is active — `E1` declares no type parameter of its own — so
// it returns the SHARED `vt$M.E1` untouched. Instrumented on this parent:
// `specializedVtableFor(E1) subst=0` for every `new E1()` site. #4933 fixed
// exactly this for the ITABLE face of the same shape (`patchConcreteDerived
// GenericBaseItables`, whose accessor half is the same `templateAccessorFn` +
// `buildSpecializedAccessorFn` pair), and its repro had no interface-free
// reading path to expose the class-vtable face.
//
// The memo key is NOT the defect, and this is the point a reviewer corrected on
// the issue. `ensureIndexerGetterFn` memoizes on `(ps, accessorSpecTagNow())`,
// and `accessorSpecTagFor` canonicalizes on `(ts, substKey, idKey)` — the CLASS
// is already in the tag, so `E1` and `E2` mint DIFFERENT tags and the two
// specializations get DIFFERENT memo entries. The key is only reached if some
// caller asks under an installed substitution at all, and for a non-generic
// `E1` nobody did.
//
// WHAT IT INSTALLS. For each CLASS vtable of a non-generic local class, each
// PROPERTY / INDEXER accessor slot that still holds the ERASED template
// accessor is re-lowered under the substitution its own base clause induces on
// the declaring ancestor — the same builders `specializedVtableFor` uses for a
// generic class, and the same "only a slot still holding the template is ours
// to replace" guard, so an override declared on a non-generic class is never
// touched.
//
// Runs next to #4933's pass, for the same reason: a specialization is a full
// body emission, and #2759 records why no body may be lowered before Pass D has
// created every vtable global.
//
// THE METHOD AND OBJECT SLOTS (fix #3524, §22.12 / §14.1, v0.376). A virtual
// METHOD slot, and the fixed `ToString` / `Equals` / `GetHashCode` slots
// (§8.3, §8.5), are in the same position when the body they reach is declared
// by a generic ancestor: `class D: G<long>` dispatches `o.ToString()` to the
// erased template body of `G<T>.ToString`, which reads the TEMPLATE's static
// cell, while `D`'s constructors run `G<long>`'s and write the cell of
// `G<long>` (§22.12: "Each distinct instantiation has its own static
// state"). Layout-equal is not body-equal (#4966, #4985): each such slot is
// re-lowered at the instantiation the base clauses name, under the guard the
// accessor slots have (only a slot that still holds the template, and only a
// body whose signature the instantiation does not move).
//
// A METHOD slot is patched whether or not its body reads a static: the call
// site types the slot by the erased signature, so `GetEnumerator` of a class
// over `GSrc<string>` (#10009) has the same need.
void Emitter::patchConcreteDerivedGenericBaseVtables() {
    // Deterministic order (#3020): vtables_ is keyed by pointers.
    std::vector<std::pair<const sema::TypeSymbol*, llvm::GlobalVariable*>>
        work;
    for (const auto& [ts, gv] : vtables_) {
        if (!ts || !gv || !ts->genericParams.empty()) continue;
        if (ts->kind != ast::TypeDeclKind::Class || ctx_.isImported(ts))
            continue;
        if (!gv->hasInitializer()) continue;
        work.push_back({ts, gv});
    }
    std::sort(work.begin(), work.end(), [](const auto& a, const auto& b) {
        return a.second->getName() < b.second->getName();
    });

    for (const auto& [ts, gv] : work) {
        auto* init = llvm::cast<llvm::ConstantArray>(gv->getInitializer());
        unsigned nElems = init->getType()->getNumElements();
        std::vector<llvm::Constant*> elems;
        elems.reserve(nElems);
        for (unsigned i = 0; i < nElems; ++i)
            elems.push_back(init->getAggregateElement(i));
        bool changed = false;

        // The body of `user`, a method that the generic ancestor of `ts`
        // declares, at the instantiation of that ancestor which `ts`'s base
        // clauses name (`baseInstantiation`) — when `erased`, the template
        // body the slot holds, has the signature that instantiation gives
        // the method. A slot's ABI is fixed by its callers, so a signature
        // that moves under the instantiation is refused (null), as
        // `specializedVtableFor` refuses it. Where the erased template's
        // constructor builds that part of the object (an imported ancestor,
        // `builtInstantiation`), the template's body stays.
        auto bodyAtBaseInstantiation =
            [&](sema::MethodSymbol* user,
                llvm::Function* erased) -> llvm::Function* {
            if (!user || !user->parent || !erased ||
                user->parent->genericParams.empty())
                return nullptr;
            const std::optional<TypeSubstitution::Bindings> inst =
                builtInstantiation(ts, user->parent);
            if (!inst) return nullptr;
            TypeSubstitution::Scope instScope(subst_, inst);
            llvm::FunctionType* instTy = methodFnType(user);
            CallableInfo ci;
            if (!instTy || instTy != erased->getFunctionType() ||
                !callableInfo(user, ci))
                return nullptr;
            llvm::Function* body = buildSpecializedMethodFn(
                user, ci, {instTy->param_begin(), instTy->param_end()});
            if (!body || body == erased || body->getFunctionType() != instTy)
                return nullptr;
            return body;
        };

        auto vmIt = vtableMethods_.find(ts);
        const std::size_t nVirtual =
            vmIt == vtableMethods_.end() ? 0 : vmIt->second.size();
        for (std::size_t i = 0; i < nVirtual; ++i) {
            const VSlot& vs = vmIt->second[i];
            unsigned slot = kVirtualMethodsBase + static_cast<unsigned>(i);
            if (slot >= nElems) continue;
            if (vs.method) {
                // A virtual METHOD slot that still holds the erased
                // template body of a generic ancestor's method.
                auto mit = methodFns_.find(vs.method);
                if (mit == methodFns_.end() || !mit->second ||
                    elems[slot] != llvm::cast<llvm::Constant>(mit->second))
                    continue;
                if (llvm::Function* body =
                        bodyAtBaseInstantiation(vs.method, mit->second)) {
                    elems[slot] = llvm::cast<llvm::Constant>(body);
                    changed = true;
                }
                continue;
            }
            if (!vs.prop) continue;
            // Resolve the most-derived implementation exactly as buildVtable
            // does, so this asks about the accessor that IS in the slot.
            sema::PropertySymbol* impl =
                vs.prop->isIndexer
                    ? classIndexerMatching(ts, vs.prop, slotAccessor(vs.isSet))
                    : classPropertyByName(ts, vs.prop->name,
                                          slotAccessor(vs.isSet));
            if (!impl || !impl->parent) continue;
            llvm::Function* canon = templateAccessorFn(impl, vs.isSet);
            if (!canon) continue;
            // fix #4952 (§4.6/§28.3/§28.9, v0.307): the shared vtable's slot may
            // itself hold the ownership-normalizing thunk over `canon` — rebuild
            // that exact value before the "still holds the template" guard, the
            // same reconstruction #4933's itable accessor half makes.
            llvm::Function* installedCanon =
                (!vs.isSet && !impl->isIndexer)
                    ? ensureVirtualStringGetterOwnershipThunk(impl, canon,
                                     /*allowNullableResult=*/true)  // fix #5320
                    : canon;
            if (elems[slot] != llvm::cast<llvm::Constant>(installedCanon))
                continue;
            const std::optional<TypeSubstitution::Bindings> inst =
                baseInstantiation(ts, impl->parent);
            if (!inst) continue;
            llvm::Function* specFn = nullptr;
            {
                TypeSubstitution::Scope instScope(subst_, inst);
                specFn = buildSpecializedAccessorFn(ts, impl, vs.isSet);
            }
            if (!specFn) continue;
            if (!vs.isSet && !impl->isIndexer)
                specFn = ensureVirtualStringGetterOwnershipThunk(impl, specFn,
                                     /*allowNullableResult=*/true);  // fix #5320
            if (specFn == installedCanon) continue;
            elems[slot] = llvm::cast<llvm::Constant>(specFn);
            changed = true;
        }

        // The fixed Object slots (§8.3, §8.5): a slot that still holds the
        // class's thunk over the erased template body of a generic
        // ancestor's `ToString` / `Equals` / `GetHashCode` gets a thunk
        // over the body at the ancestor's instantiation.
        auto objectSlot =
            [&](unsigned slot,
                const std::unordered_map<const sema::TypeSymbol*,
                                         llvm::Function*>& templateThunks,
                sema::MethodSymbol* user) {
                if (slot >= nElems || !user) return;
                auto tit = templateThunks.find(ts);
                if (tit == templateThunks.end() || !tit->second ||
                    elems[slot] != llvm::cast<llvm::Constant>(tit->second))
                    return;
                auto mit = methodFns_.find(user);
                if (mit == methodFns_.end()) return;
                llvm::Function* body =
                    bodyAtBaseInstantiation(user, mit->second);
                if (!body) return;
                const std::string name =
                    type_identity::mangledTypeName(ts) + "$inst";
                llvm::Function* thunk = nullptr;
                if (slot == kToStringSlot) {
                    thunk = llvm::Function::Create(
                        llvm::FunctionType::get(ptrTy(), {ptrTy()},
                                                /*isVarArg=*/false),
                        llvm::Function::InternalLinkage, "bz$tostr$" + name,
                        module_.get());
                    emitClassToStringThunkBody(ts, thunk, body);
                } else if (slot == kEqualsSlot) {
                    thunk = llvm::Function::Create(
                        llvm::FunctionType::get(i1(), {ptrTy(), ptrTy()},
                                                /*isVarArg=*/false),
                        llvm::Function::InternalLinkage, "bz$eq$" + name,
                        module_.get());
                    // The argument test of §8.3 reads the declaring class's
                    // descriptor at its instantiation (#10818).
                    TypeSubstitution::Scope instScope(
                        subst_, baseInstantiation(ts, user->parent));
                    emitClassEqualsThunkBody(thunk, body, user, ts);
                } else {
                    thunk = llvm::Function::Create(
                        llvm::FunctionType::get(i32(), {ptrTy()},
                                                /*isVarArg=*/false),
                        llvm::Function::InternalLinkage, "bz$hash$" + name,
                        module_.get());
                    emitClassHashCodeThunkBody(thunk, body);
                }
                elems[slot] = llvm::cast<llvm::Constant>(thunk);
                changed = true;
            };
        objectSlot(kToStringSlot, classToStringFns_, classSlotToStringImpl(ts));
        objectSlot(kEqualsSlot, classEqualsFns_, classSlotEqualsImpl(ts));
        objectSlot(kGetHashCodeSlot, classHashCodeFns_,
                   classSlotHashCodeImpl(ts));

        if (changed)
            gv->setInitializer(llvm::ConstantArray::get(init->getType(), elems));
    }
}


llvm::StructType* Emitter::classStruct(const sema::TypeSymbol* t) {
    // fix #6870 (§14.2 / §11.8, v0.343): the ERASED layout of a
    // generic class must use the SAME representation of a reference-constrained
    // type parameter as the erased template's body and signature (a `ptr`, not
    // the `int` placeholder) — otherwise the erased body's field read is typed
    // differently from the erased layout's slot (an i32 load where the caller
    // passes a pointer). Scoped to this computation; a specialized layout
    // resolves the name through `subst_` first and is unaffected.
    struct ErasedRefParamsGuard {
        Emitter& e;
        ErasedRefParamsGuard(Emitter& em, const sema::TypeSymbol* ts) : e(em) {
            e.pushErasedRefScopeForType(ts);
        }
        ~ErasedRefParamsGuard() { e.popErasedRefScope(); }
    } erasedRefGuard(*this, t);
    // CG29: a record has no vtable header; route to recordStruct so every
    // classStruct caller (field access, etc.) gets the right layout.
    if (t->kind == ast::TypeDeclKind::Record) return recordStruct(t);
    // fix #4114 (§35.1/§35.8, v0.295): a choice's instance storage is its
    // cases' tagged payloads (choiceStruct's `{i32 tag, case0, case1, …}`),
    // never a class's `{vtable*, disposed-flag, fields…}` shape — a choice
    // has no instance fields at all (§35.1: "Choices cannot have …
    // instance fields, block-form or storage-backed properties"). Route
    // here exactly like Record so that ANY caller reaching classStruct with
    // a Choice TypeSymbol (setupBoxDescriptors's box-vtable Pass C, added
    // for choices by fix #3900, is the one that crashed) gets the real
    // layout instead of building and caching a bogus zero-field class
    // struct. That bogus struct was cached into the SHARED `structs_` map
    // keyed on `t` — the same map choiceStruct() itself reads — so a later
    // choiceStruct(t) call (e.g. boxToStringThunk's default-ToString
    // synthesis via emitChoiceToString) retrieved the poisoned `{ptr, i8}`
    // entry instead of the real tag+payload layout. emitChoiceToString's
    // multi-index `CreateExtractValue(val, {1+ci, pi})` then indexed a
    // second level into the `i8` field (not a struct), which LLVM's
    // (non-assertions) release build resolves to a null-typed extract —
    // SIGSEGV inside llvm::Value::setName on construction, not a bounds
    // check we could catch here.
    if (t->kind == ast::TypeDeclKind::Choice) return choiceStruct(t);

    // fix #2889 (§14.1 "Generic declarations" / §12 "Inheritance and
    // Dispatch" / §22.8 "Field initializers", v0.240) — the ALLOCATION face of
    // the placeholder-layout family (#2840 access, #2860 imported field init,
    // #2873 disposer + local field init, #2882 implicit base ctor). See
    // `ancestorGenericSubstAdditions` for the full rationale.
    //
    // The specialized path below substitutes field types by PARAMETER NAME, and
    // the active substitution binds only `t`'s OWN parameter names. For a
    // GENERIC derived class over a generic base (`class D<U> : B<U>`, or
    // `class D<U> : B<string>`) the inherited storage is declared in terms of
    // `B`'s parameter `T`, which no active binding names — so `storageType` fell
    // to its i32 placeholder and `class.D$specN` was built at the ERASED size.
    // `lowerNew` sizes its calloc from exactly this struct, so `new D<string>()`
    // allocated the T→i32 object while every reader (correct since #2840) GEP'd
    // the T→ptr offsets: a heap-buffer-overflow on every inherited field past
    // the first widened one, on ordinary single-module code (#2889).
    //
    // The non-generic-derived walk further down already composes exactly these
    // bindings, but it is gated on `t->genericParams.empty()` and so never ran
    // for a generic derived class.
    //
    // Bounded re-entry: the merged map is installed and `classStruct(t)` is
    // re-entered ONCE. On the re-entry the same helper proves the same bindings,
    // all of which are now present, so nothing new is added and control falls
    // through to the specialized path.
    if (!subst_.llvmTypes().empty() && !t->genericParams.empty()) {
        std::unordered_map<std::string_view, llvm::Type*> addSubst;
        std::unordered_map<std::string_view, const sema::TypeRef*> addSema;
        if (ancestorGenericSubstAdditions(t, addSubst, addSema)) {
            auto savedSubst = subst_.llvmTypes();
            auto savedSemaTy = subst_.semaTypes();
            for (const auto& [nm, ty] : addSubst)
                subst_.unscopedWrite().llvmTypes[nm] = ty;
            for (const auto& [nm, tr] : addSema)
                subst_.unscopedWrite().semaTypes[nm] = tr;
            llvm::StructType* result = classStruct(t);
            subst_.unscopedWrite().llvmTypes = std::move(savedSubst);
            subst_.unscopedWrite().semaTypes = std::move(savedSemaTy);
            return result;
        }
    }

    // CG-generic: if we have an active substitution, compute the concrete
    // field types first and look them up in the specialization cache.
    if (!subst_.llvmTypes().empty()) {
        // Peek at what field types we'd get with the substitution.
        std::vector<const sema::Symbol*> storage;
        collectInstanceStorage(t, storage);
        std::vector<llvm::Type*> specFieldTys;
        specFieldTys.push_back(ptrTy());            // [0] vtable pointer
        // #595 / §31.4: a class that directly inherits a built-in exception
        // mirrors the FULL 64-byte built-in header (Message@8, Inner@16,
        // CauseChain@24, ParamName@32, SupersededChain@40, Offset@48,
        // Line/Column@56) — see classStruct. The disposed flag moves to [8].
        if (hasBuiltinExceptionBase(t)) {
            specFieldTys.push_back(ptrTy());        // [1] inherited Message
            specFieldTys.push_back(ptrTy());        // [2] InnerException
            specFieldTys.push_back(ptrTy());        // [3] CauseChain
            specFieldTys.push_back(ptrTy());        // [4] ParamName
            specFieldTys.push_back(ptrTy());        // [5] SupersededChain
            // fix #2337 (stdlib §2.15, v0.360): the fault-location slots.
            specFieldTys.push_back(llvm::Type::getInt64Ty(llvm_)); // [6] Offset@48
            specFieldTys.push_back(llvm::Type::getInt64Ty(llvm_)); // [7] Line/Column@56
        }
        specFieldTys.push_back(disposedFlagTy());   // [1 or 8] disposed run-once flag
        // fix #2897 (§14.1 / §12 / §22.8, v0.240): resolve each slot under the
        // substitution of the class that DECLARES it. The flat name-keyed map
        // cannot hold two bindings of one spelling at once, so a base that reuses
        // a derived parameter's name for a DIFFERENT argument
        // (`class Coll<T> : Base<string>`, `Base`'s parameter also `T`) laid the
        // inherited slot out at the DERIVED argument's width while `fieldAddr`'s
        // inherited branch (correct since #2840) GEP'd the base's — an 8-byte
        // store into a 4-byte slot, corrupting the field after it.
        for (llvm::Type* fty : instanceStorageTypes(t))
            specFieldTys.push_back(fty);
        // Cache lookup: specializedStructs_[t][specFieldTys] → existing
        auto& specMap = specializedStructs_[t];
        auto sit = specMap.find(specFieldTys);
        if (sit != specMap.end()) return sit->second;
        // Create new specialized struct.
        std::string specName = std::string("class.") + std::string(t->name)
            + "$spec" + std::to_string(specMap.size());
        auto* specSt = llvm::StructType::create(llvm_, specName);
        specSt->setBody(specFieldTys);
        specMap[specFieldTys] = specSt;
        // Register field indices for this specialization.  Data fields start
        // after the vtable, the optional message-ptr, and the disposed flag.
        unsigned sidx = disposedFlagIndex(t) + 1;
        for (const sema::Symbol* m : storage)
            fieldIndex_[m] = sidx++;
        return specSt;
    }

    // §14 / #617 / #1101-B: a non-generic class `D` that inherits a concrete
    // generic instantiation `Base<string>` — DIRECTLY or through intermediate
    // non-generic links (`Child: Mid: Box<string>`) — has inherited generic-T
    // fields whose LLVM types depend on the ancestor's concrete type args
    // (e.g. `_v: T` must be ptr for T=string, not the i32 placeholder that
    // falls out of an unresolved T). Walk the FULL class base chain, composing
    // each generic ancestor's param→concrete-arg bindings into one substitution
    // (resolving a base's args through the bindings accumulated at lower levels,
    // so `Mid<U>: Box<U>` links compose), then run through the specialised-struct
    // path so storageType uses the right concrete type for every inherited field.
    // This also gives `D` a proper per-layout entry in specializedStructs_ (so
    // repeat calls with empty subst_ find the correct specialization via
    // the specFieldTys cache key, not the unspecialized fallback below).
    // (The prior code only handled a single IMMEDIATE generic base, so a
    // grandchild `Child: Mid: Box<string>` kept the i32 placeholder for the
    // inherited field and read it from the wrong slot — #1101-B.)
    if (t->genericParams.empty()) {
        std::unordered_map<std::string_view, llvm::Type*> tmpSubst;
        std::unordered_map<std::string_view, const sema::TypeRef*> tmpSema;
        // curArgs: the current level's generic-param-name → concrete TypeRef.
        // `t` is non-generic so it starts empty; each base level resolves its
        // own args through it (composition).
        std::unordered_map<std::string_view, const sema::TypeRef*> curArgs;
        for (const sema::TypeSymbol* cur = t; cur;) {
            const sema::TypeSymbol* base = symbol_queries::baseClassOf(cur);
            if (!base) break;
            const sema::TypeRef* baseRef = nullptr;
            for (std::size_t bi = 0; bi < cur->baseTypes.size(); ++bi) {
                if (cur->baseTypes[bi] == base) {
                    baseRef = (bi < cur->baseTypeRefs.size())
                                  ? cur->baseTypeRefs[bi] : nullptr;
                    break;
                }
            }
            std::unordered_map<std::string_view, const sema::TypeRef*> nextArgs;
            if (!base->genericParams.empty()) {
                // fix #2840 (§14.1 / §2.5, v0.240): an IMPORTED generic base has
                // NO ast::TypeDecl — ModuleLoader::reconstructTypeSymbol builds a
                // sema::TypeSymbol from the metadata and never sets `decl` (there
                // is no AST node in the importer) — but it DOES populate
                // `genericParams` positionally from the metadata
                // (`Loader::convertMember`, ModuleLoader.cpp:939 —
                // `convertGenericParams(mm.genericParams, scope)`).
                // Reading the parameter NAMES off
                // `base->decl` therefore made this walk `break` for every
                // cross-module base, dropping `D : Base<string>` to the
                // UNSPECIALIZED (placeholder) layout in which the inherited
                // `v: T` is the i32 fallback rather than ptr — malformed IR on any
                // read of the inherited field, and a silently truncating store on
                // any write. Take the names from the AST decl when present, else
                // from the imported TypeSymbol — the same `td ? td->genericParams
                // : ts->genericParams` fallback already written for the call path
                // (LlvmBackend_Calls2.cpp, §14.1/#783) and the static-access path
                // (§22.12/#684), and the reason `computeAncestorGenericSubst`
                // (which binds T→ptr for exactly this receiver) did not have the
                // gap. Both sequences are positional against
                // `baseRef->genericArgs`, so the arity check below is unchanged.
                // fix #3143: that fallback is now `sema::genericParamNames`,
                // the one shared walk, not this site's own copy of it.
                const std::vector<std::string_view> gpNames =
                    sema::genericParamNames(base);
                if (!baseRef || gpNames.empty() ||
                    gpNames.size() != baseRef->genericArgs.size())
                    break;  // unresolvable — fall through to unspecialized layout
                for (std::size_t gi = 0; gi < gpNames.size(); ++gi) {
                    const sema::TypeRef* arg = baseRef->genericArgs[gi];
                    // Resolve a bare generic-param ref (`T`, no declaration)
                    // through the lower level's bindings; concrete args pass
                    // through unchanged.
                    if (arg && arg->kind == sema::TypeRef::Kind::Named &&
                        !arg->declaration && arg->astNode && arg->astNode->name &&
                        arg->astNode->name->parts.size() == 1) {
                        auto it = curArgs.find(arg->headName());
                        if (it != curArgs.end()) arg = it->second;
                    }
                    std::string_view pname = gpNames[gi];
                    nextArgs[pname] = arg;
                    // Record the layout binding (keep the lowest/most-derived
                    // binding on a param-name collision — it is the concrete one).
                    if (arg && tmpSema.find(pname) == tmpSema.end()) {
                        tmpSubst[pname] = lowerTypeRef(arg);
                        tmpSema[pname] = arg;
                    }
                }
            }
            cur = base;
            curArgs = std::move(nextArgs);
        }
        if (!tmpSubst.empty()) {
            auto savedSubst = subst_.llvmTypes();
            auto savedSemaTy = subst_.semaTypes();
            subst_.unscopedWrite().llvmTypes = std::move(tmpSubst);
            subst_.unscopedWrite().semaTypes = std::move(tmpSema);
            llvm::StructType* result = classStruct(t);  // re-enter via spec path
            subst_.unscopedWrite().llvmTypes = std::move(savedSubst);
            subst_.unscopedWrite().semaTypes = std::move(savedSemaTy);
            return result;
        }
    }

    auto it = structs_.find(t);
    if (it != structs_.end()) return it->second;
    auto* st = llvm::StructType::create(
        llvm_, std::string("class.") + std::string(t->name));
    structs_[t] = st;  // record before filling (supports self-reference)
    std::vector<const sema::Symbol*> storage;
    collectInstanceStorage(t, storage);
    std::vector<llvm::Type*> fieldTys;
    // CG17: slot 0 is the hidden vtable pointer.
    fieldTys.push_back(ptrTy());
    // #595 / §12 / §31.4: a user class that directly inherits a built-in
    // exception (e.g. `class ErrA: Exception`) needs to share the FULL built-in
    // exception object layout so the base-Exception member reads/writes hit the
    // same byte offsets regardless of whether `e` is typed as the user class or
    // as the built-in base. Built-in exceptions are a uniform kExcObjSize
    // (48-byte) block: [0]=vtable, [8]=Message, [16]=InnerException(TIE),
    // [24]=CauseChain, [32]=ParamName, [40]=SupersededChain. Mirror all five
    // data slots BEFORE the disposed flag, giving:
    // [vtable(0), message(1), inner(2), causechain(3), paramname(4),
    //  superseded(5), disposed(6), own_fields…]. disposedFlagIndex() returns 6
    // for such classes so the disposer and disposal checks GEP the right slot.
    // (Before v0.163 only the message slot was mirrored; `base(msg, cause)`
    // then wrote CauseChain@24 into the disposed flag / past the block, and
    // `e.CauseChain` on a user instance read out of bounds — the exception-
    // surface merge-gate heap-overflow finding.)
    //
    // fix #3261 (§31.2 / §31.4, v0.357): the SupersededChain slot is mirrored
    // too, at the same byte offset (40) the built-in block uses, so a supersession
    // record written through a built-in-typed receiver is readable through a
    // user-typed one and vice versa. The disposed flag moves from [5] to [6].
    if (hasBuiltinExceptionBase(t)) {
        fieldTys.push_back(ptrTy());          // [1] inherited Message @8
        fieldTys.push_back(ptrTy());          // [2] InnerException @16 (unused)
        fieldTys.push_back(ptrTy());          // [3] CauseChain @24
        fieldTys.push_back(ptrTy());          // [4] ParamName @32
        fieldTys.push_back(ptrTy());          // [5] SupersededChain @40
        // fix #2337 (stdlib §2.15 Errors, v0.360): the SerializationException
        // fault-location slots — Offset+1 @48 (0 = null) and Line @56 /
        // Column @60 (each 0 = null). Mirrored for every built-in-exception
        // subclass (not only SerializationException's) so the header stays
        // ONE layout; the disposed flag moves from [6] to [8].
        //
        // fix #10389 (§28.2 / §31.4, v0.361): slot [8] — the disposed flag —
        // is at BYTE 64, which is where the uniform built-in exception block
        // keeps its own flag (kExcDisposedOffset; the block grew 64 → 72
        // bytes to hold it). The two layouts therefore agree on the flag's
        // byte, and ONE guard reads it for a built-in exception and for a user
        // subclass reached through a built-in-typed receiver alike.
        fieldTys.push_back(llvm::Type::getInt64Ty(llvm_)); // [6] Offset @48
        fieldTys.push_back(llvm::Type::getInt64Ty(llvm_)); // [7] Line/Column @56
    }
    // §28.2 / §28.6: the per-object i8 "disposed" run-once flag.  It sits at a
    // fixed index in every class (1 normally, 2 for builtin-exception-derived
    // classes — see disposedFlagIndex), calloc-zeroed to 0 = not-disposed.
    fieldTys.push_back(disposedFlagTy());
    unsigned idx = disposedFlagIndex(t) + 1;
    for (const sema::Symbol* m : storage) {
        fieldTys.push_back(storageType(m));
        fieldIndex_[m] = idx++;
    }
    st->setBody(fieldTys);
    return st;
}


// §28.2 / §28.6: the LLVM type of the per-object "disposed" run-once flag — a
// single byte right after the vtable pointer in every class struct. calloc
// zeroes it (0 = not yet disposed); the generated Dispose sets it to 1 on first
// disposal.
llvm::Type* Emitter::disposedFlagTy() { return llvm::Type::getInt8Ty(llvm_); }


// §28.2 / §28.6 / #595: the struct index of a class's disposed flag.
//
// For ordinary classes: slot 1 (right after the vtable pointer, before all data
// fields).  Uniform across the hierarchy and generic specializations, so the
// shared generated Dispose accesses it correctly.
//
// For user classes that directly inherit a built-in exception type (§12 /
// §31.4): slot 6 — slots 1..5 are occupied by the inherited Message /
// InnerException / CauseChain / ParamName / SupersededChain pointers that
// mirror the built-in exception's uniform 48-byte layout (byte offsets
// 8/16/24/32/40). Keeping the full header ensures every base-Exception member
// read/write hits the same byte offset whether the object is typed as the user
// class or as the built-in Exception base type.
//
// fix #3261 (§31.2 / §31.4, v0.357): the SupersededChain slot was added, so
// the flag moves from slot 5 to slot 6.
//
// fix #2337 (stdlib §2.15, v0.360): the Offset / Line+Column slots (6, 7) were
// added, so the flag moves from slot 6 to slot 8.
unsigned Emitter::disposedFlagIndex(const sema::TypeSymbol* t) {
    if (t && hasBuiltinExceptionBase(t)) return 8u;
    return 1u;
}


// fix: give a record with NO fields a non-empty LLVM struct body (§28.9, v0.313).
// A zero-field record still has identity and is still a first-class value type,
// but `setBody({})` yields `type {}` — zero bytes, zero alignment. Every
// `alloca` of such a record is then a zero-byte stack object, and every
// `ptrtoint (gep <record>, null, 1)` — the byte size used for the closure
// capture cell in `boxLocalSlot` — is 0, so the cell is `calloc(1, 0)`. Neither
// has an addressable byte, and the capture's store into the cell is then out of
// bounds; under `bezelc --sanitize=address` the zero-byte store is reported
// (`AddressSanitizer:DEADLYSIGNAL`). A single unnamed `i8` padding field gives
// the record a 1-byte footprint and makes `ptrtoint (gep ..., null, 1)` 1,
// fixing all three capture-cell sites by construction.
//
// The padding is appended AFTER the real fields, so `fieldIndex_` (assigned over
// `storage` above, before this call) is unaffected — a zero-field record has no
// field GEPs to misalign in the first place. Records that declare any field keep
// their exact previous layout.
static std::vector<llvm::Type*>
withRecordFootprint(llvm::LLVMContext& ctx,
                    const std::vector<llvm::Type*>& fieldTys) {
    if (!fieldTys.empty()) return fieldTys;
    return {llvm::Type::getInt8Ty(ctx)};
}

llvm::StructType* Emitter::recordStruct(const sema::TypeSymbol* t) {
    // fix #6870 (§14.2 / §11.8, v0.343): the ERASED layout of a
    // generic record must use the same representation of a
    // reference-constrained type parameter as the erased template's body and
    // signature (a `ptr`, not the `int` placeholder) — the classStruct twin.
    struct ErasedRefParamsGuard {
        Emitter& e;
        ErasedRefParamsGuard(Emitter& em, const sema::TypeSymbol* ts) : e(em) {
            e.pushErasedRefScopeForType(ts);
        }
        ~ErasedRefParamsGuard() { e.popErasedRefScope(); }
    } erasedRefGuard(*this, t);
    // §9.1 / §9.2: storage = non-static FieldSymbols (positional + body
    // fields) and body auto-properties (PropertySymbol), in declaration order.
    std::vector<const sema::Symbol*> storage;
    collectRecordStorage(t, storage);

    // CG-generic (issue #460): a generic RECORD must specialize its T-typed
    // field layout per instantiation, exactly as classStruct does — otherwise a
    // `record Box<T>(value: T)` instantiated as `Box<string>` lays `value` out
    // as the unspecialized i32 generic placeholder while field access GEPs a
    // `%bz.string` against an i32 base (malformed IR). When a substitution is
    // active, compute the concrete field types under it and cache a SEPARATE
    // specialized struct per distinct field-type vector (specializedStructs_),
    // so Box<int> (i32 field) and Box<string> (ptr field) get distinct LLVM
    // struct types and each access GEPs against the matching layout. Records
    // carry no vtable/disposed-flag header (§9 — a record is a value type;
    // §9.7 — no disposer unless borrow-bearing), so fields start at index 0,
    // unlike classStruct which reserves indices 0/1 for the vtable + flag.
    //
    // #847: only a record that is ITSELF generic can have a substitution-
    // dependent layout. A non-generic record (e.g. `record Point(X:int,Y:int)`)
    // used as a generic type ARGUMENT (`Identity<Point>`, `Box<Point>`) has a
    // fixed `[i32,i32]` layout regardless of the active substitution — minting a
    // distinct `%record.Point$spec0` here makes it differ from the canonical
    // `%record.Point` that the call-site argument/field already uses, so a
    // `return v` (param passthrough) or by-value field read fails IR
    // verification (`%record.Point` vs `%record.Point$spec0`). Mirror the
    // `t->genericParams.empty()` gate that classStruct uses for the same reason.
    if (!subst_.llvmTypes().empty() && !t->genericParams.empty()) {
        std::vector<llvm::Type*> specFieldTys;
        specFieldTys.reserve(storage.size());
        for (const sema::Symbol* m : storage)
            specFieldTys.push_back(storageType(m));
        auto& specMap = specializedStructs_[t];
        auto sit = specMap.find(specFieldTys);
        if (sit != specMap.end()) {
            // Re-register field indices for this specialization so a subsequent
            // field access under the same subst GEPs the correct slot.
            unsigned sidx = 0;
            for (const sema::Symbol* m : storage) fieldIndex_[m] = sidx++;
            return sit->second;
        }
        std::string specName = std::string("record.") + std::string(t->name)
            + "$spec" + std::to_string(specMap.size());
        auto* specSt = llvm::StructType::create(llvm_, specName);
        specSt->setBody(withRecordFootprint(llvm_, specFieldTys));
        specMap[specFieldTys] = specSt;
        unsigned sidx = 0;
        for (const sema::Symbol* m : storage) fieldIndex_[m] = sidx++;
        return specSt;
    }

    auto it = structs_.find(t);
    if (it != structs_.end()) return it->second;
    auto* st = llvm::StructType::create(
        llvm_, std::string("record.") + std::string(t->name));
    structs_[t] = st;  // before filling, to support self-reference
    std::vector<llvm::Type*> fieldTys;
    unsigned idx = 0;
    for (const sema::Symbol* m : storage) {
        fieldTys.push_back(storageType(m));
        fieldIndex_[m] = idx++;
    }
    st->setBody(withRecordFootprint(llvm_, fieldTys));
    return st;
}


// §35 (v0.200, #2045): choice cases in declaration order. The case's index
// in this vector is its runtime tag value (stored at field 0 of the choice
// struct, read by the match-side tag comparison). The `ChoiceCaseSymbol`s
// live alongside other members of the choice TypeSymbol (§35.1, collected
// in SymbolCollection.cpp). Defined here (next to choiceStruct) since the
// layout and the case-index contract are inseparable.
// fix #3144 (review nit N2): FORWARDS to `sema::choiceCasesOf`. This was a
// character-for-character copy of that walk, and the two agreeing IS the
// tag-value contract — case index i is the runtime tag, so a divergence would
// not be a slow path, it would be sema and codegen disagreeing about what a
// tag means. `sema/Symbol.hpp` even documented the duplication ("the identical
// walk on the codegen side") rather than removing it.
//
// That is this programme's own headline defect (#3152): one question answered
// in two places, drifting silently. Keeping the member function is deliberate —
// ~20 call sites read better unqualified, and a forwarder cannot drift.
std::vector<const sema::ChoiceCaseSymbol*> Emitter::choiceCasesOf(
        const sema::TypeSymbol* choiceTy) {
    return sema::choiceCasesOf(choiceTy);
}

const sema::ChoiceCaseSymbol* Emitter::choiceCaseByName(
        const sema::TypeSymbol* choiceTy, std::string_view name,
        std::size_t* tagOut) {
    auto cases = choiceCasesOf(choiceTy);
    for (std::size_t i = 0; i < cases.size(); ++i) {
        if (cases[i]->name == name) {
            if (tagOut) *tagOut = i;
            return cases[i];
        }
    }
    return nullptr;
}

// §35: a case's payload struct type — `{ type0, type1, ... }` for the
// case's payload fields (lowered via lowerType on each Param's AST type),
// or `{ i8 }` for a payload-free case. Every case occupies exactly one
// field in the choice struct so the active-case slot index is uniform
// (1 + caseIndex); a payload-free case still needs a slot for layout
// uniformity, so it gets the i8 placeholder. NB: this does NOT include
// the tag — the tag is added by choiceStruct at field 0.
//
// fix #11546 (§35.1 / §4.7, v0.377): a payload field of the UNIT type
// takes the §4.7 one-byte placeholder, exactly as a record's unit-typed
// component does. §35.1 admits a payload field of ANY type — "each
// `Identifier ":" Type`" — and §4.7 makes `()` a type with exactly one
// value, so `Nothing(p: ())` is a legal case. `lowerType` answers LLVM
// `void` for it (`lowerTypeRef`'s `Kind::Unit` arm), and `void` is not a
// legal struct-member type: `llvm::StructType::get` on a `void` element
// reaches a `DataLayout` `llvm_unreachable`, which in this LLVM build is
// a hardware trap — `bezelc` died of SIGILL with NO diagnostic, on a
// program §35.1 admits (measured: exit 132, `choice Q { Nothing(p: ()),
// Some(v: int) }`). The substitution is `unitStorageTy`'s — the ONE
// spelling of "the STORAGE form of a lowered type" — so the unit payload
// and the payload-free case share the same inert slot and the record /
// field / auto-property / inline-array sites that already ask for it
// cannot drift from this one. §4.7's "exactly one value" is what makes
// the byte faithful: no byte pattern distinguishes one `()` from another,
// and the payload is never read.
llvm::StructType* Emitter::choiceCasePayloadStruct(
        const sema::TypeSymbol* /*choiceTy*/,
        const sema::ChoiceCaseSymbol* cc) {
    if (!cc || !cc->caseDecl || cc->caseDecl->payload.empty()) {
        return llvm::StructType::get(llvm_, {i8()}, /*isPacked=*/false);
    }
    std::vector<llvm::Type*> fieldTys;
    for (const ast::Param& pf : cc->caseDecl->payload) {
        if (!pf.type) {
            fieldTys.push_back(i32());  // defensive — unresolved → i32
            continue;
        }
        fieldTys.push_back(unitStorageTy(lowerType(pf.type.get())));
    }
    return llvm::StructType::get(llvm_, fieldTys, /*isPacked=*/false);
}

llvm::StructType* Emitter::choiceStruct(const sema::TypeSymbol* t) {
    // §35.13 / §14.1 (#2047): a GENERIC choice specializes its payload layout
    // per instantiation, exactly as recordStruct does (#460) — `Result<int,
    // string>` lays Error's payload as {ptr} (string), `Result<int, int>` as
    // {i32}. Without this the single `structs_` cache freezes the FIRST call's
    // layout (the i32 placeholder when the local is allocated in a non-generic
    // body), so a later store/load/dispose at the real instantiation reads the
    // wrong field type — an ICmp/GEP type mismatch. Under an active substitution
    // (installed by lowerTypeRef's concrete-choice branch or an inlined generic
    // body), build the concrete payload structs and cache a distinct specialized
    // struct per field-type vector. A non-generic choice keeps the single cache.
    if (!subst_.llvmTypes().empty() && !t->genericParams.empty()) {
        std::vector<llvm::Type*> specFieldTys;
        specFieldTys.push_back(i32());  // tag
        for (const sema::ChoiceCaseSymbol* cc : choiceCasesOf(t))
            specFieldTys.push_back(choiceCasePayloadStruct(t, cc));
        auto& specMap = specializedStructs_[t];
        auto sit = specMap.find(specFieldTys);
        if (sit != specMap.end()) return sit->second;
        std::string specName = std::string("choice.") + std::string(t->name)
            + "$spec" + std::to_string(specMap.size());
        auto* specSt = llvm::StructType::create(llvm_, specName);
        specSt->setBody(specFieldTys);
        specMap[specFieldTys] = specSt;
        return specSt;
    }

    auto it = structs_.find(t);
    if (it != structs_.end()) return it->second;
    auto* st = llvm::StructType::create(
        llvm_, std::string("choice.") + std::string(t->name));
    structs_[t] = st;  // before filling, to support self-reference

    // §35: `{ i32 tag, case0_payload, case1_payload, ... }`. Each case's
    // payload occupies field index `1 + caseIndex`. The tag (field 0) is
    // the case's declaration-order index.
    std::vector<llvm::Type*> fieldTys;
    fieldTys.push_back(i32());  // tag — §35.13 implementation-defined width
    auto cases = choiceCasesOf(t);
    for (const sema::ChoiceCaseSymbol* cc : cases) {
        fieldTys.push_back(choiceCasePayloadStruct(t, cc));
    }
    st->setBody(fieldTys);
    return st;
}


// fix-forward #8127 (§8.5 / §18.5, v0.355) — see the declaration. THE one
// recovery of "whose body is `this` in". `thisReceiverTypeRef` (the receiver's
// static type: the §18.5 hole, `this.ToString()`) and
// `currentReceiverRecordType` (the CG29 value load of a record / choice
// receiver) are both thin filters over this answer, so the two can never
// disagree about one receiver — the defect class the first two fixes of
// #8127 kept re-creating (a hole typed as the owner while the value stayed an
// unloaded pointer, or typed as the caller while the load was the owner's).
//
// Step 0 is the frame a body opened OUT of its own type's emission context
// pushes (`thisReceiverFrames_`): an inlined getter / setter / constructor /
// expression-bodied generic method, a lazily emitted block accessor, a field
// initializer. Every lookup below describes the CALLER there. Steps 1–9 are
// the owner's own emission context, in the order the typing has used since
// c5aae377, and they answer only when there is no frame for `currentFn_`.
//
// `genericLayoutLive` answers "can the owner's specialized struct be computed
// here" — the question the record / choice LOAD must ask, because
// `recordStruct` / `choiceStruct` read the active substitution. A frame and a
// lambda are bodies lowered outside the owner's own context, so a generic
// owner's substitution has to be CHECKED (`bindsParametersOf`); every other
// step IS the owner's own context (its erased template or its specialization
// — whichever one, the layout in force is the one its `this` points at), so
// the answer is unconditionally live, as the pre-frame recovery always
// assumed. The lambda rule generalises #6320's "non-generic only": a generic
// enclosing type now answers when its substitution is in fact live (a lambda
// emitted inline inside a specialization), and declines otherwise.
Emitter::ThisReceiverOwner Emitter::thisReceiverOwner() const {
    ThisReceiverOwner o;
    // fix #10433 (§12 / §14.1, v0.361): the class of the METHOD whose body is
    // being lowered — the RECEIVER's class for a `this`-rooted access. It is
    // computed BEFORE the frame check below, because the frame that an INLINED
    // getter pushes names the PROPERTY's declaring class (the body's own
    // owner), which is NOT the receiver's class: the object the getter reads
    // is an instance of the class that DECLARES the method whose body the
    // getter was inlined into, and THAT class's base clause names the
    // ancestor's instantiation (§14.1). An INLINED / SPECIALIZED generic
    // method's body is lowered into the CALLER's function, so the
    // `currentFn_` reverse-lookup names the CALLER's class and cannot see
    // this one.
    o.methodClass = (currentSpecMethodSymbol_ && currentSpecMethodSymbol_->parent)
                        ? currentSpecMethodSymbol_->parent : nullptr;
    // 0. a frame pushed for a body lowered into / out of another context.
    //    A frame whose owner is unknown (`type` and `direct` both null — an
    //    extension property has no parent TypeSymbol) answers UNKNOWN rather
    //    than falling through to the caller's state.
    if (!thisReceiverFrames_.empty() &&
        thisReceiverFrames_.back().fn == currentFn_) {
        const ThisReceiverFrame& f = thisReceiverFrames_.back();
        o.type = f.type;
        o.direct = f.direct;
        o.bodyClass = f.type;
        o.genericLayoutLive = f.type && subst_.bindsParametersOf(f.type);
        return o;
    }
    if (currentFn_) {
        // 1. an ordinary method body (and an extension method body: the
        //    extension has no parent TypeSymbol, so its TARGET type is the
        //    receiver's type — #1237's rule, mirrored from indexReceiverDecl).
        for (const auto& [ms, fn] : methodFns_) {
            if (fn != currentFn_) continue;
            if (ms->parent) { o.type = ms->parent; break; }
            if (isExtensionMethod(ms) && ms->extensionDecl &&
                ms->extensionDecl->targetType) {
                const sema::TypeRef* t =
                    ctx_.resolvedType(*ms->extensionDecl->targetType);
                if (t) { o.direct = t; break; }
            }
        }
        // #9203: an owning face is a second body of its method.
        if (!o.type && !o.direct)
            if (auto* m = owningReturns_->methodOf(currentFn_)) o.type = m->parent;
        // 2. a CONSTRUCTOR body (ctors have no MethodSymbol and are never
        //    registered in methodFns_ — #4056's recorded reason).
        if (!o.type && !o.direct) {
            for (const auto& [cs, fn] : ctorFns_)
                if (fn == currentFn_ && cs->parent) { o.type = cs->parent; break; }
            // ... and a constructor of a generic instantiation (§14.1).
            if (!o.type)
                for (const InstCtorEntry& e : instCtorEntries_)
                    if (e.fn == currentFn_ && !(e.cs && e.cs->isStatic)) {
                        o.type = e.type;
                        break;
                    }
        }
        // 3. a PROPERTY accessor body (an accessor function is not in
        //    methodFns_ — it has its own memo, propAccessorFns_).
        if (!o.type && !o.direct) {
            for (const auto& [key, fn] : propAccessorFns_)
                if (fn == currentFn_ && std::get<0>(key) &&
                    std::get<0>(key)->parent) {
                    o.type = std::get<0>(key)->parent;
                    break;
                }
        }
        // 4. an INDEXER accessor body (the same shape as the property
        //    accessor, with its own memo).
        if (!o.type && !o.direct) {
            for (const auto& [key, fn] : indexerGetterFns_)
                if (fn == currentFn_ && key.first && key.first->parent) {
                    o.type = key.first->parent;
                    break;
                }
            if (!o.type)
                for (const auto& [key, fn] : indexerSetterFns_)
                    if (fn == currentFn_ && key.first && key.first->parent) {
                        o.type = key.first->parent;
                        break;
                    }
        }
        // 5. a LAMBDA body: the lambda's own llvm::Function is not in
        //    methodFns_; its LEXICAL enclosing type was recorded by sema and
        //    registered by lowerLambda (#5226). The enclosing body's
        //    substitution is not the lambda's own (#6320), so it is checked.
        if (!o.type && !o.direct) {
            auto lit = lambdaFnEnclosingType_.find(currentFn_);
            if (lit != lambdaFnEnclosingType_.end() && lit->second) {
                o.type = lit->second;
                o.bodyClass = o.methodClass ? o.methodClass : o.type;
                o.genericLayoutLive = subst_.bindsParametersOf(o.type);
                return o;
            }
        }
    }
    // 6. a SPECIALIZED method body (the monomorphized instance of a generic
    //    method — #747 R42's rule; buildSpecializedMethodFn never registers
    //    its function in methodFns_, #628).
    if (!o.type && !o.direct && currentSpecMethodSymbol_ &&
        currentSpecMethodSymbol_->parent)
        o.type = currentSpecMethodSymbol_->parent;
    // 7. an ENUM receiver (`currentEnumMethod_` is the enum's TypeSymbol).
    if (!o.type && !o.direct && currentEnumMethod_) o.type = currentEnumMethod_;
    // 8. a record CONSTRUCTOR body emitted standalone (fix #4056: the ctor's
    //    function is in neither map above when the body is `emitConstructorBody`'s).
    if (!o.type && !o.direct && currentCtorParentRecord_)
        o.type = currentCtorParentRecord_;
    // 9. the method whose body emission is IN PROGRESS. `emitAsyncMethod` /
    //    `emitIteratorMethod` are called FROM `emitFunctionBody`, so the
    //    CurrentMethodGuard is still active while their RESUME function's body
    //    is emitted — and that resume function is in none of the maps above.
    //    LAST, because `currentMethod_` is a SCOPED member: a body emitted
    //    lazily from inside another member's body would see the outer
    //    method's symbol, and every `currentFn_`-keyed lookup above (1-5) is
    //    the precise one for such a nested emission. (Bodies lowered out of
    //    their own context — the measured case of exactly that hazard — are
    //    answered by step 0.)
    if (!o.type && !o.direct && currentMethod_ && currentMethod_->parent)
        o.type = currentMethod_->parent;
    o.bodyClass = o.methodClass ? o.methodClass : o.type;
    o.genericLayoutLive = o.type != nullptr;
    return o;
}


// fix #10243 / #10435 (§26.4 *Type-parameter binding*, v0.361): the static
// type of `this` / `base` inside the body of a member of a GENERIC extension
// block — the block's HEAD (`extensionHeadType`) with the block's parameters
// replaced through the active SEMA binding. Null outside such a body.
//
// WHICH ENTRIES OF THE BINDING ARE USED (fix #10435). The binding an inlined
// extension body runs under is installed by its CALL site from sema's
// per-call block binding, and that binding is written in the CALLER's
// vocabulary: `this.F()` from `extension Box<U> { G(): U => this.F() }` binds
// F's block parameter `T` to `U`. The LLVM side of the same install composes
// through the caller's substitution (`lowerTypeRef(U)` under `U → string` is
// `ptr`), the SEMA side does not, so inside F the sema map reads `T → U` while
// `U` is bound nowhere any more. Substituting the head through such an entry
// produced `Box<U>`, which the field-address site then lowered by looking `U`
// up in the LLVM map, found nothing, and laid `this.v` out at the `i32`
// placeholder: `hello` read back as 0 or a pointer fragment. An entry whose
// value still names an OPEN type parameter therefore says nothing the
// substitution can use; it is left out, so the head keeps the block's OWN
// name at that position (`Box<T>`), which every consumer lowers through the
// LLVM map — keyed by the block's names and composed — exactly as the receiver
// was typed before #10233. A value that is closed is the receiver's real
// argument and is used.
const sema::TypeRef* Emitter::extensionReceiverHead() {
    const sema::TypeRef* head = extensionHeadType(
        thisReceiverOwner().direct,
        !thisReceiverFrames_.empty() &&
            thisReceiverFrames_.back().fn == currentFn_,
        currentSpecMethodSymbol_, !subst_.semaTypes().empty(), ctx_);
    if (!head) return nullptr;
    // Does `t` name a type parameter no binding has closed? Recurses exactly
    // where `TypeInstantiator::substitute` does (constructed arguments, an
    // inline array's element), so it answers for every position a substitution
    // through `t` could reach.
    std::function<bool(const sema::TypeRef*)> mentionsOpenParam =
        [&](const sema::TypeRef* t) -> bool {
        if (!t) return false;
        if (t->kind == sema::TypeRef::Kind::Named) {
            if (isBareTypeParamRef(t)) return true;
            for (const sema::TypeRef* a : t->genericArgs)
                if (mentionsOpenParam(a)) return true;
            return false;
        }
        if (t->kind == sema::TypeRef::Kind::InlineArray)
            return mentionsOpenParam(t->arrayElement);
        return false;
    };
    std::unordered_map<std::string_view, const sema::TypeRef*> closed;
    for (const auto& [name, ty] : subst_.semaTypes())
        if (ty && !mentionsOpenParam(ty)) closed[name] = ty;
    return types_->substitute(head, closed);
}

// fix #10243 / #10233 / #10211 / #10242 (§26.4 *Type-parameter binding*, §12,
// §14.1, v0.361): the static type of a member-access chain rooted at `this` or
// `base` inside a GENERIC extension body, as a concrete type: the head
// (`extensionReceiverHead`), then every later step re-derived from the
// member's DECLARED type with the member's OWNER bound to the receiver's
// arguments.
//
// WHY. The extension body keeps ONE name-keyed substitution — the BLOCK's
// (`T`, `U` of `extension Pair<Box<T>, U>`). A member's declared type is
// written in its OWNER's vocabulary (`K`, `V` of `class Pair<K, V>`), and the
// two vocabularies collide under a permuted head (`extension Pair<V, K>`) and
// are unrelated under a nested one, so reading the owner's parameters out of
// the block's map by NAME gives the wrong instantiation. Sema's own type for
// `this.p` is the declared type in the owner's names, so it cannot be used
// either. The owner's parameters bind to the receiver's ARGUMENTS:
//   - the owner IS the receiver's class: POSITIONALLY (§26.4);
//   - the owner is an ANCESTOR of the receiver's class (an inherited member):
//     through the inheritance clauses' base type arguments (§12, §14.1), never
//     by position (`class D<A>: Base<string, A>`, `class Der<A, B>: Base<B, A>`).
//
// A step that is a FIELD or a PROPERTY (the two members that carry a declared
// type and no per-call inference) is stepped through; its declared type is
// read with `sema::storageComponentType`, the both-sources accessor (a §9.1
// positional field's parameter, a body field or property, or an IMPORTED
// member's carried type — an imported member has no AST declaration). A method
// call, an indexer, or anything else ends the walk with null, and the caller
// keeps the type sema gave it.
//
// fix #10907 (§14.2, §14.1, v0.366): a chain can also start at an expression
// whose type is a bare type parameter. Sema types it by the parameter and a
// field read from it in the declaring class's own names, so the walk starts at
// the type argument, or in an erased template at the class bound
// (`memberSurfaceType`), and binds each later step's owner in the same way.
const sema::TypeRef* Emitter::extensionReceiverChainType(const ast::Expr* e) {
    if (!e) return nullptr;
    // Used only where no walk reaches `e`: a step's own type may be spelled in
    // the declaring class's names, which must not be looked up in this body.
    auto startHere = [&]() -> const sema::TypeRef* {
        const sema::TypeRef* own = ctx_.exprType(*e);
        const sema::TypeRef* surface = memberSurfaceType(own);
        return surface != own ? surface : nullptr;
    };
    if (const auto* id = dynamic_cast<const ast::IdentifierExpr*>(e))
        return id->name == "this" || id->name == "base"
                   ? extensionReceiverHead()
                   : startHere();
    // fix #10432 (§7.8 / §26.4, v0.361): the null-forgiving `!` is
    // TRANSPARENT to the chain — §7.8: "`x!` asserts non-nullness ... the
    // result is the non-nullable form of the expression" — so the step reads
    // the operand's type and drops the nullability. Before this the `!` (and
    // the `?.` of the null-conditional access) ended the walk with null, and
    // the consumer fell back to sema's type — which spells the owner in the
    // OWNER's parameter names — so the member was read at the BLOCK's
    // name-keyed substitution instead of the receiver's instantiation.
    if (const auto* bang = dynamic_cast<const ast::PostfixBangExpr*>(e)) {
        const sema::TypeRef* inner =
            extensionReceiverChainType(bang->operand.get());
        if (!inner) return startHere();
        if (!inner->nullable) return inner;
        sema::TypeRef unwrapped = *inner;
        unwrapped.nullable = false;
        return ctx_.makeTypeRef(unwrapped);
    }
    // fix #10432 (§7.5 / §26.4, v0.361): the null-conditional access `?.`
    // names the SAME member of the SAME receiver as the `.` spelling —
    // §7.5 rule 2: "`x?.M` resolves `M` as `x.M` does" — so it is the SAME
    // step of the walk; only the RESULT differs (§7.5: "The result type is
    // always nullable"). Before this the `?.` ended the walk with null, so
    // the consumer fell back to sema's type — which spells the owner in the
    // OWNER's parameter names — and the member was read at the BLOCK's
    // name-keyed substitution instead of the receiver's instantiation.
    const ast::Expr* recvExpr = nullptr;
    const sema::Symbol* sym = nullptr;
    bool liftNullable = false;
    if (const auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(e)) {
        recvExpr = ma->target.get();
        sym = ctx_.exprSymbol(*ma);
    } else if (const auto* nm =
                   dynamic_cast<const ast::NullCondMemberExpr*>(e)) {
        recvExpr = nm->target.get();
        sym = ctx_.exprSymbol(*nm);
        liftNullable = true;
    } else {
        return startHere();
    }
    // §7.5: "The result type is always nullable" — the `?.` spelling's type
    // is the member's type, lifted.
    auto lifted = [&](const sema::TypeRef* t) -> const sema::TypeRef* {
        if (!liftNullable || !t || t->nullable) return t;
        sema::TypeRef nn = *t;
        nn.nullable = true;
        return ctx_.makeTypeRef(nn);
    };
    const sema::TypeRef* recvTy = extensionReceiverChainType(recvExpr);
    if (!recvTy) return startHere();
    const auto* member = dynamic_cast<const sema::MemberSymbol*>(sym);
    if (!member || !member->parent ||
        (!dynamic_cast<const sema::FieldSymbol*>(sym) &&
         !dynamic_cast<const sema::PropertySymbol*>(sym)))
        return nullptr;
    const sema::TypeRef* declTy = sema::storageComponentType(sym, ctx_);
    if (!declTy) return nullptr;
    const std::vector<std::string_view> gpNames =
        sema::genericParamNames(member->parent);
    if (gpNames.empty()) return lifted(declTy);
    if (recvTy->kind != sema::TypeRef::Kind::Named || !recvTy->declaration)
        return nullptr;
    std::unordered_map<std::string_view, const sema::TypeRef*> binding;
    if (recvTy->declaration != member->parent) {
        std::unordered_map<std::string_view, llvm::Type*> ll;
        if (!computeAncestorGenericSubst(recvTy, member->parent, ll, binding))
            return nullptr;
    } else {
        if (gpNames.size() != recvTy->genericArgs.size()) return nullptr;
        for (std::size_t gi = 0; gi < gpNames.size(); ++gi) {
            if (!recvTy->genericArgs[gi]) return nullptr;
            binding[gpNames[gi]] = recvTy->genericArgs[gi];
        }
    }
    return lifted(types_->substitute(declTy, binding));
}

// §9 / §9.1 (#1759): recover the record TypeSymbol of the instance method
// currently being emitted, or null when the receiver is not a record / choice
// (class / enum / extension), the method is static, or none is in flight.
// Originally the owner recovery lowerWith uses for `this with … end` (#575 /
// #628): the reverse-lookup of currentFn_ in methodFns_ for ordinary bodies,
// the currentSpecMethodSymbol_ fallback for a specialized generic body that
// buildSpecializedMethodFn never registered in methodFns_, and the
// currentCtorParentRecord_ fallback (fix #4056) for record CONSTRUCTOR bodies
// — where `this` is still a pointer to a record (CG29) that needs to be loaded
// into the record struct when it reaches a callee expecting the struct by
// value (§9.4, §22.3). fix #357 (§35.7, v0.334): a CHOICE receiver is a
// value-type sum for the same reason a record is (§35.8: a value-like choice
// boxes only on demand, and the choice's own storage IS its cases' payloads),
// so inside a choice body `this` is a POINTER to the by-value receiver exactly
// as CG29 makes it for a record; without the choice arm a by-value parameter
// taking the choice received the raw pointer (an IR verification failure,
// "Call parameter type does not match function signature"). See
// coerceThisRecordValue below.
//
// fix-forward #8127 (§8.5 / §18.5, v0.355): now a FILTER over
// `thisReceiverOwner` — the same answer the receiver's static type is read
// from — restricted to the record / choice kinds and to an owner whose
// specialized layout can be computed here (`genericLayoutLive`).
const sema::TypeSymbol* Emitter::currentReceiverRecordType() {
    if (!currentThis_) return nullptr;
    const ThisReceiverOwner o = thisReceiverOwner();
    if (!o.type || !o.genericLayoutLive) return nullptr;
    if (o.type->kind != ast::TypeDeclKind::Record &&
        o.type->kind != ast::TypeDeclKind::Choice)
        return nullptr;
    return o.type;
}

// fix #6721 (§9.4, v0.340) — see the declaration.
const sema::TypeRef* Emitter::thisCaptureCopyType() {
    const sema::TypeSymbol* ts = currentReceiverRecordType();
    if (!ts) return nullptr;
    auto ref = std::make_unique<sema::TypeRef>();
    ref->kind = sema::TypeRef::Kind::Named;
    ref->declaration = const_cast<sema::TypeSymbol*>(ts);
    const std::vector<std::string_view> gp = sema::genericParamNames(ts);
    for (std::string_view n : gp) {
        auto it = subst_.semaTypes().find(n);
        if (it == subst_.semaTypes().end() || !it->second ||
            isBareTypeParamRef(it->second))
            return nullptr;
        ref->genericArgs.push_back(const_cast<sema::TypeRef*>(it->second));
    }
    if (ts->kind == ast::TypeDeclKind::Choice) {
        auto verdict = common::classifyChoiceType(ref.get(), ctx_);
        if (!verdict || *verdict == common::ChoiceClassification::Owning)
            return nullptr;
    } else if (ts->kind != ast::TypeDeclKind::Record) {
        return nullptr;
    }
    return types_->adopt(std::move(ref));
}

// fix #6320 (§9.4, v0.338): an address position over `this` (a member-access
// target, a method-call receiver, a `with` source) keeps the receiver ADDRESS
// (CG29); every other expression lowers as a value.
llvm::Value* Emitter::lowerThisAddrOr(const ast::Expr& e) {
    if (auto* id = dynamic_cast<const ast::IdentifierExpr*>(&e))
        if (id->name == "this" || id->name == "base") return currentThis_;
    return lowerExpr(e);
}


// §9 / §9.1 (#1759): a record has value semantics — `return this`,
// `slot := this`, and passing `this` by value all copy the struct. Inside a
// record method `this` lowers to a POINTER to the by-value receiver (CG29 /
// §9.2 / #794 — spilled so `this.field` reuses record field access), so a
// value-position use that reaches a struct-typed destination would otherwise
// propagate the raw 8-byte pointer (garbage into the slot; `ret ptr` where the
// struct is expected → IR verification failure). Load the struct exactly when
// `v` is that receiver pointer and `expectedTy` is precisely the current
// receiver record's struct layout — never for any other value, a class/enum
// receiver (`currentThis_` is the value / a non-record pointer), or a
// nullable-tagged {i8, T} / unrelated struct destination (whose type differs
// from recordStruct, so the equality guard rejects it). The receiver's own
// generic substitution is active while its body is emitted, so recordStruct
// here yields the same specialized layout `expectedTy` was computed from.
llvm::Value* Emitter::coerceThisRecordValue(llvm::Value* v,
                                            llvm::Type* expectedTy) {
    if (!v || v != currentThis_ || !v->getType()->isPointerTy() || !expectedTy)
        return v;
    const sema::TypeSymbol* rec = currentReceiverRecordType();
    // fix #9611 (§14.1, §9.4, v0.360): a LAMBDA body inside a GENERIC record's
    // (or choice's) ERASED TEMPLATE has no live receiver substitution, so
    // `currentReceiverRecordType` declines (#8127) and the closure's `ret`
    // carried the receiver cell's POINTER where its declared return type is
    // the record STRUCT (IR verification failure). The erased template's
    // closure return type IS the unsubstituted `recordStruct`, so the
    // identity guard below still decides: the load fires only when
    // `expectedTy` is exactly that struct, giving the closure the same
    // by-value convention the specialization (and the non-generic #9560
    // shape) already uses.
    if (!rec && lambdaFnEnclosingType_.count(currentFn_)) {
        const ThisReceiverOwner o = thisReceiverOwner();
        if (o.type && !o.genericLayoutLive &&
            !sema::genericParamNames(o.type).empty() &&
            (o.type->kind == ast::TypeDeclKind::Record ||
             o.type->kind == ast::TypeDeclKind::Choice))
            rec = o.type;
    }
    if (rec) {
        // fix #357 (§35.7, v0.334): the receiver may be a CHOICE, whose
        // value-type sum layout is `choiceStruct`, not `recordStruct`. The
        // identity guard below is what keeps this sound: the load fires only
        // when `expectedTy` IS the receiver's own struct, so a class/enum
        // receiver, an unrelated struct destination, or a nullable-tagged
        // {i8, T} destination (whose type differs) is still rejected.
        llvm::StructType* recvSt =
            rec->kind == ast::TypeDeclKind::Choice ? choiceStruct(rec)
                                                   : recordStruct(rec);
        if (expectedTy == recvSt)
            return builder_.CreateLoad(expectedTy, v);
    }
    return v;
}


// fix #6317 (§9.1 / §35.1, v0.338): `v` is the current record/choice receiver
// pointer -> the receiver's struct value (a copy), else `v` unchanged.
llvm::Value* Emitter::loadThisValueIfRecv(llvm::Value* v) {
    if (!v || v != currentThis_) return v;
    const sema::TypeSymbol* rec = currentReceiverRecordType();
    if (!rec) return v;
    llvm::StructType* st = rec->kind == ast::TypeDeclKind::Choice
                               ? choiceStruct(rec)
                               : recordStruct(rec);
    return coerceThisRecordValue(v, st);
}


// issue #460 / #462 / §14.1: the type-parameter substitution for a
// concrete generic-record instantiation (`Box<string>`). While it is active,
// recordStruct specializes the field layout, and recordMemberTypeResolved maps
// each `T`-typed field to its concrete type. Builds the maps from `rt`'s
// genericArgs resolved under any outer subst (lowerTypeRef honors the active
// substitution), so nested generics chain: the identical construction
// lowerTypeRef's #460 record-annotation branch and fieldAddr already use.
std::optional<TypeSubstitution::Bindings> Emitter::recordBindings(
    const sema::TypeRef* rt) {
    // §14.1 substitution install. Records are the original client; §35.4
    // (v0.200, #2047) reuses the identical mechanism for a generic CHOICE
    // instantiation (`Result<C, string>`) so its owning-disposal / layout sees
    // the specialized payload struct — the param↔arg binding below is
    // kind-agnostic (both carry `genericParams`).
    if (!rt || rt->kind != sema::TypeRef::Kind::Named || !rt->declaration ||
        (rt->declaration->kind != ast::TypeDeclKind::Record &&
         rt->declaration->kind != ast::TypeDeclKind::Choice) ||
        rt->genericArgs.empty())
        return std::nullopt;
    // fix #3143 (§14.1 / §2.5, v0.254): ONE branch. This used to be a local
    // (`rtd`) arm and #428's separate imported arm, byte-identical apart from
    // where they read the parameter NAMES from — the shape the audit
    // (docs/proposals/papers/imported-symbol-audit-2026-08-13.md §4) names as the one
    // to collapse, because two copies of a predicate reading different sources
    // is how the `recordTypeOfRef` and §8.5-rendering divergences happened.
    // `sema::genericParamNames` reads the AST decl for a local record and
    // TypeSymbol::genericParams (ModuleLoader::convertGenericParams) for an
    // imported one, so both arms' behaviour is preserved exactly.
    const std::vector<std::string_view> gpNames =
        sema::genericParamNames(rt->declaration);
    if (gpNames.empty() || gpNames.size() != rt->genericArgs.size())
        return std::nullopt;
    // fix #7056 (§14.1 / §2.5 / §35.4, v0.363): the #732 / #5242 `allUnbound`
    // RULE — a generic record/choice instantiation whose type arguments are
    // ALL still-unbound template parameters is laid out as the ERASED struct
    // (`%choice.Opt` / `%record.Box`), never as a `%…$spec0` one.
    //
    // WHY. §14.1 binds a generic type's declared parameters to the type
    // ARGUMENTS at the use site; a generic METHOD's own (dead) template body
    // has no arguments to bind, so every argument there is still unbound and
    // the whole template is emitted at the ERASED layout: its declared
    // types (`lowerTypeRef`'s generic-record AND generic-choice branches,
    // LlvmBackend_Layout.cpp, both of which apply exactly this rule) are
    // `%choice.Opt` / `%record.Box`. This function is the FOURTH place that
    // decides the same question — "does this instantiation specialize?" —
    // and it did NOT apply the rule: it bound `T := i32` (the erased
    // placeholder) for an unbound argument, so `choiceStruct` /
    // `recordStruct` minted a NOMINALLY DISTINCT `%choice.Opt$spec0` (same
    // layout, different LLVM type) for the VALUE, while every surrounding
    // site — the enclosing method's/lambda's declared `Opt<T>`, the outer
    // payload slot, the case-expression PHI, the async task's result — used
    // the ERASED `%choice.Opt`. The two then disagreed at the boundary and
    // the module failed LLVM's verifier:
    //   * "Function return type does not match operand type of return inst!"
    //     (`ret %"choice.Opt$spec0"` against `%choice.Opt`) — a generic
    //     method's lambda returning a generic choice (#7056 shape 1);
    //   * "PHI node operands are not the same type as the result!" — a
    //     case expression whose arms are generic-choice constructions
    //     (#7056 shape 3).
    //
    // The predicate is the house's ONE `isUnboundTemplateArg` — the same
    // one `lowerTypeRef`'s record and choice branches and `lowerNew` read
    // (#3143: "so all three call this rather than open-coding the test") —
    // so the four sites cannot disagree again. It reads the OUTER
    // substitution, which is exactly the question ("is this argument
    // bound by an enclosing instantiation?").
    //
    // Applying it here also makes this function AGREE with `lowerTypeRef` in
    // the one case where they could differ: with all arguments unbound,
    // `lowerTypeRef` returns the erased struct and the caller's scope leaves
    // the ambient substitution in place, so `choiceStruct` /
    // `recordStruct` compute the same struct. With any bound argument
    // nothing changes (the bindings are returned exactly as before).
    bool allUnbound = true;
    for (const auto& arg : rt->genericArgs) {
        if (!isUnboundTemplateArg(arg)) {
            allUnbound = false;
            break;
        }
    }
    if (allUnbound) return std::nullopt;  // ERASED layout — nothing to bind.
    TypeSubstitution::Bindings bindings;
    for (std::size_t gi = 0; gi < gpNames.size(); ++gi) {
        bindings.llvmTypes[gpNames[gi]] = lowerTypeRef(rt->genericArgs[gi]);
        // §14.1 (#766): resolve a bare-param arg through the outer subst.
        bindings.semaTypes[gpNames[gi]] =
            resolveTypeParamRef(rt->genericArgs[gi]);
    }
    return bindings;
}


// fix #6319 (§23.4 / §14.1, v0.338): the KIND-AGNOSTIC twin of
// recordBindings above. recordBindings gates on a Record/Choice receiver,
// which is right for its callers (a record's layout, field types and
// disposal) but excludes a generic CLASS receiver — and §23.4's indexer
// dispatch lowers a CLASS-typed receiver's accessor signature through it.
//
// §14.1 binds a generic class's declared type parameters to the type
// ARGUMENTS at the use site, so a call dispatched on `VB<Array<int>>`
// must build the callee's signature from the SUBSTITUTED declaration
// (`[i: T]` with T := Array<int>), not from the bare declared `T`. Reading
// the declared `T` yields the non-null i32 generic-erasure placeholder,
// which is the same lock the interface branch's #2528 comment records for
// the return type — and for a class-typed key it is not even the erased
// ABI but a flat wrong signature: the vtable slot holds the OVERRIDE's
// getter (`Array<U>` → ptr), so the call passes a pointer where the emitted
// prototype says i32 and LLVM's verifier aborts ("Call parameter type does
// not match function signature"). With a non-pointer placeholder (the
// generic ELEMENT type, `T := string` where the erased T is i32) there is
// no verifier error at all — the call simply returns garbage.
//
// Nothing for a non-generic receiver or a TypeRef whose genericArgs do not
// match the declared parameter count, so every caller with no receiver
// instantiation to install keeps the declared (erased) lowering it has
// today.
//
// `decl` names the class that DECLARED the signature being lowered — the
// PropertySymbol's parent, which is the receiver's own class for a direct
// access but an ANCESTOR for one through an intermediate (`Root<T>` reached
// through `Mid<int>`, `Mid<U>: Root<Array<U>>`). The ancestor's parameters
// are bound by `computeAncestorGenericSubst`, which walks the base chain
// from the receiver and composes `T := Array<U>` with the receiver's own
// `U := int`; it must run with the receiver's own binding active so
// `lowerTypeRef(Array<U>)` inside it sees `U` already bound. A chain it
// cannot prove is left out (its own discipline — never install a
// substitution we cannot prove), which keeps the pre-fix lowering rather
// than a guessed one.
std::optional<TypeSubstitution::Bindings> Emitter::receiverBindings(
    const sema::TypeRef* rt, const sema::TypeSymbol* decl) {
    // fix #10907: a receiver typed by a type parameter is read at its class
    // bound.
    rt = memberSurfaceType(rt);
    // A value/record/choice receiver is what recordBindings already covers;
    // this function exists for the CLASS and INTERFACE kinds §23.4 dispatches
    // through.
    if (!rt || rt->kind != sema::TypeRef::Kind::Named || !rt->declaration)
        return std::nullopt;
    std::optional<TypeSubstitution::Bindings> bindings;
    // §14.1: the SAME `sema::genericParamNames` source recordBindings reads
    // (the AST decl for a local class/interface, TypeSymbol::genericParams
    // from ModuleLoader::convertGenericParams for an imported one), so an
    // imported generic base's key substitutes exactly as a local one does.
    // Keep the arity guard — a bare `VB` TypeRef (no genericArgs) carries no
    // binding and must keep the declared lowering.
    const std::vector<std::string_view> gpNames =
        sema::genericParamNames(rt->declaration);
    if (!gpNames.empty() && gpNames.size() == rt->genericArgs.size()) {
        TypeSubstitution::Bindings own;
        for (std::size_t gi = 0; gi < gpNames.size(); ++gi) {
            // Lower/resolve each argument under the OUTER substitution (both
            // honor it), so a nested instantiation `VB<Box<int>>` binds T to
            // the specialized `Box<int>` rather than to an `int` placeholder.
            own.llvmTypes[gpNames[gi]] = lowerTypeRef(rt->genericArgs[gi]);
            own.semaTypes[gpNames[gi]] =
                resolveTypeParamRef(rt->genericArgs[gi]);
        }
        bindings = std::move(own);
    }
    // The ANCESTOR half (§14.1 through a base chain): the receiver's own
    // binding above must be active during it, so the chain walk's
    // `lowerTypeRef(Array<U>)` resolves `U`. `computeAncestorGenericSubst`
    // refuses a chain it cannot pin every link of, and a refusal here leaves
    // the pre-fix (declared) lowering in place rather than guessing.
    if (decl && decl != rt->declaration && !decl->genericParams.empty()) {
        TypeSubstitution::Scope ownScope(subst_, bindings);
        TypeSubstitution::Bindings ancestor;
        if (computeAncestorGenericSubst(rt, decl, ancestor.llvmTypes,
                                        ancestor.semaTypes)) {
            bindings = subst_.active();
            for (const auto& kv : ancestor.llvmTypes)
                bindings->llvmTypes[kv.first] = kv.second;
            for (const auto& kv : ancestor.semaTypes)
                bindings->semaTypes[kv.first] = kv.second;
        }
    }
    return bindings;
}


// issue #462 / §14.1: resolve a record storage member's declared type through the
// active generic substitution. A bare type-parameter declared type (`T` — a
// single-part Named with no `declaration`) bound by `subst_.semaTypes()` maps
// to its concrete sema type (`T` → `string`); anything else (a concrete
// declared type, or no active binding) returns the declared type unchanged.
// This is the same param-name lookup ownedTypeParamConcreteType / lowerNew's
// `new T()` path use, applied to the synthesized value-semantics members so a
// generic record's `T`-typed field compares / formats / hashes by its CONCRETE
// type's contract.
//
// #428 / §14.1 / §2.5: for IMPORTED generic record fields, recordMemberType
// returns null (no posParam, no FieldDecl AST), but the field type lives in the
// imported-member-type side table (ctx_.importedMemberType).  Fall back to that
// table so the substitution lookup below can still resolve T → the concrete type.
const sema::TypeRef* Emitter::recordMemberTypeWritten(const sema::Symbol* m) {
    if (const sema::TypeRef* declared = recordMemberType(m)) return declared;
    // #428: imported field fallback — importedMemberType carries the TypeRef for
    // members whose declaration is null (all imported symbols).
    auto* ms = dynamic_cast<const sema::MemberSymbol*>(m);
    return ms && ms->decl == nullptr ? ctx_.importedMemberType(ms) : nullptr;
}

const sema::TypeRef* Emitter::recordMemberTypeResolved(const sema::Symbol* m) {
    const sema::TypeRef* declared = recordMemberTypeWritten(m);
    if (!declared || subst_.semaTypes().empty()) return declared;
    if (declared->kind != sema::TypeRef::Kind::Named || declared->declaration)
        return declared;
    // §9.1 / §14.1 (#769): substitute the type param, PRESERVING the declared
    // field's nullable flag. The substitution map holds the bare type argument
    // (a non-nullable `int`), so a nullable field `V: T?` must resolve to
    // `int?` — not `int`. Without this the `?` was dropped, so a nullable
    // VALUE-type field lost its tagged `{i8 hasValue; T value}` treatment (wrong
    // struct layout / missing nullable wrap → the field read back wrong).
    auto withNullability = [&](const sema::TypeRef* sub) -> const sema::TypeRef* {
        if (declared->nullable && sub && !sub->nullable) {
            auto* nn = ctx_.makeTypeRef();
            *nn = *sub;
            nn->nullable = true;
            return nn;
        }
        return sub;
    };
    // Local generic record: type-param name is in astNode.
    // per §2.2 (v0.313), fix #5241: an alias-qualified built-in (`D.Stopwatch`,
    // alias segment dropped by sema) is never the type parameter that shares
    // its bare name.
    if (declared->astNode && declared->astNode->name &&
        declared->astNode->name->parts.size() == 1 &&
        !declared->astNode->aliasQualifiedBuiltin) {
        auto it = substSemaFind(declared);
        if (it != subst_.semaTypes().end() && it->second)
            return withNullability(it->second);
    }
    // #428: imported generic record — type-param name is in importedName.
    if (!declared->importedName.empty()) {
        auto it = subst_.semaTypes().find(declared->importedName);
        if (it != subst_.semaTypes().end() && it->second)
            return withNullability(it->second);
    }
    return declared;
}


// The tagged struct for a nullable value type (prim, enum, or record). For an
// enum the value slot is the underlying integer (i32 — CG44); for a record
// (§9.4 / issue #416) it is the bare record struct (recordStruct); for a value
// primitive it is the primitive's LLVM type. Defined here (not inline in the
// header) because the record case needs recordStruct.
llvm::StructType* Emitter::nullableValueStructTy(const sema::TypeRef* rt) {
    // fix #3095 / §4.7 (v0.252): `()?` — "an optional with two values, `null`
    // and `()`". The tag carries both; the payload is ONE INERT BYTE
    // (unitPlaceholderTy) because §4.7 gives the unit type exactly one value,
    // so no byte pattern distinguishes one `()` from another and nothing ever
    // reads it. The two-element shape is deliberate (see isNullableUnitTy):
    // every family site that reads element 1 stays well-typed for `()?`.
    if (isNullableUnitTy(rt))
        return llvm::StructType::get(
            llvm_, {nullablePrimHasValTy(), unitPlaceholderTy()});
    if (isNullableEnumTy(rt))
        // §10.3 (#740): the nullable-enum payload slot is the enum's underlying
        // integer width (default i32), matching the non-nullable enum lowering.
        return llvm::StructType::get(
            llvm_, {nullablePrimHasValTy(), enumLlvmType(rt->declaration)});
    // per §7.2 / §8.6 / issue #416: a nullable record's payload is the bare
    // record struct, so the tag distinguishes null from any record value.
    // issue #462 / §14.1: a nullable GENERIC record (`Box<int>?` / `Box<string>?`)
    // must use the SPECIALIZED record struct for its payload — the same struct
    // the wrapper's construction and `!`/`?.` field access produce. Without the
    // substitution recordStruct returns the i32 placeholder layout, so the
    // wrapper's payload offsets disagree with the access side and `b!.value`
    // reads the wrong slot (garbage for `Box<int>?`; a corrupted 8-byte pointer
    // for `Box<string>?`). The substitution is installed by `lowerTypeRef`
    // itself now (see the #9049 note below), which reads `rt`'s concrete type
    // args for the recordStruct call and restores the outer subst.
    //
    // fix #9049 (§14.1 / §9.4 / §4.8, v0.359): the payload is the SAME LLVM
    // type the VALUE of this type lowers to, and it is read from the ONE
    // authority for that — `lowerTypeRef` on the non-nullable form — instead
    // of re-deriving the struct here. The two derivations disagreed in an
    // UNSPECIALIZED template body: `lowerTypeRef` keeps the ERASED struct when
    // every type argument is still an unbound template parameter (§14.1's
    // erasure rule — the template body must share its base struct with every
    // other use of that type), while the substitution installed here ALWAYS
    // specialised — so the carrier's payload was the SPECIALIZED struct and
    // the value the UNSPECIALIZED one, and the `insertvalue` that builds the
    // carrier was rejected by LLVM's verifier ("Invalid InsertValueInst
    // operands!": `insertvalue { i8, %"record.Entry$spec0" } %18, %record.Entry
    // %gon.val, 1`). The `DictionaryEntry` branch below already reads its
    // payload this way; this branch now matches it.
    if (isNullableRecordTy(rt)) {
        sema::TypeRef nn = *rt;
        nn.nullable = false;
        llvm::Type* payload = lowerTypeRef(&nn);
        if (!payload) payload = i32();
        return llvm::StructType::get(llvm_, {nullablePrimHasValTy(), payload});
    }
    // fix #8232 (stdlib §4.8 / §5, v0.355): the NULLABLE
    // `DictionaryEntry<K, V>` -- §5's `ElementAtOrNull(index: int): T?` forms
    // its `T?` at a dictionary's ELEMENT type, and that type (synthetic or
    // written) has no declaration, so `isNullableRecordTy` does not
    // recognise it. The payload is the SAME bare `{K, V}` struct the
    // non-nullable entry lowers to (the `DictionaryEntry`/
    // `DrainedEntry` branch of `lowerTypeRef` below), with the leading
    // hasValue tag distinguishing null from any entry -- exactly the shape a
    // nullable record gets.
    if (isNullableDictEntryTy(rt)) {
        sema::TypeRef nn = *rt;
        nn.nullable = false;
        llvm::Type* payload = lowerTypeRef(&nn);
        if (!payload) payload = i32();
        return llvm::StructType::get(llvm_, {nullablePrimHasValTy(), payload});
    }
    // fix #2447 / §35.9 / §7.2: a nullable choice's payload is the bare
    // choice struct ({i32 tag, case0_payload, ...} — choiceStruct), so the
    // leading hasValue tag distinguishes null from any choice value
    // (mirroring isNullableRecordTy just above; the payload is read the same
    // way — a generic choice's payload struct is likewise per-instantiation,
    // #2047).
    //
    // fix #9049 (§35.4 / §14.1, v0.359): the choice twin of the record branch
    // above — the payload is read from `lowerTypeRef` (the ONE authority for
    // the type's LLVM form), so it agrees with the VALUE of the same type in
    // an unspecialized template body too (the erased struct, not the
    // placeholder-specialized one). Same defect, same fix: the carrier's
    // payload and the value must be the same type.
    if (isNullableChoiceTy(rt)) {
        sema::TypeRef nn = *rt;
        nn.nullable = false;
        llvm::Type* payload = lowerTypeRef(&nn);
        if (!payload) payload = i32();
        return llvm::StructType::get(llvm_, {nullablePrimHasValTy(), payload});
    }
    // fix #9797 (stdlib §7.4 / §3.2): `TextReader?` and `Encoding?` carry the
    // i32 value they already have as non-nullable types (the TextReader
    // descriptor, the Encoding kind tag, fix #7001), exactly as `TextWriter?`
    // carries its i32 descriptor.
    if (isNullableI32BuiltinTy(rt))
        return llvm::StructType::get(llvm_, {nullablePrimHasValTy(), i32()});
    // per §2.5–§2.6 / issue #1954: a nullable value-builtin's payload is the
    // NON-nullable builtin's lowering (DateTime/TimeSpan → i64, DateOnly/TimeOnly →
    // i32, Guid → {i64,i64}), so the leading hasValue tag distinguishes null from
    // every value. Lower a non-nullable copy (lowerTypeRef falls through to the
    // Named/value-builtin branch → guidStructType()/i64()/i32()) rather than the
    // Primitive slot below (rt->kind is Named, not Primitive — its `primitive`
    // field is unset, which is exactly what produced the malformed layout/GEP).
    if (isNullableValueBuiltinTy(rt)) {
        sema::TypeRef nn = *rt;
        nn.nullable = false;
        return llvm::StructType::get(
            llvm_, {nullablePrimHasValTy(), lowerTypeRef(&nn)});
    }
    // fix #2763 / §7.2 / §2.5–§2.6 / §4.14–§4.15 / §2.15 / §9.8 / §31.4: the
    // nullable VALUE-STRUCT BUILTIN family (Span/ReadOnlySpan/ArraySpan/
    // ReadOnlyArraySpan/ReadOnlyStringSpan → arraySpanStructType {ptr,i32,i32};
    // Range → rangeStructType {i64,i64,i64,i8}; JsonOptions → jsonOptionsStructType
    // {i1,i32,i1,i1,i32}; ExceptionInfo → {ptr,ptr,ptr}). Same shape as the
    // value-builtin arm above — the leading `hasValue` tag + the non-nullable
    // payload — but routed via isNullableValueStructBuiltinTy (which sees its
    // own name set, distinct from valueBuiltinName's, so the BOX-key set in
    // valueBuiltinBoxNameStr is unaffected). The bare-struct fall-through below
    // (`nullablePrimStructTy(rt->primitive)`) was the previous behavior and is
    // exactly the wrong-shape bug: a `Range<int>? := 1..5;` overwrote a 24-byte
    // Range into a 9-byte `{i8, i32}` placeholder slot, and the `= null` read
    // extracted a struct field rather than the non-existent tag, crashing
    // `bezelc` with SIGSEGV on the present-value initializer (measured on HEAD).
    if (isNullableValueStructBuiltinTy(rt)) {
        sema::TypeRef nn = *rt;
        nn.nullable = false;
        return llvm::StructType::get(
            llvm_, {nullablePrimHasValTy(), lowerTypeRef(&nn)});
    }
    // narrow #7792 (stdlib §2.1 / §7.4, v0.355): `TextWriter?` — the payload is
    // the i32 standard-stream descriptor a TextWriter value is (see
    // isNullableTextWriterTy). The same `{i8, i32}` shape the bare-type-param
    // placeholder arm of lowerTypeRef produced by accident, now reached on
    // purpose through the family predicate.
    if (isNullableTextWriterTy(rt))
        return llvm::StructType::get(llvm_, {nullablePrimHasValTy(), i32()});
    return nullablePrimStructTy(rt->primitive);
}


// fix #2903 / §5.1 / §7.2 / §23.1 / §9.2: see the declaration comment in
// LlvmBackend_impl.hpp for why this exists and what it is the one definition of.
// fix #2903 / §7.2 (factored out by #2925): the width a value must arrive at to
// reach `slotTy`. A nullable VALUE slot is the tagged `{i8 hasValue; T}` struct
// and the value is the bare payload `T`, so the width to match is T's. The
// shape test is the EXACT one #2888 established — a nullable value type is a
// LITERAL two-element struct whose element 0 is the i8 tag, while every class,
// record and choice is a NAMED struct — but with the payload left unrestricted,
// unlike `nullableValuePayloadTy`, which narrows to the scalars `emitCompoundOp`
// can operate on: a nullable RECORD / Guid payload is an aggregate this must
// still recognize (so it does not target the whole tagged struct) and then pass
// through untouched.
llvm::Type* Emitter::slotPayloadTy(llvm::Type* slotTy) {
    if (auto* st = llvm::dyn_cast<llvm::StructType>(slotTy))
        if (st->isLiteral() && st->getNumElements() == 2 &&
            st->getElementType(0) == nullablePrimHasValTy())
            return st->getElementType(1);
    return slotTy;
}

llvm::Value* Emitter::coerceInitializerToSlot(llvm::Value* v,
                                              llvm::Type* slotTy,
                                              bool srcUnsigned) {
    if (!v || !slotTy) return v;
    llvm::Type* want = slotPayloadTy(slotTy);
    if (v->getType() == want) return v;
    // §5.1's WIDENING direction (int→long, int→double, float→double, int→decimal).
    llvm::Value* w = coerceNumericToType(v, want, srcUnsigned);
    if (w->getType() == want) return w;
    // §5.1's "Constant narrowing" direction: an integer strictly WIDER than the
    // integer slot. `i1` (`bool`) is excluded on both sides — §5.1's "Between
    // integers and `bool`" row makes that conversion never implicit, so a
    // mismatch there is a shape this function must not touch.
    if (v->getType()->isIntegerTy() && !v->getType()->isIntegerTy(1) &&
        want->isIntegerTy() && !want->isIntegerTy(1) &&
        v->getType()->getIntegerBitWidth() > want->getIntegerBitWidth())
        return builder_.CreateTrunc(v, want, "init.narrow");
    return v;  // no §5.1 conversion applies — leave the value as is.
}

// fix #2925 (§5.1 "Constant narrowing" at a CALL ARGUMENT / `return`, v0.240) —
// see the declaration comment in LlvmBackend_impl.hpp for why this is NOT
// `coerceInitializerToSlot` and what the placeholder truncation was.
llvm::Value* Emitter::coerceExprValueToSlot(llvm::Value* v, llvm::Type* slotTy,
                                            const ast::Expr* e,
                                            bool srcUnsigned) {
    if (!v || !slotTy) return v;
    // fix #4056 / §9.4 / CG29 / §22.3 (v0.294): inside a record method or
    // constructor `this` is kept as a POINTER to the by-value receiver slot
    // (CG29, §9.4 — spilled so `this.field` reuses record field access). When
    // `this` reaches a CALL ARGUMENT position whose callee expects the record
    // STRUCT — a static method's record parameter (`R.Touch(this)`), or a
    // non-`this` instance-method parameter of a record type (`this.Combine(this)`
    // → the non-receiver arg) — the load needs to happen HERE, exactly the way
    // `emitReturn` loads it for `return this` (fix #1759). Without this the
    // ptr reaches the call site unchanged and LLVM's verifier rejects the
    // module (`Call parameter type does not match function signature! / IR
    // verification failed`). A no-op for every other value (v !=
    // currentThis_), every non-record receiver (class/enum), and every
    // non-matching destination type — `coerceThisRecordValue`'s own equality
    // guard rejects them and returns v unchanged.
    v = coerceThisRecordValue(v, slotTy);
    llvm::Type* want = slotPayloadTy(slotTy);
    if (v->getType() == want) return v;
    // §5.1's WIDENING direction is unconditional and unchanged — the target
    // type is only ever a widening's *destination*, never its authority over
    // what the value IS (issues #408 / #421 / #410 / #746 / #1778).
    llvm::Value* w = coerceNumericToType(v, want, srcUnsigned);
    if (w->getType() == want) return w;
    // §5.1's "Constant narrowing" direction. THE GATE: only when sema already
    // types the producing expression AT this width, so codegen is repairing a
    // width its own lowering failed to honour (a re-typed `const K := 3` still
    // loads its declared i32 slot; `1 + 2` still folds at i32) rather than
    // performing a conversion of its own. Without the gate, an IMPORTED GENERIC
    // METHOD's i32 PLACEHOLDER parameter (#1943 / #428) looked like a narrower
    // slot and `Count<long>(y)` had its i64 silently truncated to fit it —
    // MEASURED compiling, linking and running (returning 7) instead of raising
    // #1943's fail-closed diagnostic.
    if (!e) return w;
    const sema::TypeRef* st = ctx_.exprType(*e);
    if (!st || st->kind != sema::TypeRef::Kind::Primitive) return w;
    if (lowerPrimitive(st->primitive) != want) return w;
    return coerceInitializerToSlot(v, want, srcUnsigned);
}


// fix #568 / §14.1 / §7.1: see the declaration comment in LlvmBackend_impl.hpp.
llvm::Value* Emitter::coerceReturnToNullableValue(llvm::Value* v,
                                                  const sema::TypeRef* declRet,
                                                  bool srcUnsigned,
                                                  bool sourceIsNullableRef,
                                                  const ast::Expr* srcExpr) {
    if (!v || !declRet) return v;
    // Resolve the EFFECTIVE nullable value type. A bare nullable type-parameter
    // (`T?`) resolves through the active monomorphization to its concrete value
    // type; a non-generic nullable value type (`int?` / `Pt?`) is used directly.
    sema::TypeRef nvBuf;
    const sema::TypeRef* nv = nullptr;
    if (isNullableValueTy(declRet)) {
        nv = declRet;
    } else if (declRet->nullable &&
               declRet->kind == sema::TypeRef::Kind::Named &&
               !declRet->declaration && !subst_.semaTypes().empty()) {
        if (nullableTypeParamConcrete(declRet, nvBuf) && isNullableValueTy(&nvBuf))
            nv = &nvBuf;
    } else if (!declRet->nullable &&
               declRet->kind == sema::TypeRef::Kind::Named &&
               !declRet->declaration && !subst_.semaTypes().empty()) {
        // Case C (#4830, §14.1/§7, v0.307): a BARE, non-`?`-declared return
        // type parameter (`Id(v: T): T`) whose active class-level
        // substitution resolves `T` itself to a nullable value type (e.g.
        // `Holder<int?>`'s `Id`) — the "class instantiated at a nullable
        // value type" shape. The branch above only fires when `T?` appears
        // explicitly in source.
        if (const sema::TypeRef* resolved = resolveTypeParamRef(declRet);
            resolved && resolved != declRet && isNullableValueTy(resolved))
            nv = resolved;
    }
    if (!nv) return v;  // reference `?` / non-nullable / unresolved — untouched.

    llvm::StructType* nst = nullableValueStructTy(nv);
    if (v->getType() == nst) return v;  // already the tagged struct.
    // `S? → T?` (§5.1).
    if (llvm::Value* lifted = liftNullableValueToSlot(v, nst, srcUnsigned);
        lifted->getType() == nst)
        return lifted;
    // `return null` lowered to a null pointer → the {i8 0, T 0} null constant.
    if (v->getType()->isPointerTy() && llvm::isa<llvm::ConstantPointerNull>(v))
        return nullableValueNull(nv);
    // #1767 / §19.2: the returned expression's SEMA type is a nullable REFERENCE
    // (`Object?`) but the declared return is a nullable VALUE (`int?`), and the
    // value is a RUNTIME `ptr` — not a constant. This is the all-null `case … end`
    // shape: a `null` literal defaults to `Object?` (§7 nullability), so a case
    // whose every arm is `null` has sema result `Object?` and lowers to a bare
    // `ptr` PHI (each arm's `null` → ConstantPointerNull, joined). Sema admits a
    // reference-nullable value into a value-nullable return ONLY when it is
    // provably null (no non-null reference type is assignable to `int?`, §20), so
    // the runtime ptr is null → the {i8 0, T 0} constant. This is gated on
    // `sourceIsNullableRef` so a genuine repr bug where a value-nullable source
    // (`int?`) mis-lowers to a `ptr` (e.g. an unrelated `?.` / LINQ `*_or_null`
    // divergence) is NOT masked — those still fall through to the verifier. Before
    // this, only the ConstantPointerNull case above was handled; the runtime PHI
    // fell through to emitReturn (also constant-null-only) → `ret ptr` from a
    // `{i8,i32}` fn — malformed IR the JIT's missing verifier silently ran.
    if (sourceIsNullableRef && v->getType()->isPointerTy())
        return nullableValueNull(nv);

    llvm::Type* slotTy = nst->getElementType(1);
    // #843 / §5.1 / §7: widen/convert a NARROWER numeric return value to the
    // nullable's inner type before wrapping — `return 42` from a `long?` method
    // needs the i32 literal i32→i64, `return someInt` from a `double?` method
    // needs SIToFP. Without this the bare narrower value fell through unwrapped
    // and emitReturn then `ret`'d it against the `{i8, T}` struct return type
    // (IR-verify failure). Mirrors the local-decl fix (#842).
    // fix #2925 (§5.1 "Constant narrowing" composed with "Nullable
    // conversions", v0.240): `coerceExprValueToSlot` rather than
    // `coerceNumericToType`, which is the WIDENING direction only. §5.1: "The
    // two rules compose through at most one `?` on each side ([§7.10]: `?` is
    // idempotent): `S` converts to `T?` via `S → T → T?`" — so `return K;`
    // from a `byte?`-returning method (a `const` identifier that loads its i32
    // slot) must reach the tagged payload as an i8 before the wrap. `slotTy`
    // is already the unwrapped payload, so no further tagged retarget occurs.
    // The narrowing carries the same sema-types-it-at-the-slot GATE as every
    // other value-reaching-a-slot site (see coerceExprValueToSlot): a caller
    // that passes no `srcExpr` keeps the widening-only, pre-#2925 behaviour.
    if ((v->getType()->isIntegerTy() || v->getType()->isFloatingPointTy()) &&
        v->getType() != slotTy) {
        llvm::Value* inner =
            coerceExprValueToSlot(v, slotTy, srcExpr, srcUnsigned);
        if (inner->getType() == slotTy) return wrapNullableValue(nv, inner);
    }
    // A bare value matching the value slot — or a layout-equal but differently-
    // named aggregate (the specialized-vs-unspecialized record struct mismatch a
    // monomorphized body induces, #460) — is wrapped. wrapNullableValue
    // reinterprets the latter to the slot type before insertvalue.
    if (v->getType() == slotTy) return wrapNullableValue(nv, v);
    if (auto* vSt = llvm::dyn_cast<llvm::StructType>(v->getType()))
        if (auto* sSt = llvm::dyn_cast<llvm::StructType>(slotTy))
            if (vSt->isLayoutIdentical(sSt)) return wrapNullableValue(nv, v);
    return v;  // shapes incompatible — leave to emitReturn's own coercion.
}

// §5.1, the one conversion of a value to the type declared for its destination
// (an element, a dictionary value, a channel item, a record component). The
// source is known by its expression, so an unsigned source zero-extends, and a
// value that already is an `S?` converts its payload and keeps its `null`.
//
// `targetRef` may be a type parameter or its nullable form: it is read at the
// active instantiation (§14.1). A pair that §5.1 does not relate is returned
// unchanged for a target that is not a nullable value type.
llvm::Value* Emitter::convertToDeclaredType(llvm::Value* v,
                                            const sema::TypeRef* targetRef,
                                            const ast::Expr* srcExpr) {
    if (!v || !targetRef) return v;
    sema::TypeRef nvBuf;
    const sema::TypeRef* nv = nullableElemValueType(targetRef, nvBuf);
    if (!nv) {
        // A nullable reference type has the representation of its values.
        if (targetRef->nullable) return v;
        // A local that a null test narrowed (§7.4) still reads as the tagged
        // struct; its sema type says that a value is present.
        const sema::TypeRef* srcTy =
            srcExpr ? ctx_.exprType(*srcExpr) : nullptr;
        if (srcTy && srcTy->kind == sema::TypeRef::Kind::Primitive &&
            !srcTy->nullable)
            v = unwrapNarrowedNullable(v, lowerPrimitive(srcTy->primitive));
        return coerceNumericToTargetType(v, resolveTypeParamRef(targetRef),
                                         srcExpr);
    }
    llvm::StructType* slotTy = nullableValueStructTy(nv);
    if (v->getType() == slotTy) return v;
    // The `null` literal, or the handle of a present `CancellationToken`.
    if (v->getType()->isPointerTy())
        return liftBarePointerToNullableValue(nv, v);
    const bool srcUnsigned = srcExpr && isUnsignedTargetExpr(*srcExpr);
    // `S? → T?`
    llvm::Value* lifted = liftNullableValueToSlot(v, slotTy, srcUnsigned);
    if (lifted->getType() == slotTy) return lifted;
    // `S → T → T?`, constant narrowing included.
    return wrapNullableValue(nv,
                             coerceInitializerToSlot(v, slotTy, srcUnsigned));
}


// narrow #4858 (§12.7 / §8.1 / §3.1, v0.307; stdlib §9.6): the ONE table of
// what a `string` IS. `string` is a sealed reference type (stdlib §9.6 declares
// `public class String: IEnumerable<char>, IComparable<string>,
// IEquatable<string>`), so a runtime string is an instance of exactly: `string`
// itself, `Object` (§8.1, "the universal root … `string` … reaching `Object`
// via [its] reference-type heap representation"), and the three interfaces the
// §9.6 declaration lists — and of nothing else (no class can derive from it, no
// value type is a string). The compiler has no parsed `String` declaration to
// derive the list from, so it is encoded here once, keyed the way the front-end
// keys the same types: `IComparable`/`IEquatable` are the synthesized builtin
// interfaces (matched by the `isSynthesizedBuiltinInterface` identity flag, the
// discriminator ExprTC::primitiveBoxesIntoBuiltinIface uses so a USER interface
// of the same name never matches — #3022/#3139), at exactly `<string>` (both
// invariant, §12.9 — stdlib §2.8/§2.9 "at their own type only"); `IEnumerable`
// is a declaration-less builtin Named ref at exactly `<char>`. Target
// nullability is irrelevant to the instance question (the null case is decided
// on the operand, not the target).
static bool stringIsInstanceOf(const sema::TypeRef* rt) {
    if (!rt) return false;
    if (rt->kind == sema::TypeRef::Kind::Primitive)
        return rt->primitive == sema::PrimitiveType::String ||
               rt->primitive == sema::PrimitiveType::Object;
    if (rt->kind != sema::TypeRef::Kind::Named || rt->genericArgs.size() != 1)
        return false;
    const sema::TypeRef* arg = rt->genericArgs[0];
    if (!arg || arg->kind != sema::TypeRef::Kind::Primitive || arg->nullable)
        return false;
    if (rt->declaration) {
        if (!rt->declaration->isSynthesizedBuiltinInterface) return false;
        const auto& n = rt->declaration->name;
        return (n == "IComparable" || n == "IEquatable") &&
               arg->primitive == sema::PrimitiveType::String;
    }
    return rt->headName() == "IEnumerable" &&
           arg->primitive == sema::PrimitiveType::Char;
}

// narrow #4858 (§12.7 / §8.6, v0.307): can a value whose STATIC type is `opTy`
// be a bare `bz_string*` at run time? A string stored in a reference slot keeps
// its vtable-less representation (#1071, #2752), so every static type a string
// converts to — `Object`, a user/builtin interface, and the declaration-less
// `IEnumerable<char>` stdlib §9.6 gives it — may hold one. Pre-fix only
// `Object` and declared interfaces were listed, so `e: IEnumerable<char>`
// holding a string ran emitIsA on the string's `char* data` (SIGSEGV).
// widen #4909 (§12.7, v0.307): a declaration-less `IEnumerable<T>` for any `T`
// (the vtable-backed IEnumerable<T> shape — declaration=null, astNode or
// importedName set, genericArgs non-empty) widens the lazy LINQ pipeline
// (`var q: IEnumerable<int> := a.Select(...); q is IEquatable<string>`) and
// thus may hold a vtable-less runtime value too. A `q is IEquatable<string>`
// test on such a pipeline hit emitIsA over the bz_lazy_vtable C array, which
// has NO null terminator (only [bz_lazy_vtable, bz_lazy_dispose,
// bz_lazy_movenext, bz_lazy_current]), so the walk read past the chain and
// matched `td$IEquatable_string` (a known address the linker happened to put
// after the array). Gating through bz_obj_is_string — which catches the
// bz_lazy_vtable first word as a vtable-less object — returns False.
// widen #4925 (§12.7, v0.307): a bare type-parameter placeholder (Named with
// no declaration and no generic args) at a generic body site COULD be
// substituted to `string` at monomorphization, so the operand's runtime value
// is then a bare `bz_string*` and emitIsA walks its `char* data`. Conservative
// widening: a true answer here only gates through bz_obj_is_string, which
// returns False (matches pre-fix T = int / Dog) for class/box-shaped runtimes
// and True for a string.
static bool staticTypeMightHoldBareString(const sema::TypeRef* opTy) {
    if (!opTy) return false;
    if (opTy->kind == sema::TypeRef::Kind::Primitive)
        return opTy->primitive == sema::PrimitiveType::Object;
    if (opTy->kind != sema::TypeRef::Kind::Named) return false;
    if (opTy->declaration)
        return opTy->declaration->kind == ast::TypeDeclKind::Interface;
    // No declaration — could be a type parameter (#4925), the lazy LINQ
    // sentinel (#4909), or the declaration-less `IEnumerable<char>` stdlib §9.6
    // gives `string` (#4858).
    if (opTy->genericArgs.empty()) return true;  // widen #4925: bare type param
    sema::TypeRef bare = *opTy;
    bare.nullable = false;
    // widen #4909: a declaration-less IEnumerable<T> for any `T` (the vtable-
    // backed IEnumerable<T> shape: declaration=null, astNode or importedName
    // set, single generic arg). The runtime value may be a lazy pipeline.
    if (stringIsInstanceOf(&bare)) return true;
    if (bare.headName() == "IEnumerable" &&
        bare.genericArgs.size() == 1) return true;
    return false;
}

llvm::Value* Emitter::lowerTypeTest(const ast::TypeTestExpr& te) {
    if (!te.operand || !te.testType) return nullptr;
    // fix #2865 (§8.6 "Boxing" / §28.9 / §28.3, v0.240): an UNBOUND +1 box
    // temporary. §8.6 mints a fresh heap wrapper whenever a value type reaches
    // an `Object`/interface location, and §28.9 makes it runtime-managed —
    // "exempt from MANUAL disposal", which removes the obligation from the USER,
    // not from codegen. When the box is BOUND to a local, `collectBoxRelease
    // Eligible` already arms a scope-end `bz_box_release`; when it is a bare
    // temporary — `if m.M() is int then`, `if e[i] is int then` — nothing ever
    // held it and nothing ever freed it: one 24-byte box per evaluation, growing
    // without bound in a loop (#2865 shapes 1 and 2, 480 B / 20 iterations).
    //
    // `is` / `is not` / `as <value type>` are precisely the positions
    // BoxEscapeWalker already classifies as NON-CONSUMING reads: `is` walks the
    // descriptor chain and keeps nothing, and a value-target `as` COPIES the
    // payload bytes out of the wrapper. So once the operand is proven to be a
    // fresh, solely-owned box, releasing it here is exactly-once.
    //
    // THREE independent proofs, any one of which suffices:
    //   * the mint-identity check below (`lastBoxMint_`), which covers every
    //     box minted IN THIS FRAME while lowering the operand — the inline
    //     indexer/property read paths (shape 2);
    //   * `isUserMethodBoxReturnCall`, the SAME predicate `isPlusOneBoxProducer`
    //     case (b) uses to arm the bound-local release, which covers a box
    //     minted by a locally-compiled `boxReturnMethods_` callee at its return
    //     edge and transferred to us (shape 1);
    //   * `isUserPropertyBoxRead` (fix #4497, §8.6 / §28.9 / §23.3, v0.306) —
    //     the PROPERTY twin of the previous one, reusing #2760's predicate
    //     rather than re-spelling "is this a fresh box" a third time. A
    //     locally-compiled, non-virtual `Object`-typed property whose getter
    //     provably mints at every exit hands this frame exactly +1, the same
    //     way a `boxReturnMethods_` call does.
    // Anything else keeps leaking — the safe direction (a bounded leak over a
    // double free), and what the filed residuals track.
    //
    // WHY #4497 EXISTED. #2760 gave the two §23.3 accessor body spellings one
    // reclaim rule, but wired it into `boxLocalAssignmentSourceKind` only —
    // the classifier for a box BOUND to a local. At a type-test site the
    // EXPRESSION-bodied getter is inlined, so its mint is visible through
    // `lastBoxMint_` and was already reclaimed; the BLOCK-bodied getter mints
    // in `bz$prop$<N>$get` and neither existing disjunct saw it. MEASURED on
    // `ea93ea1c` via `scripts/agent_check.sh --probe --asan` over
    // `if h.O is int then … end;` ×200: block-bodied 4800 B / 200
    // allocations, expression-bodied clean. §28.9's *Accessor faces are
    // uniform across type kinds* paragraph says the two spellings are
    // "semantically indistinguishable at every read site"; this is the read
    // site at which that had not yet been made true.
    //
    // ⚠ WHY NOT HOIST THE WHOLE `boxLocalAssignmentSourceKind` HERE, which is
    // the tidier-looking "one authority" move: it is UNSOUND at this site, and
    // that is MEASURED, not reasoned. That classifier also answers +1 for
    // `isBoxableValueType(srcTy)`, and at a type test the operand's resolved
    // type is its §12.7-NARROWED type — so inside `if o is int then` a nested
    // `o is T` on the bare identifier would classify as a fresh box and
    // release the box the LOCAL still owns and still releases at scope end.
    // That variant was built (`freshBoxTemp` = `boxLocalAssignmentSourceKind(
    // te.operand.get()) == 1`) and run under `agent_check.sh --probe --asan`
    // on exactly that nested shape ×200: `ERROR: AddressSanitizer: attempting
    // double-free`, abort. The narrow disjunct above cannot reach it — an
    // IDENTIFIER operand is not a `MemberAccessExpr`, so
    // `isUserPropertyBoxRead` answers false for it, exactly as
    // `isUserMethodBoxReturnCall` does.
    //
    // DELIBERATELY NOT WIDENED, with numbers. Two other property-read faces
    // still leak 24 B/read, and both are OUT of #4497's subject because
    // neither DIVERGES between the two §23.3 body spellings — the property of
    // this site that made #4497 a defect rather than a residual. Measured
    // ×200 under `agent_check.sh --probe --asan`, block-bodied and
    // expression-bodied alike:
    //   * `var ob: Object := h.O as Object;` — the #3351 `as <reference
    //     type>` local-bind arm, which gates on `isUserMethodBoxReturnCall`
    //     only: 4800 B / 200 for BOTH spellings;
    //   * `Take(h.O)` — argument position, #2876's residual family:
    //     4800 B / 200 for BOTH spellings.
    // Since both spellings are equally unreclaimed there, §28.9's "the two
    // accessor body spellings … are semantically indistinguishable at every
    // read site" is not violated at those faces; they are the ordinary
    // unbound-value leak the #2876 family tracks.
    llvm::Value* savedBoxMint = lastBoxMint_;
    lastBoxMint_ = nullptr;
    // fix #3090 (§12.7 / §8.6, v0.252): a type test whose operand is a BARE
    // IDENTIFIER lowers that identifier as its §8.6 BOX, never as its
    // §12.7-narrowed value — §12.7: "the operation inspects the runtime type tag
    // without moving from the operand", and that tag is the wrapper's vtable
    // word. Without the suppression a NESTED test (`if o is int then … o is T
    // … end`) handed `emitIsA` an `i32` and walked a descriptor chain off it. The
    // answer is unchanged either way (a narrowed `o` and its box carry the same
    // runtime type), so that position keeps its pre-fix lowering exactly.
    //
    // GATED on the identifier shape, and the gate is LOAD-BEARING rather than
    // tidiness: the flag suppresses for the whole lowering it brackets, so an
    // ungated increment also silenced the unbox for a narrowed identifier nested
    // INSIDE a compound operand — `if o is int then if Take(o) is Foo then … end;
    // end;` handed a `ptr` to an `i32` parameter and failed IR verification.
    // Sema accepts that program only BECAUSE this fix widened the narrowing, so
    // the crash shape would have been a new one. A bare identifier is also the
    // only shape `narrowedIdentDeclaredType` — the classification half this
    // suppression must stay in step with — can answer for at all, so both halves
    // now key on exactly the same condition.
    //
    // The gate does NOT weaken the case the classification half exists for: in
    // `if ostr is string and not (ostr is decimal) then …` the inner test's
    // operand IS the bare identifier `ostr`, so the suppression still applies
    // there and #2793's sweep still reads 4095. The two requirements are
    // disjoint, not in tension.
    const bool suppressOperandUnbox =
        dynamic_cast<const ast::IdentifierExpr*>(te.operand.get()) != nullptr;
    if (suppressOperandUnbox) ++narrowedUnboxSuppressed_;
    llvm::Value* obj = lowerExpr(*te.operand);
    if (suppressOperandUnbox) --narrowedUnboxSuppressed_;
    const bool freshBoxTemp =
        obj && obj->getType()->isPointerTy() &&
        ((lastBoxMint_ && obj == lastBoxMint_) ||
         isUserMethodBoxReturnCall(te.operand.get()) ||
         isUserPropertyBoxRead(te.operand.get()));   // fix #4497
    lastBoxMint_ = savedBoxMint;
    // Release the operand's wrapper. Call ONLY where `obj` is provably dead:
    // never on an `as` whose target is a REFERENCE type, because that arm
    // RETURNS `obj` itself (`o as Object`, and `o as IShape` on a boxed record
    // whose descriptor matches) — releasing there would hand the caller a
    // dangling box.
    auto releaseFreshBoxTemp = [&] {
        if (freshBoxTemp) refs_->emitBoxRelease(obj);
    };
    // fix #3090 (§12.7 / §8.6, v0.252): the operand's type AS LOWERED HERE. The
    // suppression above lowered a §12.7-narrowed identifier as its §8.6 box /
    // declared reference, so every classification below must read the DECLARED
    // type, not the narrowed one — otherwise the two disagree and the decisions
    // are made about a value that was never produced. This was a live SIGSEGV:
    // after `if ostr is string and not (ostr is decimal) then …`, the second
    // conjunct's `ostr` types as `string`, so `mightHoldString` answered FALSE
    // for an operand that is exactly a bare vtable-less `bz_string*` and emitIsA
    // walked its `char* data` as a descriptor chain (MEASURED: #2793's
    // `other_primitive_boxes_are_unchanged` sweep, 4095 -> core dump).
    // `narrowedIdentDeclaredType` declines for every non-narrowed operand, so
    // this is `ctx_.exprType` everywhere else.
    //
    // fix #8256: this definition MOVED UP, to the head of the function, because
    // the compiler-known-I/O-class-value arm below reads the operand's static
    // type and must run BEFORE the `if (!obj) return nullptr;` guard — that
    // arm's answer must not depend on the operand's lowering having succeeded
    // (`Console.In` has no runtime value at all in this compiler, #8383 owns
    // its representation). The definition itself is UNCHANGED, and it still
    // sits with the classification half it must stay in step with.
    auto operandStaticTy = [&]() -> const sema::TypeRef* {
        if (const sema::TypeRef* d = narrowedIdentDeclaredType(*te.operand))
            return d;
        return ctx_.exprType(*te.operand);
    };
    sema::TypeRef* rt = ctx_.resolvedType(*te.testType);
    if (!rt) return nullptr;
    // fix #8256 (stdlib §2.1 / §7.4, spec §12.7, v0.355): a type test whose
    // OPERAND is a COMPILER-KNOWN I/O CLASS VALUE — answered STATICALLY, and
    // answered BEFORE the operand's own lowering is required to have
    // succeeded, because the answer does not depend on the value.
    //
    // stdlib §2.1 declares `Console.In` as `static readonly property In:
    // TextReader` and `Console.Out` / `Console.Error` as `TextWriter`s, and
    // §7.4's heads are CLASSES. A class value is an instance of its own head
    // and of `Object` (§8.1) and of no other class (§12.7) — the compiler
    // knows all three, so the test is a COMPILE-TIME fact.
    //
    // WHY THIS SITS HERE. `Console.Out` / `Console.Error` lower to the
    // standard stream's i32 DESCRIPTOR, not to a reference, so the
    // pointer-based arms further down cannot run on them: `Console.Out is
    // Object` reached the `is Object` arm, found a non-pointer operand, and
    // BAILED — the test was dropped, the enclosing statement emitted nothing,
    // and the compiler printed only the #3079 "the argument of this
    // `Console.WriteLine` failed to lower" warning (issue #8256's rows 1, 2
    // and 7). `Console.In` is worse: it has NO runtime value at all in this
    // compiler, so `lowerExpr` returns null and the test could not even reach
    // the arms below. `Console.In`'s runtime representation belongs to #8383's
    // lane; the TYPE TEST does not have to wait for it, because the answer is
    // a fact about the DECLARED type, not about the value.
    //
    // `Console.Out` / `Console.Error` / `Console.In` are recognised
    // SYNTACTICALLY — the same way `tryLowerConsoleCall` recognises them —
    // because #7924 leaves the property read UNTYPEd by design, so the
    // operand carries no static type to read. A `TextWriter`-TYPED operand (a
    // local, a parameter, a field) is recognised by its static type instead.
    {
        std::string_view ioHead;
        // TRUE when the operand was recognised as one of the three
        // `Console` stream properties. Then the answer does not depend on the
        // operand's lowering at all.
        bool syntacticIoValue = false;
        if (const sema::TypeRef* opTy0 = operandStaticTy()) {
            if (opTy0->kind == sema::TypeRef::Kind::Named &&
                !opTy0->declaration && !opTy0->nullable &&
                opTy0->genericArgs.empty()) {
                const std::string_view h = opTy0->headName();
                if (h == "TextWriter" || h == "TextReader" || h == "Stream")
                    ioHead = h;
            }
        }
        if (ioHead.empty()) {
            if (auto* ma =
                    dynamic_cast<const ast::MemberAccessExpr*>(te.operand.get())) {
                auto* id = ma->target
                    ? dynamic_cast<const ast::IdentifierExpr*>(ma->target.get())
                    : nullptr;
                if (id && id->name == "Console" &&
                    receiverMayReachBuiltinStaticArm(*ma->target)) {
                    if (ma->member == "Out" || ma->member == "Error") {
                        ioHead = "TextWriter";
                        syntacticIoValue = true;
                    } else if (ma->member == "In") {
                        ioHead = "TextReader";
                        syntacticIoValue = true;
                    }
                }
            }
        }
        // The operand IS an I/O class VALUE — not a reference to one. A
        // POINTER operand is not: it is an object, and the descriptor-walking
        // arms below answer it at run time (which is where a future runtime
        // representation of `Console.In` belongs, #8383).
        const bool ioValueOperand =
            !ioHead.empty() &&
            (obj ? !obj->getType()->isPointerTy() : syntacticIoValue);
        if (ioValueOperand) {
            bool holds = false;
            if (rt->kind == sema::TypeRef::Kind::Primitive &&
                rt->primitive == sema::PrimitiveType::Object) {
                // §8.1: every class value is an `Object`.
                holds = true;
            } else if (rt->kind == sema::TypeRef::Kind::Named &&
                       !rt->declaration && !rt->nullable &&
                       rt->genericArgs.empty() &&
                       rt->headName() == ioHead) {
                // §12.7: a test naming the operand's own type is statically
                // true.
                holds = true;
            }
            if (te.op == "is") { releaseFreshBoxTemp(); return builder_.getInt1(holds); }
            if (te.op == "is not") {
                releaseFreshBoxTemp();
                return builder_.CreateXor(builder_.getInt1(holds),
                                          builder_.getInt1(true));
            }
            // `as` is a CAST: it must produce a value of the target type, and
            // a `TextWriter` value (the i32 descriptor) has no representation
            // for an `Object` or a class reference. The sema gate rejects that
            // form before codegen reaches it (see `checkTextWriterTypeTest`).
            return nullptr;
        }
    }
    if (!obj) return nullptr;
    // fix #5978 (§12.7 / §8.1, v0.338): a FUNCTION-typed operand (directly,
    // or a `T` bound to a function type at this instantiation). Its lowered
    // value is the closure cell, whose word 0 is a code pointer — every arm
    // below that inspects the operand's first word would read it as a vtable
    // or, failing that, as a string (`x is string` answered true at
    // `T := (int) -> int`). A function value is an `Object` and is no string,
    // class, interface or boxed value, so the answer against any NON-function
    // target is static; `as Object` is §8.1's conversion to the object view.
    {
        const sema::TypeRef* fnOpTy =
            resolveTypeParamRef(ctx_.exprType(*te.operand));
        const sema::TypeRef* fnTgtTy = resolveTypeParamRef(rt);
        if (fnOpTy && fnOpTy->kind == sema::TypeRef::Kind::Function &&
            fnTgtTy && fnTgtTy->kind != sema::TypeRef::Kind::Function &&
            obj->getType()->isPointerTy()) {
            const bool toObject =
                fnTgtTy->kind == sema::TypeRef::Kind::Primitive &&
                fnTgtTy->primitive == sema::PrimitiveType::Object;
            llvm::Value* holds = toObject
                ? builder_.CreateICmpNE(
                      obj, llvm::ConstantPointerNull::get(ptrTy()),
                      "is.fnval.object")
                : static_cast<llvm::Value*>(builder_.getInt1(false));
            if (te.op == "is") return holds;
            if (te.op == "is not")
                return builder_.CreateXor(holds, builder_.getInt1(true));
            if (te.op == "as" && toObject) return fnValToObjectView(obj);
            if (te.op == "as" && lowerTypeRef(fnTgtTy)->isPointerTy())
                return llvm::ConstantPointerNull::get(ptrTy());
        }
        // fix #5826 (§12.7 *Function-typed targets*, v0.338): a FUNCTION-typed
        // target (written, or a `T` bound to a function type at this
        // instantiation) "is decided by identity of the function type, not by
        // §27.1.1's assignability: it succeeds exactly when the operand holds
        // a function value whose own function type is identical to the
        // target's". The value's own type is the descriptor stamped at its
        // formation (word 1 of the object view, `stampFnValFormedType`), which
        // no retyping rewrites; the target's is `fnSigDescriptorFor`, one
        // address per identity key (slot types, modifiers, return type — the
        // type's own nullability dropped), so the test is one pointer
        // compare. `bz_fnval_is_type` answers 0 for null and for every
        // operand that is not a function value (a string, a class instance, a
        // box). `as` yields the function-typed reference — the cell base — or
        // null (§12.7: "`null` if the cast fails").
        if (fnTgtTy && fnTgtTy->kind == sema::TypeRef::Kind::Function &&
            fnOpTy && obj->getType()->isPointerTy() &&
            (te.op == "is" || te.op == "is not" || te.op == "as")) {
            const bool opIsFn = fnOpTy->kind == sema::TypeRef::Kind::Function;
            const bool opIsRefLocation = isObjectOrInterfaceTarget(fnOpTy);
            if (opIsFn || opIsRefLocation) {
                // #9543 lane C (§28.9 / §8.1, v0.361): the callee cast of an
                // element a paired container just LENT (`(a[i] as F)!(x)`,
                // `(d[k] as F)!(x)`) takes a reference of its own until the
                // full expression ends -- confirmed BEFORE anything else is
                // emitted, so the read goes through its `_tracked` twin and
                // the container keeps giving its function values back.
                bool laneCCastTaken = false;
                if (!opIsFn && te.op == "as" && objCastCallee_ == &te &&
                    canDeferDynFnvalCastCalleeRetainToK8() &&
                    confirmFnSlotReadTaken(obj)) {
                    deferDynFnvalCastCalleeRetainToK8(obj);
                    laneCCastTaken = true;
                }
                llvm::Value* view = opIsFn ? fnValToObjectView(obj) : obj;
                llvm::Value* hit = builder_.CreateICmpNE(
                    builder_.CreateCall(
                        runtime_.declare("bz_fnval_is_type", i32(),
                                         {ptrTy(), ptrTy()}),
                        {view, fnSigDescriptorFor(fnTgtTy)}),
                    builder_.getInt32(0), "is.fntype");
                if (te.op == "is") { releaseFreshBoxTemp(); return hit; }
                if (te.op == "is not") {
                    releaseFreshBoxTemp();
                    return builder_.CreateXor(hit, builder_.getInt1(true));
                }
                // fix-forward #9061 (§28.9, v0.359): the callee cast of a
                // kept dynamic function-value field (`(_o as F)!(a)`) holds
                // its own reference to the occupant until the full
                // expression ends, so a call that displaces the field while
                // the closure runs cannot free the running cell.
                if (!opIsFn && !laneCCastTaken &&
                    !dynFnvalCastCallees_.empty() &&
                    dynFnvalCastCallees_.count(te.operand.get()))
                    deferDynFnvalCastCalleeRetainToK8(obj);
                // #9543 lane C (§28.9, v0.361): the callee cast of a minting
                // call's result (`(M(k) as F)!(a)`) adopts the reference the
                // call handed out and releases it at the K8 boundary.
                else if (!opIsFn && !laneCCastTaken &&
                         objCastCallee_ == &te &&
                         isDynFnvalMintCall(te.operand.get()))
                    deferDynFnvalCastCalleeRetainToK8(obj, /*retain=*/false);
                llvm::Value* cell = opIsFn ? obj : fnValFromObjectView(obj);
                return builder_.CreateSelect(
                    hit, cell, llvm::ConstantPointerNull::get(ptrTy()),
                    "as.fntype");
            }
        }
    }
    // fix #3092 narrow (§12.9/§8.6, v0.254): a BARE type-parameter target must
    // be substituted through the active monomorphization so the descriptor
    // resolution paths below can find its runtime tag. The shape is narrow on
    // purpose — ONLY a bare-parameter placeholder (Named, declaration==nullptr,
    // genericArgs.empty — a null-decl-with-args shape is a CONSTRUCTED null-decl
    // builtin like `Array<T>`, recursed into by perInstDescriptorForTarget / box-
    // DescriptorFor themselves) is rewritten. For a constructed generic target
    // that MENTIONS a type parameter (e.g. `Wrap<T>`) the outer substitution
    // would mask the bare T from rejectCollapsedTypeTestTarget above (which
    // detects a collapsed-target instantiation via per-argument T mention) —
    // that was the broad-vs-narrow lesson Wave 2's revert taught (commits
    // 7a35a0c / b99f20d / aaad17f): the broad substitute over EVERY target let
    // `Wrap<(int)->int>` (substituted from `Wrap<T>`) through the collapse-guard
    // because the substituted arg was no longer "different from the original",
    // and the test fell back to the shared class tag → the #2192 / #2012 /
    // #2202 false-positive matches that gated the broad reject. Restricting to
    // the bare-parameter shape preserves the #3092 fix without disturbing the
    // #2069 per-monomorphization collapse-reject. The predicate is a no-op on
    // every other target (Named-with-declaration, Primitive, InlineArray, Unit,
    // Function, Range, …), so the existing fast paths are unaffected.
    if (rt->kind == sema::TypeRef::Kind::Named &&
        !rt->declaration &&
        rt->genericArgs.empty() &&
        !subst_.semaTypes().empty()) {
        if (const sema::TypeRef* sub =
                types_->substitute(rt, subst_.semaTypes());
            sub != rt) {
            rt = const_cast<sema::TypeRef*>(sub);
        }
    }
    // fix #8593 (§12.7 "A nullable target tests as its underlying type" /
    // §17.4 "`as` on value types", v0.357): the TARGET's nullability does
    // not change WHAT the test looks for. §12.7: "`x is T?` has the answer
    // of `x is T` and narrows as it does … and `x as T?` is `x as T`" — so a
    // nullable target is tested and unboxed as its UNDERLYING type.
    //
    // `rtBase` is that underlying type: the target with its nullability
    // stripped. It is the ONE place the stripping happens, so the descriptor
    // lookup and the unbox gate below cannot disagree about it.
    //
    // WHY IT MATTERS. A NULLABLE VALUE-BUILTIN target (`Guid?`, `DateTime?`,
    // `TimeSpan?`, `DateOnly?`, `TimeOnly?`) is the one target shape whose
    // BOXABILITY the nullability changed: `valueBuiltinBoxName` deliberately
    // EXCLUDES a nullable source ("a `DateTime?` → Object box is a separate
    // shape"), so `isBoxableValueType(Guid?)` was FALSE and
    // `boxDescriptorFor(Guid?)` resolved NO descriptor (the value-builtin's
    // descriptor is keyed by the NON-nullable name, and a builtin class sym is
    // not in `descArray_`). The two consequences were both SILENT wrong
    // answers (issue #8593):
    //   * `as` — the unbox arm was gated on `isBoxableValueType(rt)`, so
    //     `g as Guid?` fell through to the REFERENCE-target arm and produced
    //     a POINTER where the `Guid?` slot wanted the tagged
    //     `{i8 hasValue; Guid}` carrier. The store into the local then failed
    //     and `lowerLocalDecl` degraded the local to a zero-initialized
    //     value (its #2434 "failed to lower" warning), so `x <> null` read
    //     `False` where §17.4 requires `True`.
    //   * `is` — with no descriptor the test hit the #2775 "dropped" bail:
    //     the test produced nothing, and the enclosing statement degraded the
    //     same way (the #3079 "failed to lower" warning, no answer at all).
    //
    // The box itself is unaffected: a `Guid?` boxed into an `Object` carries
    // the UNDERLYING type's descriptor (the §8.6 nullable-value-type box
    // vtable), so resolving the target to the underlying type's descriptor
    // is exactly the tag the box carries.
    sema::TypeRef rtBase = *rt;
    rtBase.nullable = false;
    // The ONE boxability decision for this target, on its UNDERLYING type
    // (§12.7, above). `isBoxableValueType(rt)` already answers the same for
    // every target except the NULLABLE VALUE-BUILTIN family, whose
    // `valueBuiltinBoxName` entry the nullability removes — so the extra
    // disjunct is scoped to that family and changes no other target's
    // lowering. Both `as` arms below read this one definition, so the
    // reference-target fallback and the unbox arm cannot disagree about
    // whether the target is a boxable value type.
    const bool targetIsBoxableValue =
        isBoxableValueType(rt) ||
        (rt->nullable && valueBuiltinName(rt) != nullptr &&
         isBoxableValueType(&rtBase));

    // fix #2775 (§8.6/§12.7/§19.3, v0.240): SILENCE AMPLIFIER. Every
    // `return nullptr` below is not "an error we recover from" — lowerIf turns
    // a null condition into an unconditional branch PAST the body (see the note
    // there), so a dropped type test reads as a constant `false` in a program
    // that compiled clean. Two shipped defects (#2703's collection-literal arm
    // and #2761) each had "no diagnostic at all" as their worst failure mode.
    //
    // ONE definition, called from every bail, rather than a guard copied per
    // site: the copies are how a predicate acquires the missing case (the
    // #2787 lesson). Follows the #2491 precedent — Warning, suppressed once the
    // compile already has errors so a cascade never buries the real diagnostic.
    //
    // The `dropped` classification deliberately EXCLUDES the shapes where a
    // non-answer is legitimate: a declaration-less Named target is the bare
    // type-PARAMETER shape, whose descriptor does not resolve inside the
    // UNSPECIALIZED generic template body (issue #490 — that stub is never
    // executed; the specialization path compiles the concrete version), and an
    // operand whose sema type is not Object/an interface is erased there for
    // the same reason. Warning on either would fire on dead code.
    auto reportDroppedTest = [&](const char* why) {
        if (ctx_.diagnostics().hasErrors()) return;
        // A TypeTestExpr synthesized inside a chain can carry an empty span
        // (line 0), which rendered as a useless `file:0:0` — the #2737 shape.
        // Fall back to the operand, then to the tested type, so the report
        // always names a real position. (`line` is 1-based, so 0 means unset.)
        SourceLocation at = te.span.begin;
        if (at.line == 0 && te.operand) at = te.operand->span.begin;
        if (at.line == 0 && te.testType) at = te.testType->span.begin;
        ctx_.diagnostics().report(
            Severity::Warning, at,
            std::string("internal: this type test was DROPPED and reads as "
                        "false — ") + why +
                " (a value type reaching an Object/interface location must be "
                "boxed, §8.6) — #2775");
    };
    // fix #8000 (§12.7 / §19.3 / §8.2, v0.350): the SAME #2775 silence
    // amplifier, specialized to a declaration-less BUILT-IN CLASS target.
    //
    // WHY A SEPARATE REPORTER. `reportDroppedTest`'s text explains the drop
    // as a §8.6 BOXING omission ("a value type reaching an Object/interface
    // location must be boxed") — which is a different defect from this one: a
    // built-in CLASS is not a value type, boxing it would not help, and the
    // real cause is that the class has NO RUNTIME TYPE TAG (its runtime value
    // is a plain C struct whose word 0 is data, so there is no descriptor
    // chain for `emitIsA` to walk). Reusing the §8.6 sentence would send the
    // reader looking for a missing box that is not missing.
    //
    // WHY A WARNING, not an Error. #2775's rule is "report its own
    // diagnostic", and the established surface for "this type test was
    // DROPPED" in this compiler is exactly this `internal:` WARNING (see
    // tests/lit/type_test_covariant_interface_carrier_warns_5077.bzl, the
    // same shape for a covariant interface carrier). Promoting it to an Error
    // would REJECT programs that compile today — including #7991's own
    // regression row (`if o is not Stopwatch then … else … end` at an `Object`
    // carrier, which must keep printing "False"), and §12.7's `is not`
    // spelling is answered by the same dropped test. The defect this fix
    // closes is the SILENCE, not the drop.
    auto reportDroppedClassTest = [&](std::string_view builtinName) {
        if (ctx_.diagnostics().hasErrors()) return;
        SourceLocation at = te.span.begin;
        if (at.line == 0 && te.operand) at = te.operand->span.begin;
        if (at.line == 0 && te.testType) at = te.testType->span.begin;
        ctx_.diagnostics().report(
            Severity::Warning, at,
            "internal: this type test was DROPPED and reads as false — the "
            "built-in class `" + std::string(builtinName) +
                "` has no runtime type tag (a vtable-less built-in class "
                "carries no Bezel vtable at word 0, so behind an "
                "`Object`/interface erasure the runtime cannot answer the "
                "test) — #8000");
    };
    // True when the OPERAND is statically a reference location (Object or an
    // interface): sema has already promised a pointer, so a non-pointer lowered
    // value is by construction a producer that failed to establish the §8.6
    // boxed representation.
    auto operandIsReferenceLocation = [&]() {
        const sema::TypeRef* opTy = operandStaticTy();
        return opTy && isObjectOrInterfaceTarget(opTy);
    };
    // narrow #4858 (§12.7, v0.307; stdlib §9.6): a `string`-TYPED operand is
    // decided STATICALLY. `string` is sealed, so its runtime type is its static
    // type and `stringIsInstanceOf` is the whole answer — no descriptor walk
    // (the #1071 hazard: pre-fix `s is IShape` / `s is Dog` / `s is int` / even
    // `s is IEquatable<string>` fell through to emitIsA on the bare
    // `bz_string*` and SIGSEGV'd, because `mightHoldString` below only covers
    // Object/interface operands). A nullable `s: string?` is an instance only
    // when non-null (§12.7 — `null` is an instance of no type). `as` yields the
    // operand (a borrow, §17.4) on a match and `null` otherwise; a value target
    // (`s as int`) is never a match, so its `T?` is the all-zero null struct.
    // The narrowed-carrier shape does not reach here: a narrowed identifier
    // reports its DECLARED type (Object/interface) through operandStaticTy.
    // widen #4925 (§12.7, v0.307): the generic-carrier `v: T` AT A GENERIC
    // BODY SITE — `ctx_.exprType` reports the type parameter (it is the
    // DECLARED type of `v`), but the runtime value is whatever `T` was
    // substituted to at monomorphization. When `T = string`, the operand is a
    // bare `bz_string*`; the pre-fix code fell through to emitIsA, which walked
    // the string's `char* data` as a descriptor chain (SIGSEGV). Resolve
    // through `subst_.semaTypes()` so the static decision arm fires for
    // monomorphized carriers; the unspecialized-template path (an empty
    // substitution map) leaves `opTy` as the bare type parameter, which is
    // NOT a Primitive String and so still falls through to the #1071 guard
    // below (widened by #4925 to recognize a bare type-parameter placeholder).
    const sema::TypeRef* opTyRaw = operandStaticTy();
    // fix #5234 (§12.7 "Value-typed operands", v0.313): resolveTypeParamRef
    // returns the substitution's own TypeRef and so drops the operand's `?`
    // (`v: T?` at T=int resolved to plain `int`, though `obj` is the
    // `{i8, i32}` nullable carrier). Re-apply the nullable flag on a copy so
    // the nullable-value arm below sees `int?`, and the concrete-value arm
    // never wraps an already-nullable operand a second time.
    sema::TypeRef opTyNullableCopy;
    const sema::TypeRef* opTyResolved =
        (opTyRaw && opTyRaw->kind == sema::TypeRef::Kind::Named &&
         !opTyRaw->declaration && opTyRaw->genericArgs.empty())
            ? resolveTypeParamRef(opTyRaw)
            : opTyRaw;
    if (opTyResolved && opTyResolved != opTyRaw && opTyRaw->nullable &&
        !opTyResolved->nullable) {
        opTyNullableCopy = *opTyResolved;
        opTyNullableCopy.nullable = true;
        opTyResolved = &opTyNullableCopy;
    }
    if (opTyResolved && opTyResolved->kind == sema::TypeRef::Kind::Primitive &&
        opTyResolved->primitive == sema::PrimitiveType::String &&
        obj->getType()->isPointerTy() &&
        (te.op == "is" || te.op == "is not" || te.op == "as")) {
        const bool instance = stringIsInstanceOf(rt);
        llvm::Value* holds = builder_.getInt1(instance);
        // fix #6970 (§19.5, §19.3, v0.340): the `?` may sit on the operand
        // (`v: string?`) or on the substitution (`v: T` at T = string?), where
        // resolveTypeParamRef returns the substitution's own TypeRef and the
        // raw operand type carries no `?`. A bare type pattern matches only
        // non-null values (§19.5), and at a generic body the rules apply to
        // the substituted type (§19.3), so read the substitution's `?` too for
        // a NON-nullable target (`v is Object`, `v is string`). A nullable
        // target (`v is string?`) keeps its pre-#6970 answer: the spec does
        // not decide `null is T?` (spec-question #7032).
        const bool substNullable =
            opTyResolved->nullable && !(rt && rt->nullable);
        if (instance && (opTyRaw->nullable || substNullable))
            holds = builder_.CreateICmpNE(
                obj, llvm::ConstantPointerNull::get(ptrTy()), "is.str.nonnull");
        if (te.op == "is") return holds;
        if (te.op == "is not") return builder_.CreateXor(holds, builder_.getInt1(true));
        if (!instance && targetIsBoxableValue &&
            rt->kind != sema::TypeRef::Kind::Unit) {
            sema::TypeRef tmp = *rt;
            tmp.nullable = true;
            return llvm::Constant::getNullValue(nullableValueStructTy(&tmp));
        }
        if (!instance) return llvm::ConstantPointerNull::get(ptrTy());
        return opTyRaw->nullable
            ? builder_.CreateSelect(holds, obj,
                                    llvm::ConstantPointerNull::get(ptrTy()))
            : obj;
    }
    // narrow #5159 (§12.7 "Value-typed operands", v0.313): a CONCRETE
    // non-nullable VALUE-type operand — reached only through a generic
    // carrier's value substitution (`v: T` at T = int), since sema rejects the
    // written form (#5146) — tested by `is` / `is not` against `Object` or an
    // interface takes, allocating nothing, the answer the boxed value would
    // give: `Object` is always true for a value; an interface is true iff the
    // value's type conforms (§14.2). Primitives decide through
    // primitiveConformsToBuiltinInstanceIface (IEquatable<P> / IComparable<P>).
    // fix #5159 (§12.7 "Value-typed operands", v0.315): a record / enum / choice
    // against an interface also decides via argSatisfiesTypeBound, which performs
    // the BFS walk over baseTypes / baseTypeRefs (§14.2 conformance, with §12.9
    // variance). `as` is untouched (rejected at the instantiation site by #5146).
    // fix-forward #5234 (§12.7 "Value-typed operands", v0.313): a NULLABLE
    // value carrier (`v: T?` at T = int, the `{i8, T}` struct) takes the same
    // per-instantiation answer, "true exactly when `v` is non-null and `R` is
    // `Object` or an interface the boxed value converts to": the underlying
    // type's answer combined with the hasValue test. Before #5234 the operand
    // resolved without its `?` and rode this arm ignoring null.
    sema::TypeRef nullableUnderlying;
    const bool nullableCarrier =
        opTyResolved && opTyResolved->nullable &&
        isNullableValueTy(opTyResolved) && obj->getType()->isStructTy();
    if (nullableCarrier) {
        nullableUnderlying = *opTyResolved;
        nullableUnderlying.nullable = false;
    }
    const sema::TypeRef* valueOpTy =
        nullableCarrier ? &nullableUnderlying : opTyResolved;
    if ((te.op == "is" || te.op == "is not") && valueOpTy &&
        concreteValueTypeOperand(valueOpTy) &&
        !obj->getType()->isPointerTy() && isObjectOrInterfaceTarget(rt)) {
        bool answer = false;
        if (rt->kind == sema::TypeRef::Kind::Primitive) {
            answer = true;  // Object
        } else if (valueOpTy->kind == sema::TypeRef::Kind::Primitive) {
            answer = sema::primitiveConformsToBuiltinInstanceIface(
                         valueOpTy->primitive, rt->headName(),
                         rt->genericArgs) ==
                     sema::PrimBuiltinIfaceConformance::Conforms;
        } else if (valueOpTy->kind == sema::TypeRef::Kind::Named &&
                   valueOpTy->declaration) {
            // fix #5159 (§12.7, v0.315): a record / enum / choice carrier against
            // an interface — argSatisfiesTypeBound walks baseTypes (§14.2, with §12.9).
            answer = sema::argSatisfiesTypeBound(valueOpTy, rt, &ctx_);
        }
        llvm::Value* holds = builder_.getInt1(answer);
        // Per §12.9: by the variance of the interface it may still convert.
        if (llvm::GlobalVariable* record =
                answer ? nullptr
                       : variance_->targetRecord(
                             types_->substitute(rt, subst_.semaTypes()))) {
            holds = variance_->emitBoxConverts(valueOpTy, record);
            answer = true;
        }
        if (nullableCarrier && answer)  // per §12.7: null is an instance of no type
            holds = builder_.CreateAnd(holds, nullablePrimHasValue(obj));
        return te.op == "is" ? holds : builder_.CreateNot(holds);
    }
    // §8.6 / §12.7 (#417): `is string` / `as string`. A string stored in an
    // Object is a bare `bz_string*` with NO leading vtable/descriptor word, so
    // emitIsA's descriptor walk cannot run on it. Recognize it via
    // bz_obj_is_string, which tells a string (word 0 is `char* data`, not a
    // listed vtable) from a class/box (word 0 is a vtable) using the
    // module-global vtable table. Only an OBJECT operand reaches here as a
    // pointer; a string-typed operand `s is string` is constant-true and never
    // produces a TypeTest the front-end keeps. `as string` selects the operand
    // (already the bz_string*) or null.
    if (rt->kind == sema::TypeRef::Kind::Primitive &&
        rt->primitive == sema::PrimitiveType::String) {
        if (!obj->getType()->isPointerTy()) {
            if (operandIsReferenceLocation())
                reportDroppedTest("the operand did not lower to a reference");
            return nullptr;
        }
        auto* isStrFn = runtime_.declare("bz_obj_is_string", i32(), {ptrTy(), ptrTy()});
        llvm::Value* isStr = builder_.CreateCall(
            isStrFn, {obj, vtableTablePtr()}, "is.string");
        llvm::Value* isStrBit =
            builder_.CreateICmpNE(isStr, builder_.getInt32(0));
        if (te.op == "is") { releaseFreshBoxTemp(); return isStrBit; }
        if (te.op == "is not") {
            releaseFreshBoxTemp();
            return builder_.CreateXor(isStrBit, builder_.getInt1(true));
        }
        if (te.op == "as")
            // §17.4: `o as string` → the bz_string* on success, null otherwise.
            return builder_.CreateSelect(
                isStrBit, obj, llvm::ConstantPointerNull::get(ptrTy()));
        return nullptr;
    }
    // §8.6 / §12.7 (#417): `is Object` / `as Object`. Every non-null reference
    // is an Object (the universal root, §8.1). `o is Object` is true for any
    // non-null operand; `o as Object` is the operand itself (no downcast).
    if (rt->kind == sema::TypeRef::Kind::Primitive &&
        rt->primitive == sema::PrimitiveType::Object) {
        if (!obj->getType()->isPointerTy()) {
            if (operandIsReferenceLocation())
                reportDroppedTest("the operand did not lower to a reference");
            return nullptr;
        }
        llvm::Value* nonNull = builder_.CreateICmpNE(
            obj, llvm::ConstantPointerNull::get(ptrTy()), "is.object");
        if (te.op == "is") { releaseFreshBoxTemp(); return nonNull; }
        if (te.op == "is not") {
            releaseFreshBoxTemp();
            return builder_.CreateXor(nonNull, builder_.getInt1(true));
        }
        // `as Object` RETURNS the operand — no release (see releaseFreshBoxTemp).
        if (te.op == "as")
            return builder_.CreateSelect(
                nonNull, obj, llvm::ConstantPointerNull::get(ptrTy()));
        return nullptr;
    }
    // §12.7/§2.8.3 rule 4/§19.3 (#2012, per the #2069 ruling): at THIS monomorphization
    // the target's type-parameter argument may substitute to a runtime-erased
    // kind (a function type) whose descriptor key collapses onto a sibling
    // instantiation, so `o is Wrap<T>` (T=(int)->int) would match a
    // Wrap<(string)->string> value and `as` reinterpret it — REJECT (an
    // implementation-limitation diagnostic; lifts under #1939 reification). Return
    // a well-formed placeholder of the op's result type; the reported Error fails
    // the compile (Emitter::run → nullptr, #628 part 1).
    if (rejectCollapsedTypeTestTarget(rt, te.span.begin)) {
        if (te.op == "as") return llvm::ConstantPointerNull::get(ptrTy());
        return builder_.getInt1(false);
    }
    // §8.6 / §12.7: resolve the target's runtime descriptor. For a reference
    // type (class/interface) this is its descArray_; for a boxable VALUE type
    // (record/enum) or a value primitive it is the box descriptor built in
    // setupBoxDescriptors — this is what makes `o is Rect` / `o is int`
    // recognize a boxed value (findings 06/08/12/13).
    llvm::GlobalVariable* targetDesc = boxDescriptorFor(rt);
    // fix #8593 (§12.7, v0.357): a NULLABLE target tests as its underlying
    // type, so a nullable target with no descriptor of its own resolves the
    // UNDERLYING type's — the descriptor the box actually carries (§8.6's
    // nullable-value-type box vtable). This is a FALLBACK, not a rewrite:
    // `boxDescriptorFor(rt)` still wins whenever the nullable target has a
    // descriptor of its own (a nullable primitive keeps its `primBoxDesc_`
    // entry, a nullable record keeps its `descArray_` entry), so every other
    // target's descriptor — and therefore every other type test — is
    // unchanged.
    if (!targetDesc && rt->nullable)
        targetDesc = boxDescriptorFor(&rtBase);
    if (!targetDesc) {
        // Reference types declared inline still resolve via descArray_.
        if (rt->kind == sema::TypeRef::Kind::Named && rt->declaration) {
            auto dit = descArray_.find(rt->declaration);
            if (dit != descArray_.end()) targetDesc = dit->second;
        }
    }
    // #1843 (§12.7/§12.9): for a CONSTRUCTED generic class/interface target
    // (`is Box<int>`), resolve the per-monomorphization descriptor so the test
    // honors the type argument — the shared `descArray_[decl]` above is the
    // erased class tag and would match every instantiation (type confusion).
    if (llvm::GlobalVariable* pid = perInstDescriptorForTarget(rt))
        targetDesc = pid;
    // #596 / §21 / §12: built-in exception types (e.g. Exception,
    // ArgumentException) have no user TypeSymbol (declaration == nullptr),
    // so neither boxDescriptorFor nor the descArray_ lookup above resolves
    // them.  Fall back to builtinDesc_ via the type name so that `e is
    // Exception` and `e as Exception` work when `e`'s runtime type is a user
    // class that inherits Exception.
    //
    // fix #8256 (stdlib §7.1 / §7.4, spec §12.7, v0.355): the lookup is done
    // on the RESOLVED head (`rt->headName()`), not only on the SOURCE spelling
    // (`te.testType->name->parts.back()`). The two differ exactly where the
    // target is a TYPE PARAMETER that monomorphizes to a compiler-known I/O
    // class: `F<TextWriter>(o)` spells `T` at the source and `TextWriter` at
    // the instantiation, so the source-spelling lookup missed the descriptor
    // and the test was dropped (issue #8256's row 4, whose expected answer is
    // `True`).
    if (!targetDesc && rt->kind == sema::TypeRef::Kind::Named &&
        !rt->declaration && rt->genericArgs.empty()) {
        auto bit = builtinDesc_.find(std::string(rt->headName()));
        if (bit != builtinDesc_.end()) targetDesc = bit->second;
    }
    if (!targetDesc && te.testType && te.testType->name &&
            !te.testType->name->parts.empty()) {
        std::string tn(te.testType->name->parts.back());
        auto bit = builtinDesc_.find(tn);
        if (bit != builtinDesc_.end()) targetDesc = bit->second;
    }
    // fix #11371 (§12.7, v0.377; §8.6, v0.376): a BUILT-IN RECORD's box
    // carries the record's own RUNTIME TYPE IDENTITY (the box vtable's word
    // 0), so `o is ExceptionInfo` resolves the target the way `o is Point`
    // resolves a user record's. Before this the built-in records had no
    // descriptor at all, so the test found no target and was DROPPED (the
    // "failed to lower to a value" warning, #3079) — the same drop a built-in
    // record's `Object` surface had.
    //
    // `boxDescriptorFor` above already resolves it — it is the ONE place that
    // answers "what descriptor does this type's box carry", and the built-in
    // record's arm there mints the box vtable and hands out its word 0. So
    // there is no second lookup here: the identity a type test reads and the
    // identity the box bears are the SAME global by construction.
    //
    // narrow #4926 (§12.7 / §8.6 / §14, v0.307): a builtin GENERIC COLLECTION
    // target (Array<T>, LinkedList<T>, Dictionary<K,V>, Set<T>, ...) has no
    // runtime descriptor at all — these are sealed, non-boxed REFERENCE types
    // (§8.6: only a value type reaching an Object/interface location is
    // boxed), so none of boxDescriptorFor / descArray_ / builtinDesc_ above
    // ever resolves one for it. Pre-fix this fell straight through to the
    // `!targetDesc` bail below and silently answered `false` for EVERY case,
    // matched or not — issue #4926's repro (`e is Array<char>` / `o is
    // Array<char>` reading false always, no diagnostic at all).
    //
    // A subset of this IS decidable purely statically, at zero runtime cost,
    // by combining two invariants: these collection classes are SEALED (no
    // subclassing — a LinkedList<char> value can never also be an Array<char>
    // instance) and Bezel generics are INVARIANT (§14 — no covariance). So
    // when the OPERAND's static type is ITSELF a ground instance of a builtin
    // collection (no Object/bare-interface erasure standing between the
    // operand and its runtime value), the test is decided by comparing the
    // operand's own collection head + generic arguments against the target's:
    //   - different head (Array vs LinkedList vs Dictionary, ...) → always
    //     false, the backing structs are mutually exclusive and neither is a
    //     subtype of the other;
    //   - same head → true exactly when every generic argument is statically
    //     identical (builtinCollectionArgIdentical), false otherwise.
    //
    // This does NOT cover the issue's own headline repro shape — an Object or
    // a matching-element-type INTERFACE carrier (`e: IEnumerable<char> := a;
    // e is Array<char>`) erases exactly the information this needs: there is
    // no runtime tag on a bz_array_t/bz_llist_t/bz_dict_t recording which
    // concrete collection class produced it, and bz_obj_is_string (the only
    // existing "is this vtable-less object a string" signal, narrow #4858)
    // cannot further distinguish an array from a string within its
    // vtable-less bucket — that is #4885's own defect. Deciding THAT shape
    // needs a positive runtime collection-kind tag that does not exist yet
    // (filed as #5059, alongside #4885 for the string side). That shape keeps
    // falling through to the bail below, whose `concreteTarget` classification
    // is widened by this fix to recognize a constructed builtin-generic Named
    // target (arity > 0, no bare type-parameter argument left unsubstituted)
    // as concrete, so it now correctly WARNS ("dropped ... no runtime
    // descriptor") instead of the prior complete silence — a second,
    // independent silence bug stacked on #4926's, since the pre-fix
    // `concreteTarget` test excluded EVERY declaration-less Named target,
    // conflating the genuinely-dead bare-type-parameter shape (#490/#2775,
    // where a warning would fire on unspecialized-template code that never
    // runs) with this reachable, executed one.
    auto isBareTypeParamArg = [](const sema::TypeRef* a) {
        return a && a->kind == sema::TypeRef::Kind::Named && !a->declaration &&
               a->genericArgs.empty();
    };
    const bool targetIsBuiltinCollection =
        rt->kind == sema::TypeRef::Kind::Named && !rt->declaration &&
        !rt->genericArgs.empty() &&
        (isCollectionTypeName(rt) || isLinkedListTypeName(rt) ||
         isDictTypeName(rt));
    bool targetArgsConcrete = targetIsBuiltinCollection;
    for (auto* a : rt->genericArgs)
        if (isBareTypeParamArg(a)) { targetArgsConcrete = false; break; }
    if (!targetDesc && targetArgsConcrete && obj->getType()->isPointerTy()) {
        const sema::TypeRef* operandTy = operandStaticTy();
        const sema::TypeRef* opConcrete =
            (operandTy && operandTy->kind == sema::TypeRef::Kind::Named &&
             !operandTy->declaration && operandTy->genericArgs.empty())
                ? resolveTypeParamRef(operandTy)
                : operandTy;
        bool opArgsConcrete = opConcrete != nullptr;
        if (opConcrete)
            for (auto* a : opConcrete->genericArgs)
                if (isBareTypeParamArg(a)) { opArgsConcrete = false; break; }
        if (opArgsConcrete && opConcrete->kind == sema::TypeRef::Kind::Named &&
            !opConcrete->declaration && !opConcrete->genericArgs.empty() &&
            (isCollectionTypeName(opConcrete) ||
             isLinkedListTypeName(opConcrete) || isDictTypeName(opConcrete))) {
            bool sameTy =
                opConcrete->headName() == rt->headName() &&
                opConcrete->genericArgs.size() == rt->genericArgs.size();
            for (size_t i = 0; sameTy && i < rt->genericArgs.size(); ++i)
                sameTy = builtinCollectionArgIdentical(opConcrete->genericArgs[i],
                                                        rt->genericArgs[i]);
            // §12.7: null is an instance of no type, even at a matching
            // static type (`Array<char>?` holding null is not "an
            // Array<char>").
            llvm::Value* nonNull = builder_.CreateICmpNE(
                obj, llvm::ConstantPointerNull::get(ptrTy()), "is.coll.nonnull");
            llvm::Value* holds = sameTy ? nonNull : builder_.getInt1(false);
            if (te.op == "is") { releaseFreshBoxTemp(); return holds; }
            if (te.op == "is not") {
                releaseFreshBoxTemp();
                return builder_.CreateXor(holds, builder_.getInt1(true));
            }
            if (te.op == "as") {
                // §17.4: a reference-type target's `as` yields the operand
                // itself on a match (no unboxing — Array<T> is never boxed)
                // or null otherwise, exactly like the Object/interface
                // reference-target arm further below.
                if (!sameTy) return llvm::ConstantPointerNull::get(ptrTy());
                return builder_.CreateSelect(
                    holds, obj, llvm::ConstantPointerNull::get(ptrTy()));
            }
            return nullptr;
        }
        // narrow #4926 (§12.7 / §14 / §12.9, v0.307), Case B: the operand is
        // erased to a single-element-type-parameter builtin INTERFACE whose
        // OWN generic argument is statically KNOWN, and the argument
        // mismatches the target's. Bezel CLASSES/RECORDS are invariant
        // (§14), but INTERFACES may be independently marked variant (§12.9:
        // "Variance attaches to interface and function-type parameters
        // only"). The stdlib declares `IEnumerable<out T>`,
        // `IReadOnlyCollection<out T>` and `IReadOnlyList<out T>` COVARIANT
        // (§12.9's own worked example: "`IEnumerable<Dog>` is assignable to
        // `IEnumerable<Animal>`") — so a mismatched argument on ONE OF THOSE
        // proves nothing: `v: IEnumerable<Animal> := (an Array<Dog>)` is a
        // legal covariant assignment, so `v is Array<Dog>` is actually TRUE
        // despite the argument "mismatch" (Animal vs Dog). Narrow #5077
        // (reviewer-caught) is exactly this: the original version of this
        // branch folded those three covariant interfaces in via
        // isListInterfaceName / isCollectionInterfaceName and answered a
        // confident, undiagnosed `false` — worse than the pre-#4926 silent
        // drop, because it pre-empted the #2775 "dropped" warning the
        // widened `concreteTarget` bail below would otherwise emit for this
        // still-genuinely-ambiguous shape.
        //
        // This branch is therefore restricted to the interfaces stdlib
        // declares INVARIANT — `ICollection<T>`, `IList<T>`,
        // `IOwningCollection<T>`, `IOwningList<T>`, `IOwningEnumerable<T>`
        // (verified against Bezel_Standard_Library.md: none of the five
        // carries `out`/`in`) — where Bezel's ordinary invariance holds and
        // a mismatched argument genuinely rules out every possible backing
        // (NOT IEquatable<T>/IComparable<T> either, which state a relation
        // about a T rather than "holds elements of type T" and are exactly
        // the shape #4909 warns is unsound to fold in here). The three
        // covariant interfaces, and a MATCHING argument on any of these five,
        // fall through unconditionally to the bail below, unresolved, same
        // as before.
        else if (opArgsConcrete && opConcrete->kind == sema::TypeRef::Kind::Named &&
                 !opConcrete->declaration && opConcrete->genericArgs.size() == 1 &&
                 rt->genericArgs.size() == 1 &&
                 (opConcrete->headName() == "ICollection" ||
                  opConcrete->headName() == "IList" ||
                  opConcrete->headName() == "IOwningCollection" ||
                  opConcrete->headName() == "IOwningList" ||
                  opConcrete->headName() == "IOwningEnumerable") &&
                 !builtinCollectionArgIdentical(opConcrete->genericArgs[0],
                                                 rt->genericArgs[0])) {
            if (te.op == "is") { releaseFreshBoxTemp(); return builder_.getInt1(false); }
            if (te.op == "is not") {
                releaseFreshBoxTemp();
                return builder_.getInt1(true);
            }
            if (te.op == "as") return llvm::ConstantPointerNull::get(ptrTy());
            return nullptr;
        }
    }
    // narrow #6755 (§12.7 / §17.4 / §8.6, v0.339): a NON-GENERIC vtable-less
    // builtin class target (StringBuilder, Random, Stopwatch, Mutex, ...). Like
    // the collections above these are sealed, non-boxed, and carry no runtime
    // descriptor, so every such test used to bail silently (`o is Random` on a
    // `Random`-typed `o` degraded to #3079's "argument failed to lower"). When
    // the OPERAND's own static type is ITSELF such a builtin the answer is
    // static: sealed means the runtime type is the static type, so a match
    // needs the same head and a non-null value (§12.7: null is an instance of
    // no type). An Object/interface carrier erases the head and there is no
    // runtime tag to read (the #5059/#4885 gap), so that shape still falls
    // through to the bail below -- the issue's headline repro, kept open.
    if (!targetDesc && obj->getType()->isPointerTy() &&
        rt->kind == sema::TypeRef::Kind::Named && !rt->declaration &&
        rt->genericArgs.empty() &&
        vtablelessBuiltinReleaseIsKnown(rt->headName())) {
        const sema::TypeRef* operandTy = operandStaticTy();
        if (operandTy && operandTy->kind == sema::TypeRef::Kind::Named &&
            !operandTy->declaration && operandTy->genericArgs.empty() &&
            vtablelessBuiltinReleaseIsKnown(operandTy->headName())) {
            const bool sameTy = operandTy->headName() == rt->headName();
            llvm::Value* nonNull = builder_.CreateICmpNE(
                obj, llvm::ConstantPointerNull::get(ptrTy()),
                "is.vtless.nonnull");
            llvm::Value* holds = sameTy ? nonNull : builder_.getInt1(false);
            if (te.op == "is") { releaseFreshBoxTemp(); return holds; }
            if (te.op == "is not") {
                releaseFreshBoxTemp();
                return builder_.CreateXor(holds, builder_.getInt1(true));
            }
            if (te.op == "as") {
                if (!sameTy) return llvm::ConstantPointerNull::get(ptrTy());
                return builder_.CreateSelect(
                    holds, obj, llvm::ConstantPointerNull::get(ptrTy()));
            }
        }
    }
    // fix #7870 (§12.7 / §30.3 / §30.4, v0.353): `t is Task` over a
    // `Task<string>` must be TRUE — §30.3 declares `public class Task<T>: Task`
    // and `public class OwningTask<T>: Task where T: class`, so EVERY
    // Task-family value IS a `Task`.
    //
    // THE DEFECT. A task has no runtime type tag: a `bz_task_t*` is a runtime
    // struct with no Bezel vtable at word 0, so `boxDescriptorFor` /
    // `descArray_` / `builtinDesc_` all miss and the test reached the
    // `!targetDesc` bail at the end of this function, which REPORTED it
    // ("#8000") and DROPPED it. The drop is not a wrong `false` — the
    // enclosing statement emitted NOTHING at all:
    //
    //     probe: using var t := S();  Console.WriteLine((t is Task).ToString());
    //     warning: internal: this type test was DROPPED and reads as false …
    //              — #8000
    //     warning: internal: the argument of this `Console.WriteLine` failed
    //              to lower to a value, so the whole statement emits nothing
    //              — #3079
    //
    // MEASURED PRE-FIX (base c05c35bf): the program printed NOTHING (not
    // even "False") and exited 0 — the silent-wrong-value shape. The same
    // held for `is Task<string>`, `is Task<int>`, `is Task?` and `is not
    // Task` over the same `Task<string>`.
    //
    // THE DECISION. §12.7: "A test naming the operand's own type is admitted:
    // statically true", and the operand's static type here is a Task-family
    // type, so the test is decidable WITHOUT a runtime tag:
    //   * the target is the BASE class `Task` (no type argument) ⇒ EVERY
    //     Task-family value matches (§30.3's three declarations all derive
    //     from `Task`);
    //   * the target is `Task<X>` / `OwningTask<X>` ⇒ the operand matches
    //     iff it is the SAME instantiation: `Task<X>` is a `Task<X>` and not a
    //     `Task<Y>` (Y ≠ X), and an `OwningTask<X>` derives from `Task`, NOT
    //     from `Task<X>`;
    //   * a NULL operand answers FALSE — §12.7: the answer is "`false` at
    //     `null`", "a type test matching no absent value"; §19.5 ("Type-pattern
    //     matching never matches `null`") states the same rule for the
    //     type-test family ("as `x is T?` answers as `x is T` does").
    // A nullable TARGET tests as its underlying type (§12.7: "`x is T?` has
    // the answer of `x is T`"), so `is Task?` answers as `is Task`.
    //
    // NOT DECIDABLE, and deliberately left to the drop below: an operand
    // whose static type is the NON-generic `Task` tested against `Task<X>` —
    // its runtime type may be a `Task<X>` (an `as` narrowing keeps the value
    // and erases the head), so the answer depends on the runtime type and
    // this arm must not claim it.
    if (obj && obj->getType()->isPointerTy() &&
        rt->kind == sema::TypeRef::Kind::Named && isTaskTypeName(rt)) {
        const sema::TypeRef* operandTy = opTyResolved;
        if (operandTy && operandTy->kind == sema::TypeRef::Kind::Named &&
            isTaskTypeName(operandTy)) {
            const bool targetIsBaseTask =
                rt->headName() == "Task" && rt->genericArgs.empty();
            // A DECIDABLE test: either the target is the base class, or both
            // sides name a single type argument (so the instantiations can be
            // compared). Anything else (a non-generic operand against a
            // generic target) is left to the drop below.
            const bool comparable =
                targetIsBaseTask ||
                (rt->genericArgs.size() == 1 &&
                 operandTy->genericArgs.size() == 1);
            if (comparable) {
                bool sameInstantiation = false;
                if (targetIsBaseTask) {
                    sameInstantiation = true;
                } else if (rt->headName() == operandTy->headName()) {
                    sameInstantiation =
                        type_identity::typeRefIdentityKey(rt->genericArgs[0]) ==
                        type_identity::typeRefIdentityKey(operandTy->genericArgs[0]);
                }
                llvm::Value* nonNull = builder_.CreateICmpNE(
                    obj, llvm::ConstantPointerNull::get(ptrTy()),
                    "is.task.nonnull");
                llvm::Value* holds = sameInstantiation
                    ? nonNull : builder_.getInt1(false);
                if (te.op == "is") { releaseFreshBoxTemp(); return holds; }
                if (te.op == "is not") {
                    releaseFreshBoxTemp();
                    return builder_.CreateXor(holds, builder_.getInt1(true));
                }
                // `as` is DELIBERATELY NOT decided here. The `as` lowering for
                // a Task-family target is NOT this commit's business: the
                // `as` RESULT local is a SECOND owner of the task frame, and
                // `Emitter::taskLocalInitializerIsBorrowSource` recognises
                // only an IdentifierExpr / MemberAccessExpr /
                // NullCondMemberExpr / IndexExpr initializer — NOT the `as`
                // expression — so an `as` result local registers its OWN
                // scope-end `bz_task_fire_and_forget` on the SAME
                // `bz_task_t*` the source local disposes. The second disposal
                // blocks forever inside `bz_task_is_error` (MEASURED by the
                // R38 reviewer: the program printed "got a" and then NEVER
                // exited — `timeout 15` → exit 124). So the `as` arm that
                // the reviewed commit added here is REMOVED, and the `as`
                // shape keeps its PRE-EXISTING degradation (the
                // `!targetDesc` drop below, reported as #8000 / #2434) —
                // tracked separately by #8000 part (b) (the vtable-less
                // built-in classes that still have no runtime word-0
                // descriptor) and #7923 (the double-disposal family).
                //
                // So for `as` this arm DECIDES nothing and falls through to the
                // `!targetDesc` bail exactly as it did before this commit —
                // the object file this commit emits for an `as` program is
                // BYTE-IDENTICAL to the parent's (MEASURED), because the
                // `nonNull` comparison above, unused on this path, is
                // dropped by instruction selection.
            }
        }
    }
    // fix #6776 (§8.2 / §12.7 / stdlib §3.1, v0.340): a vtable-less built-in
    // at an Object / interface location now carries a runtime type tag (word 0
    // is one of the runtime-owned vtables, see bz_obj_is_string), so a test
    // against one of those types is decidable here instead of falling to the
    // #2775 "dropped" bail below.
    //  (a) the NON-generic StringBuilder / Mutex: their descriptor is the
    //      runtime's (`bz_sb_desc` / `bz_mutex_desc`); the ordinary,
    //      string-guarded emitIsA walk below compares it by address.
    //  (b) an array-backed GENERIC built-in (Array<Dog>, OwningArray<T> …)
    //      with concrete arguments: compare the per-instantiation descriptor
    //      codegen stamped at construction (bz_array_inst_desc, null for a
    //      non-array, a StringBuilder, a string, a class instance and an
    //      unstamped runtime-produced array) against this module's own copy
    //      — the LinkOnceODR symbols fold to one address at link time. This
    //      is the arm that answers #4926's Object carrier (`o: Object := a;
    //      o is Array<char>`).
    //  Both arms are confined to an operand whose static type is `Object` or
    //  a bare type parameter: those hold the built-in ITSELF (§3.1 / §5.1,
    //  representation-preserving). An INTERFACE-typed operand (`e:
    //  IEnumerable<char> := a`) holds the caller-materialised adapter object
    //  instead (MEASURED: `(o1: Object := a).Equals(o2: Object := e)` is
    //  false), whose tag is not the array's, so for it the #2775 "dropped"
    //  bail below stays — a diagnosed drop, not a confident wrong `false`
    //  (the #5077 lesson; tests/lit/type_test_covariant_interface_carrier_warns_5077.bzl).
    const bool operandHoldsValueItself = [&] {
        const sema::TypeRef* opTy = resolveTypeParamRef(operandStaticTy());
        if (!opTy) return false;
        if (opTy->kind == sema::TypeRef::Kind::Primitive)
            return opTy->primitive == sema::PrimitiveType::Object;
        return opTy->kind == sema::TypeRef::Kind::Named && !opTy->declaration &&
               opTy->genericArgs.empty() &&
               !isBuiltinTypeRefName(opTy->headName());  // a still-bare T
    }();
    //  The target is a vtable-less built-in when it has no declaration, or a
    //  builtinClassSym one (null decl, no module: FrozenArray<T>, #3249).
    const bool targetIsVtablelessBuiltin =
        rt->kind == sema::TypeRef::Kind::Named &&
        (!rt->declaration ||
         (!rt->declaration->decl && rt->declaration->moduleName.empty()));
    if (!targetDesc && operandHoldsValueItself && obj->getType()->isPointerTy() &&
        targetIsVtablelessBuiltin) {
        if (rt->genericArgs.empty()) {
            targetDesc = runtimeBuiltinDescriptorFor(builtinTypeName(rt));
        } else if (targetArgsConcrete &&
                   common::isArrayBackedCollectionName(builtinTypeName(rt))) {
            if (llvm::GlobalVariable* inst = builtinInstanceDescriptorFor(rt)) {
                llvm::Value* hit = builder_.CreateICmpEQ(
                    builder_.CreateCall(
                        runtime_.declare("bz_array_inst_desc", ptrTy(), {ptrTy()}),
                        {obj}, "is.arrdesc"),
                    inst, "is.arrinst");
                if (te.op == "is") { releaseFreshBoxTemp(); return hit; }
                if (te.op == "is not") {
                    releaseFreshBoxTemp();
                    return builder_.CreateXor(hit, builder_.getInt1(true));
                }
                if (te.op == "as")
                    return builder_.CreateSelect(
                        hit, obj, llvm::ConstantPointerNull::get(ptrTy()),
                        "as.arrinst");
            }
        }
    }
    // fix #10759 (§12.7 / §17.4, v0.361): a stdlib VALUE BUILTIN operand —
    // in EITHER form (the nullable form counts: §12.7's "or, over the nullable
    // form, the null test") — whose test is decided by the arms below.
    //
    // A stdlib VALUE BUILTIN is a value type whatever shape it reaches the
    // compiler in, and the SPAN VIEWS (§4.14 / §4.15) are the ones that reach
    // it DECLARATION-LESS (they resolve to a declaration-less Named ref —
    // `sema/SpanFamily.hpp`: "each resolves to a declaration-less Named
    // TypeRef") — so `concreteValueTypeOperand` declines them (a Named ref
    // needs a `declaration`) and `valueBuiltinName` declines them too (it is
    // the BOX-key set, which deliberately EXCLUDES the span family: a span
    // boxes into IReadOnlySpan<T> (§4.16) through its own vtable, so a box
    // key would route its box lookup to a missing `primBoxDesc_` entry and
    // silently break boxing).
    //
    // The admission therefore reads the SEMANTIC discriminator — the one
    // sema's own-type rule (#5175 / #10738) reads — so codegen and sema agree
    // on which types are value builtins. A TYPE PARAMETER named after a
    // built-in (`class Box<ArraySpan>`) is excluded by the resolver's own
    // record (`isResolvedTypeParam`), exactly as #10738 excludes it in sema.
    //
    // Computed HERE (not at the arm) because the `!targetDesc` bail further
    // down needs it too — see that bail's own comment. `valueBuiltinOperand`
    // is the ADMISSION of the concrete-value arm (the NON-nullable form); the
    // bail needs the wider form, because a NULLABLE value-builtin operand is
    // decided by the nullable-value arm.
    const bool valueBuiltinOperandAnyForm =
        opTyResolved && opTyResolved->kind == sema::TypeRef::Kind::Named &&
        (valueBuiltinName(opTyResolved) != nullptr ||
         (sema::isStdlibValueBuiltinType(opTyResolved) &&
          !opTyResolved->isResolvedTypeParam()));
    const bool valueBuiltinOperand =
        valueBuiltinOperandAnyForm && !opTyResolved->nullable;
    // fix #10759 (§12.7 / §17.4, v0.361): the SPAN VIEWS (§4.14 / §4.15) and
    // the other non-boxable stdlib VALUE BUILTINS have NO runtime descriptor —
    // they are not boxed into an Object box, and they are not reference types,
    // so they carry no runtime tag (§8.2: a value's runtime type IS its static
    // type) — so the `!targetDesc` bail below fired for them. But a test over
    // a VALUE operand of that type is DECIDABLE STATICALLY (§12.7: "A test
    // naming the operand's own type is admitted: statically true"), by the
    // arms further down — so the bail must not fire for that shape. Before
    // this, the test was dropped SILENTLY (a declaration-less target is not
    // `concreteTarget`, so not even a diagnostic was emitted) and the whole
    // statement emitted nothing (#3079).
    //
    // The operand must have lowered to a VALUE (a non-pointer): the
    // descriptor machinery is the REFERENCE-type path, and a pointer operand
    // over a vtable-less built-in class keeps its own drop (#8000) — this bail
    // is not that shape's.
    const bool valueOperandDecidesItself =
        obj && !obj->getType()->isPointerTy() && valueBuiltinOperandAnyForm;
    if (!targetDesc && !valueOperandDecidesItself) {
        // #2775: a CONCRETE target with no runtime descriptor means the
        // compiler has no runtime tag for it — an internal limitation, not a
        // program error. Measured live when this guard landed: `var o: Object
        // := 12.5m; o is decimal` and `var o: Object := ia; o is [3]int` both
        // compiled clean and answered false, because neither `decimal` nor an
        // inline array is boxed although §8.6 requires both.
        const bool concreteTarget =
            rt->kind == sema::TypeRef::Kind::Primitive ||
            rt->kind == sema::TypeRef::Kind::Unit ||
            rt->kind == sema::TypeRef::Kind::InlineArray ||
            (rt->kind == sema::TypeRef::Kind::Named && rt->declaration) ||
            targetArgsConcrete;  // narrow #4926 — see the header above
        // fix #8000 (§12.7 / §19.3 / §8.2, v0.350): the OTHER unanswerable
        // shape — a declaration-less BUILT-IN CLASS target. `concreteTarget`
        // admits a Named target only when it carries a user `declaration` (or
        // is a constructed builtin-generic with concrete arguments), so a
        // BUILT-IN CLASS — `Stopwatch`, `FileStream`, `Random`, `TaskScope`,
        // `Lock`, `Semaphore`, `SemaphoreToken`, … — fell through the bail
        // SILENTLY: the test was dropped, `lowerIf` branched PAST the body,
        // and the controlled block never ran with NO diagnostic at all.
        //
        // §12.7 (v0.350): "`is T` tests whether a value is an instance of `T`
        // and produces `bool`." §19.3 (v0.350) is the type-pattern rule that
        // a type test must be ANSWERABLE at run time. A vtable-less built-in
        // class has no runtime type tag (its runtime value is a plain C
        // struct — `common::isVtableLessBuiltinClassName`'s contract — so
        // word 0 is DATA, not a vtable), so behind an `Object`/interface
        // erasure the runtime cannot answer the test. That is a COMPILER
        // limitation, not a program error, so the answer is a diagnostic
        // (#2775's rule: "every producer that can return null for a condition
        // expression must report its own diagnostic before doing so"), not a
        // silent constant-`false`.
        //
        // THE PREDICATE. `common::isVtableLessBuiltinClassName` is the
        // registry's own name for "the reserved built-in CLASSES" (every
        // reserved built-in name that is not an interface head), and it is
        // exactly the population whose runtime value carries NO Bezel vtable
        // at word 0 — the population `emitIsA` cannot walk. It is CONJOINED
        // with `common::isHeapPointerReferenceBuiltin` because the registry
        // DERIVES "a vtable-less built-in class" as "reserved minus the
        // interface heads", which also sweeps in the reserved VALUE builtins
        // (`DateTime`, `TimeSpan`, `Guid`, `IntPtr`, `ReadOnlyStringSpan`, …)
        // — those are RECORDS, not classes, and their runtime value is a
        // value, not a heap reference. The five boxable ones (`DateTime` /
        // `TimeSpan` / `DateOnly` / `TimeOnly` / `Guid`) never reach this bail
        // at all — §8.6 boxes them and `boxDescriptorFor` resolves the box
        // descriptor — but a NON-boxable value builtin (`ReadOnlyStringSpan`,
        // `IntPtr`) does, and calling it a "class" would be wrong: its defect
        // is the missing §8.6 BOX, not a missing type tag.
        //
        // The three exclusions that remain:
        //   * a BARE TYPE PARAMETER (`v is T` in an unspecialized generic
        //     body) is not a reserved name, so it is excluded — warning there
        //     would fire on code that never runs (#490 / #2775's own
        //     exclusion);
        //   * a CONSTRUCTED builtin-generic target (`o is Array<Dog>`) is
        //     excluded by the `genericArgs.empty()` clause: its own
        //     `concreteTarget` arm above already reports it when its
        //     arguments are concrete (narrow #4926), and when they are not
        //     (a still-open type parameter) the target is the dead
        //     bare-type-parameter shape;
        //   * a builtin INTERFACE head (`IDisposable`, `IEnumerable<char>`)
        //     is excluded by the registry derivation: an interface test is
        //     answered through the class's interface MAP, not through a
        //     descriptor chain, so it is a different (still open) question.
        const std::string_view builtinClassName = builtinTypeName(rt);
        const bool builtinClassTarget =
            targetIsVtablelessBuiltin && rt->genericArgs.empty() &&
            !builtinClassName.empty() &&
            common::isVtableLessBuiltinClassName(builtinClassName) &&
            common::isHeapPointerReferenceBuiltin(builtinClassName);
        if (concreteTarget)
            reportDroppedTest("no runtime descriptor resolved for the target "
                              "type");
        else if (builtinClassTarget)
            reportDroppedClassTest(builtinClassName);
        return nullptr;
    }
    // fix #7645 (spec §12.7 / §7.2, stdlib §2.5–§2.6, v0.361): the IDENTITY of
    // a VALUE-BUILTIN type ref (DateTime / TimeSpan / DateOnly / TimeOnly /
    // Guid — §2.5–§2.6), for the static type-test decisions below.
    //
    // THE DEFECT. `staticTypeIdentical` (LlvmBackend_impl.hpp) compares two
    // Named type refs by their `declaration`, and a value-builtin written as an
    // ANNOTATION resolves to a DECLARATION-LESS Named ref (the head name
    // "Guid", `declaration == nullptr` — the same shape a bare type PARAMETER
    // takes). So `staticTypeIdentical(Guid, Guid)` answered FALSE: two
    // spellings of ONE type compared unequal, and both static type-test
    // decisions were wrong:
    //   * the nullable-value arm below (`x is T` over a `T?` carrier) took
    //     `typesMatch = false` and answered `false` — so `g is Guid` over a
    //     non-null `Guid?` was FALSE (issue #7645), where §12.7 says "a test
    //     naming the operand's own type is admitted: statically true … or,
    //     over the nullable form, the null test";
    //   * the concrete-value arm below could not even be REACHED for such an
    //     operand (`concreteValueTypeOperand` requires a `declaration` for a
    //     Named ref, which an annotated value-builtin does not have), so the
    //     test was DROPPED and read as `false` — the same answer, one arm
    //     further down.
    //
    // THE FIX. Compare the two by the value-builtin NAME they denote.
    // `valueBuiltinName` resolves that name across all THREE shapes a
    // value-builtin takes (the builtinClassSym declaration, the
    // declaration-less annotation and the imported form) and IGNORING
    // nullability — §12.7: "a nullable target tests as its underlying type".
    // Every other shape is still decided by `staticTypeIdentical`, unchanged.
    //
    // fix #10759 (§12.7 / §17.4, v0.361): the stdlib VALUE BUILTINS the
    // BOX-key set EXCLUDES — the SPAN VIEWS (§4.14 / §4.15) — are RECORDS,
    // so they are value types, and §12.7 admits a test naming the operand's
    // own type ("statically true"). Their identity is the HEAD NAME plus the
    // TYPE ARGUMENTS: the DECLARATION cannot decide it (a span view resolves
    // to a declaration-less Named ref — `sema/SpanFamily.hpp`: "each resolves
    // to a declaration-less Named TypeRef"), and neither can the BOX key (the
    // span family is deliberately NOT a box key: a span boxes into
    // IReadOnlySpan<T> (§4.16) through its own vtable, so a box key would
    // route its box lookup to a missing `primBoxDesc_` entry).
    //
    // The relation is `builtinCollectionArgIdentical`'s — the one the builtin
    // COLLECTION sibling path above already uses, and the one sema's own-type
    // rule uses (`sameValueBuiltin10738` of #5175 / #10738) — so codegen and
    // sema agree on what "its own type" means. §12.7: "a nullable target
    // tests as its underlying type: `x is T?` has the answer of `x is T`", so
    // the nullability is stripped from both sides first (the two disjuncts
    // above are nullability-blind too: `staticTypeIdentical` and
    // `valueBuiltinName` both ignore it).
    auto sameValueType = [&](const sema::TypeRef* a, const sema::TypeRef* b) {
        if (staticTypeIdentical(a, b)) return true;
        if (!a || !b) return false;
        if (a->kind != sema::TypeRef::Kind::Named ||
            b->kind != sema::TypeRef::Kind::Named)
            return false;
        const char* na = valueBuiltinName(a);
        const char* nb = valueBuiltinName(b);
        if (na && nb && std::string_view(na) == std::string_view(nb)) return true;
        sema::TypeRef an = *a;
        sema::TypeRef bn = *b;
        an.nullable = false;
        bn.nullable = false;
        return builtinCollectionArgIdentical(&an, &bn);
    };
    // §12.7 / §7 / issues #447 + #448: a nullable VALUE type operand is a
    // tagged {i8 hasValue; T value} struct, NOT a pointer. emitIsA walks a
    // vtable descriptor chain and requires a pointer operand; calling it on a
    // struct produces illegal IR (SIGILL). For `x is T` where x: T? the
    // semantics per §12.7 reduce to "is the value present?" — i.e. hasValue.
    // Handle the three nullable-value subtypes (prim/enum/record) together:
    // the operand type is the scrutinee's TypeRef, obtained from sema.
    if (!obj->getType()->isPointerTy()) {
        // Only the nullable-VALUE-type struct case is handled here (nullable
        // CLASS types lower to ptr and never reach this branch).
        // fix #4812 (§12.7, v0.307): use `opTyResolved` — the same
        // subst_.semaTypes()-resolved type widen #4925 computed above for
        // the string arm — rather than a fresh raw `operandStaticTy()`. A
        // bare type-parameter operand (`v: T`) at a monomorphized site (e.g.
        // `T = int`) lowers `obj` to the SUBSTITUTED concrete value (a plain
        // i32, not a box), but the raw declared type is still `T`
        // (Named, no declaration) — `concreteValueTypeOperand` below
        // deliberately excludes that shape (#3120's own comment: "a bare
        // type parameter … the unspecialized generic-template body that is
        // never executed"), so pre-fix `v is int` / `v as int?` fell through
        // this whole branch unresolved for every non-string, non-Object
        // substitution and was silently dropped or misdirected to the
        // reference-location diagnostics below. Resolving through
        // `subst_.semaTypes()` first makes the static-decision arm fire for
        // ANY monomorphized concrete substitution, matching what #4925
        // already did for `T = string`.
        const sema::TypeRef* operandTy = opTyResolved;  // fix #3090 / #4812
        if (operandTy && isNullableValueTy(operandTy) &&
            obj->getType()->isStructTy()) {
            // fix #5195 (§12.7/§19.3, v0.312/#5170 correction): the
            // hasValue branch was returning true for ANY non-null nullable
            // value, but §12.7 requires false when the target is a different
            // type. Compare the underlying non-nullable types: if identical
            // to the target, the test answer is hasValue (true = present =
            // match); if different, the answer is false (different types can
            // never match). Also gates the bare type-parameter nullable
            // carrier (`v: T?` at T=int) so only int? is int returns true,
            // while int? is long returns false.
            sema::TypeRef underlying = *operandTy;
            underlying.nullable = false;
            // fix #7645 (§12.7): the identity of the carrier's underlying type
            // with the tested type — `sameValueType` adds the value-BUILTIN
            // name to `staticTypeIdentical`'s decision (a `Guid` annotation is
            // a DECLARATION-LESS Named ref, so the two spellings of one type
            // compared unequal).
            const bool typesMatch = sameValueType(&underlying, rt);
            llvm::Value* hasVal = nullablePrimHasValue(obj);  // i1
            if (te.op == "is") {
                return typesMatch ? hasVal : builder_.getInt1(false);
            }
            if (te.op == "is not") {
                return typesMatch ? builder_.CreateNot(hasVal)
                                 : builder_.getInt1(true);
            }
            // fix #5222 (§12.7 "Value-typed operands", v0.313): `p as T` over
            // a nullable value operand `p: T?` naming its own underlying type
            // (or its own nullable form `as T?`) is the operand itself — the
            // value wrapped as `T?`, null when `p` is null. A different value
            // type is rejected by sema; the mismatch arm is the all-zero null.
            if (te.op == "as") {
                sema::TypeRef target = *rt;
                target.nullable = false;
                if (typesMatch || staticTypeIdentical(&underlying, &target))
                    return obj;
                sema::TypeRef nullableRt = target;
                nullableRt.nullable = true;
                return nullableValueNull(&nullableRt);
            }
        }
        // fix #3120 (§12.7 / §8.6 / §17.4, v0.252): a CONCRETE non-nullable
        // VALUE-type operand (a primitive / record / enum / value-builtin /
        // inline array / unit whose sema type is not a type parameter) lowers
        // here to a non-pointer value. There is no runtime tag to consult — a
        // non-boxed value type has exactly one static type — so the test is
        // decided STATICALLY at the operand's declared type: target type
        // identical to the operand type → `true`; otherwise → `false`. §12.7:
        // "`is T` tests whether a value is an instance of `T`", and a `Pt` is
        // an instance of `Pt`. The `concreteValueTypeOperand` predicate
        // excludes the generic-template shape (operand type is a bare type
        // parameter — Named with declaration == nullptr, the #490 / #2775
        // unspecialized body that is never executed) so a type-parameter
        // operand keeps its pre-#3120 silent-drop and `reportDroppedTest`
        // still gates on the reference-location shape.
        // fix #7645 (§12.7, stdlib §2.5–§2.6): a value-BUILTIN operand is a
        // CONCRETE value type too — and `concreteValueTypeOperand` cannot
        // admit it, because it requires a `declaration` for a Named ref and an
        // ANNOTATED value-builtin has none. The arm is therefore entered for
        // it here, and the identity it decides is the value-builtin NAME (the
        // `sameValueType` relation above), so `g is Guid` over a `Guid` is the
        // §12.7 "statically true" answer instead of a DROPPED test that reads
        // as `false`.
        // fix #10759 (§12.7 / §17.4, v0.361): the same arm now also admits the
        // stdlib VALUE BUILTINS the BOX-key set excludes — the SPAN VIEWS
        // (§4.14 / §4.15) among them — so `s is ArraySpan<int>` over an
        // `ArraySpan<int>` is the §12.7 "statically true" answer instead of a
        // DROPPED test that made the whole statement emit nothing (#3079).
        // `valueBuiltinOperand` is the admission, computed above the
        // `!targetDesc` bail (which needs it too — see its own comment).
        if (operandTy && (concreteValueTypeOperand(operandTy) ||
                          valueBuiltinOperand)) {
            // fix #5222: `as T?` names the operand's own nullable form, so
            // compare against the non-nullable target for `as`.
            sema::TypeRef rtNonNull = *rt;
            rtNonNull.nullable = false;
            const bool sameTy = te.op == "as"
                ? sameValueType(operandTy, &rtNonNull)
                : sameValueType(operandTy, rt);
            if (te.op == "is") return builder_.getInt1(sameTy);
            if (te.op == "is not") return builder_.getInt1(!sameTy);
            if (te.op == "as") {
                // §17.4: `x as T` produces `T?` — a wrapped copy on a
                // compatible unbox, `null` otherwise. The operand is already
                // the value (no box to unbox); a successful match wraps it as
                // {i8 1, value}; a mismatch is the all-zero `null`. The
                // boxed-by-target direction (line ~2779) handles the more
                // general Object/interface operand; this arm covers the
                // concrete-value-typed operand where the match is decided at
                // the operand's static type.
                //
                // fix #4958 (§17.4, v0.307): `rt` here is the testType's
                // NON-NULLABLE TypeRef — sema publishes `Pt` for `as Pt`, not
                // `Pt?`, because the nullable promotion is the TypeTestExpr's
                // own exprType, not `te.testType`'s. nullableValueStructTy
                // gates every dispatch on `rt->nullable` (record → {i8, T};
                // primitive → {i8, primitive}; etc.), so passing non-nullable
                // `Pt` made it return the WRONG struct — the i32 primitive
                // layout — and the insertValue at `as.wrap` failed IR
                // verification with "Invalid InsertValueInst operands"
                // (%record.Pt into {i8, i32}). The same bug applied to the
                // mismatched-type `null` return below (line 3419). Build a
                // nullable copy for the type-shape queries; the operand value
                // `obj` already carries its own (non-nullable) type.
                if (sameTy) {
                    sema::TypeRef nullableRt = *rt;
                    nullableRt.nullable = true;
                    auto* st = nullableValueStructTy(&nullableRt);
                    llvm::Value* wrapped = llvm::UndefValue::get(st);
                    wrapped = builder_.CreateInsertValue(
                        wrapped, builder_.getInt8(1), 0, "as.hasv");
                    wrapped = builder_.CreateInsertValue(
                        wrapped, obj, 1, "as.wrap");
                    return wrapped;
                }
                sema::TypeRef nullableRt = *rt;
                nullableRt.nullable = true;
                return nullableValueNull(&nullableRt);
            }
            return nullptr;
        }
        // #2775: sema already typed this operand as `Object` or an interface —
        // both REFERENCE locations — so a non-pointer lowered value here is by
        // construction a codegen invariant violation: some producer failed to
        // establish the §8.6 boxed representation.
        if (operandIsReferenceLocation())
            reportDroppedTest("the operand did not lower to a reference");
        return nullptr;
    }
    // #1071 / §8.6 / §12.7: an Object/interface operand may hold a bare
    // bz_string* — a string has NO leading vtable/descriptor word (see the
    // `is string` target branch above). emitIsA loads word-0 as a descriptor
    // pointer and walks it; on a string that word is the `char* data` pointer,
    // so the walk dereferences garbage → SIGSEGV. A string is never any other
    // concrete type, so when the operand could be a string, gate emitIsA on
    // bz_obj_is_string: a string yields isA=false (`is`→false, `is not`→true,
    // `as`→null) and only a genuine box/class runs the descriptor walk.
    // fix #3090: the operand's DECLARED type (operandStaticTy) is consulted;
    // narrow #4858 adds the declaration-less `IEnumerable<char>` carrier.
    // The string arm deliberately stays a flat `false` even for the stdlib §9.6
    // conformances (`IEquatable<string>` / `IComparable<string>`):
    // bz_obj_is_string is a whitelist NEGATION (any vtable-less object — an
    // Array, a lazy pipeline, a StringBuilder, a lambda — reads as a string),
    // so answering `true` here would admit those and let `as` dispatch string
    // Equals/CompareTo on them. `true` waits on a positive string
    // identification (#4885).
    const bool mightHoldString =
        staticTypeMightHoldBareString(operandStaticTy());  // narrow #4858
    llvm::Value* isA;
    if (mightHoldString) {
        auto* isStrFn = runtime_.declare("bz_obj_is_string", i32(), {ptrTy(), ptrTy()});
        llvm::Value* isStr = builder_.CreateICmpNE(
            builder_.CreateCall(isStrFn, {obj, vtableTablePtr()}, "isa.isstr"),
            builder_.getInt32(0));
        llvm::BasicBlock* preGuardBB = builder_.GetInsertBlock();
        auto* notStrBB = llvm::BasicBlock::Create(llvm_, "isa.notstr", currentFn_);
        auto* afterGuardBB =
            llvm::BasicBlock::Create(llvm_, "isa.guarded", currentFn_);
        builder_.CreateCondBr(isStr, afterGuardBB, notStrBB);
        builder_.SetInsertPoint(notStrBB);
        llvm::Value* isAReal = emitIsA(obj, targetDesc, rt);
        llvm::BasicBlock* emitEndBB = builder_.GetInsertBlock();
        builder_.CreateBr(afterGuardBB);
        builder_.SetInsertPoint(afterGuardBB);
        auto* phi = builder_.CreatePHI(i1(), 2);
        phi->addIncoming(builder_.getInt1(false), preGuardBB);  // string → no match
        phi->addIncoming(isAReal, emitEndBB);
        isA = phi;
    } else {
        isA = emitIsA(obj, targetDesc, rt);
    }
    if (te.op == "is") { releaseFreshBoxTemp(); return isA; }
    if (te.op == "is not") {
        releaseFreshBoxTemp();
        return builder_.CreateXor(isA, builder_.getInt1(true));
    }
    if (te.op == "as") {
        // §17.4: `x as T` for a VALUE-type target unboxes — load the value
        // bytes out of the box `{ vtable*, rc, value-bytes }` (payload at two
        // words in — past the vtable word and the #422 rc word, BZ_BOX_RC_OFFSET).
        // For a value primitive OR a record (issue #416) the result is `T?` (a
        // tagged {hasValue, value} struct — non-null on a compatible unbox, null
        // otherwise per §8.6 "Unboxing reverses the process"). A reference-type
        // target keeps the #399 behavior (the pointer IS the value). The payload
        // load is guarded by `isA` so a failed cast (or a null operand) never
        // dereferences the box.
        // fix #2915: `rt->kind == Unit` is excluded EXPLICITLY rather than by
        // isBoxableValueType (which now admits it, so the boxed `()` has a
        // runtime identity — §4.7/§8.6). This arm loads the payload as
        // `lowerTypeRef(rt)`, and the unit type lowers to LLVM `void`: a
        // `load void` is not constructible and would abort the compiler. The
        // unboxing direction `o as ()` therefore keeps EXACTLY its pre-fix
        // lowering (it falls through to the reference-target arm below) — this
        // change makes the boxing and type-TEST directions correct and leaves
        // the unbox untouched, rather than inventing a `()?` representation.
        // Filed separately; it is the unit twin of #2911's `x as [N]T`.
        //
        // fix #8593 (§12.7 "A nullable target tests as its underlying type" /
        // §17.4 "`as` on value types", v0.357): the boxability of the TARGET
        // is decided on its UNDERLYING type (`targetIsBoxableValue`, above) —
        // §12.7: "`x as T?` is `x as T`". The only target shape whose
        // boxability the nullability changed is the NULLABLE VALUE-BUILTIN
        // (`Guid?`, `DateTime?`, …): `valueBuiltinBoxName` excludes a nullable
        // source, so `isBoxableValueType(Guid?)` was FALSE and `g as Guid?`
        // fell through to the REFERENCE-target arm below — a pointer where
        // the `Guid?` slot wants the tagged `{i8 hasValue; Guid}` carrier,
        // which degraded the destination local to a zero-initialized value
        // (#2434's warning) and made `x <> null` read `False`.
        if (targetIsBoxableValue &&
            rt->kind != sema::TypeRef::Kind::Unit) {
            // §17.4: the result of `as` is ALWAYS nullable, so the target may be
            // written either bare (`o as int`) or already-nullable (`o as int?`).
            // The box stores the BARE value bytes, and the result struct built
            // below is itself the tagged {hasValue, T}. So `valTy` — the type of
            // the unboxed payload and of the value slot we fill — must be the
            // NON-NULLABLE underlying type. Without stripping, a nullable target
            // (`int?`/`Rec?`) made `valTy` the {i8, T} struct, so the load read a
            // {i8,T} and the wrap below inserted that {i8,T} into the T slot of
            // another {i8,T} → malformed insertvalue (issue #1154).
            //
            // `rtBase` is the function-scope copy (the target with its
            // nullability stripped, #8593 above) — the same underlying type
            // the boxability decision was made on.
            llvm::Type* valTy = lowerTypeRef(&rtBase);
            auto* loadBB = llvm::BasicBlock::Create(llvm_, "unbox.load",
                                                    currentFn_);
            auto* contBB = llvm::BasicBlock::Create(llvm_, "unbox.cont",
                                                    currentFn_);
            llvm::BasicBlock* preBB = builder_.GetInsertBlock();
            builder_.CreateCondBr(isA, loadBB, contBB);

            builder_.SetInsertPoint(loadBB);
            // value-bytes live two words in: past the vtable word and the #422
            // rc word (boxValue lays out { vtable*, i64 rc, payload }).
            llvm::Value* payload = builder_.CreateGEP(
                ptrTy(), obj, {builder_.getInt32(2)}, "unbox.ptr");
            llvm::Value* loaded = builder_.CreateLoad(valTy, payload, "unbox");
            builder_.CreateBr(contBB);

            builder_.SetInsertPoint(contBB);
            // fix #2865: the payload has been LOADED out of the wrapper (a
            // by-value copy of the scalar/struct bytes — `loaded` above), so on
            // this arm, and only on this arm, `obj` is dead and a fresh temporary
            // wrapper can be reclaimed. Both PHI predecessors join here, so the
            // release runs exactly once on the matched and the unmatched path
            // alike (bz_box_release is null-safe for the null-operand case).
            // The reference-target `as` below deliberately does NOT release.
            //
            // ⚠ The call is emitted AFTER this block's PHI nodes, never before:
            // an emitBoxRelease at the top of contBB put a `call` ahead of them
            // and the verifier rejected the module ("PHI nodes not grouped at
            // top of basic block!") — caught by this fix's own `as int` probe.
            if (rt->kind == sema::TypeRef::Kind::Primitive ||
                isNullableRecordTy(rt) ||
                valueBuiltinName(rt) != nullptr ||
                // fix #10794 (§9.8 / §17.4 / §7.2, v0.363): the compiler-
                // intrinsic `Range<T>` (stdlib §9.8) is a VALUE type that boxes
                // (§8.6), so `o as Range<int>` must produce `Range<int>?` — the
                // tagged {hasValue, payload} carrier whose payload is the
                // {i64,i64,i64,i8} Range struct (nullableValueStructTy routes
                // the Range through isNullableValueStructBuiltinTy, §7.2).
                //
                // The Range's compiler-intrinsic class symbol carries
                // TypeDeclKind::CLASS (not Record/Enum), so the declaration-kind
                // disjunct above did not admit it, and the result was the BARE
                // Range struct — while every consumer read the carrier: the
                // `<> null` test extracted element 0 as the hasValue tag and
                // compared an i64 (the Range's Start word) with an i8 zero
                // ("Both operands to ICmp instruction are not of the same
                // type!"), so the cast emitted MALFORMED IR. The bare-value arm
                // below is for the kinds with no carrier; the Range HAS one.
                isRangeType(rt) ||
                // fix #11371 / #10030 (§31.4 / §4.8 / §2.15 / §17.4 / §7.2 /
                // §8.6, v0.376): a BUILT-IN RECORD — spec §31.4's
                // `ExceptionInfo`, stdlib §4.8's `DictionaryEntry<K, V>`,
                // stdlib §2.15's `JsonOptions` — carries no `ast::TypeDecl`, so
                // the declaration-kind disjunct below never saw it, and the
                // cast emitted the BARE payload struct where every consumer
                // reads the tagged {i8 hasValue, payload} carrier: the
                // `<> null` test extracted the payload's FIRST WORD (a string
                // pointer) as the i8 hasValue tag and compared a POINTER with
                // an i8 zero ("Both operands to ICmp instruction are not of
                // the same type!"), so the cast emitted MALFORMED IR and the
                // build died with "codegen error: IR verification failed".
                // The carrier EXISTS for this family (§7.2:
                // `nullableValueStructTy` routes ExceptionInfo / JsonOptions
                // through `isNullableValueStructBuiltinTy`), so this is the
                // Range/#10793 twin of the same family. ONE predicate for the
                // family — the same one the boxing and the vtable read.
                sema::isBuiltinRecordWithComponents(&rtBase) ||
                (rt->kind == sema::TypeRef::Kind::Named && rt->declaration &&
                 (rt->declaration->kind == ast::TypeDeclKind::Record ||
                  rt->declaration->kind == ast::TypeDeclKind::Enum ||
                  // fix #10793 (§7.2 / §35.9 / §17.4 / §8.6, v0.363): a CHOICE
                  // target joins the tagged-carrier family. §17.4: "The result
                  // type of `as` is always nullable" — and §7.2 / §35.9 give
                  // the nullable form of a choice the `{i8 hasValue, choiceStruct}`
                  // carrier (#2447's `isNullableChoiceTy`), the very shape
                  // `lowerTypeRef(Shape?)` produces. Before this, a choice
                  // target fell through to the "other boxable value kinds" arm
                  // BELOW, which returned the BARE choice struct
                  // (`{i32 tag, case0, case1}` — the layout §35.13 leaves
                  // implementation-defined) — a value of a type the
                  // expression does not have. MEASURED on r30-c1
                  // (534231a4a): `var s := o as Shape;` then `s <> null`
                  // emitted malformed IR (`icmp ne i32 %has.val8, i8 0` — the
                  // nullable test read the choice struct's i32 TAG as the i8
                  // hasValue flag), `(o as Shape)!` SIGSEGVed the compiler
                  // (exit 139 — the `!` unwrap read the struct's field 1, the
                  // first case's payload slot, as the choice value), and
                  // `case s of Circle(r) => …` SIGSEGVed it too (exit 139 —
                  // `nullablePrimValue` unwrapped that same field and the
                  // `extractvalue` index was out of range). The carrier is the
                  // fix for all three: the payload is the bare choice struct
                  // (`choiceStruct`), exactly as for a record.
                  //
                  // Only a NON-GENERIC choice reaches this arm: `isBoxableValueType`
                  // declines a generic choice (no per-instantiation choice box
                  // vtable exists, #3900), so `targetIsBoxableValue` is false for
                  // it and the reference-target arm below still answers.
                  rt->declaration->kind == ast::TypeDeclKind::Choice))) {
                // §8.6 / §17.4 (issue #416, enum #1072, value-builtin #1953): a
                // value primitive, record, ENUM, CHOICE, VALUE-BUILTIN
                // (DateTime/…/Guid) or Range unboxes to a non-null T? on a
                // compatible cast, a null T? otherwise. The result is the tagged
                // {hasValue, payload} struct: hasValue=1 + the loaded payload on
                // success, the zero struct on failure. For a record/Guid/Range the
                // payload is the bare struct; for a choice it is the bare choice
                // struct (the `{i32 tag, case0, case1}` layout §35.13 leaves
                // implementation-defined); for a primitive/enum/DateTime it is
                // the scalar (the enum's underlying integer, §10.3). `rt` is the
                // (non-nullable) target type, so build the nullable form's tagged
                // struct — without this an `enum?` from `as` was a bare value,
                // and the downstream `int(enum?)` / `<> null` / `!` GEP'd its tag
                // on a non-struct (#1072 LLVM checkGEPType assertion). For a
                // value-builtin, a FAILED cast now yields null rather than the
                // zero value / MinValue (#1953).
                sema::TypeRef tmp = *rt;
                tmp.nullable = true;
                auto* nst = nullableValueStructTy(&tmp);
                auto* valPhi = builder_.CreatePHI(valTy, 2);
                valPhi->addIncoming(loaded, loadBB);
                valPhi->addIncoming(llvm::Constant::getNullValue(valTy), preBB);
                auto* hvPhi = builder_.CreatePHI(nullablePrimHasValTy(), 2);
                hvPhi->addIncoming(
                    llvm::ConstantInt::get(nullablePrimHasValTy(), 1), loadBB);
                hvPhi->addIncoming(
                    llvm::ConstantInt::get(nullablePrimHasValTy(), 0), preBB);
                releaseFreshBoxTemp();  // fix #2865 — after the PHIs
                llvm::Value* res = builder_.CreateInsertValue(
                    llvm::UndefValue::get(nst), hvPhi, {0u});
                return builder_.CreateInsertValue(res, valPhi, {1u});
            }
            // Other boxable value kinds — unboxed bare value on success; zeroed
            // on a failed cast (the nullable-tag form via `as` is a separate
            // item). fix #10793 moved the CHOICE out of this arm (it is a
            // tagged-carrier kind) and fix #10794 moved the `Range<T>` out of it
            // (stdlib §9.8's compiler-intrinsic `Range<T>` is a VALUE type that
            // boxes, §8.6, so `x as Range<int>` yields the `Range<int>?`
            // carrier `{i8 hasValue, rangeStruct}`); what is left here is the
            // boxable inline arrays.
            auto* recPhi = builder_.CreatePHI(valTy, 2);
            recPhi->addIncoming(loaded, loadBB);
            recPhi->addIncoming(llvm::Constant::getNullValue(valTy), preBB);
            releaseFreshBoxTemp();  // fix #2865 — after the PHI
            return recPhi;
        }
        return builder_.CreateSelect(
            isA, obj, llvm::ConstantPointerNull::get(ptrTy()));
    }
    return nullptr;
}


llvm::Value* Emitter::emitIsA(llvm::Value* obj, llvm::GlobalVariable* targetDesc,
                              const sema::TypeRef* target) {
    auto* nullBB = llvm::BasicBlock::Create(llvm_, "isa.null", currentFn_);
    auto* loadBB = llvm::BasicBlock::Create(llvm_, "isa.load", currentFn_);
    auto* bodyBB = llvm::BasicBlock::Create(llvm_, "isa.body", currentFn_);
    auto* matchBB = llvm::BasicBlock::Create(llvm_, "isa.match", currentFn_);
    auto* nextBB = llvm::BasicBlock::Create(llvm_, "isa.next", currentFn_);
    auto* endBB = llvm::BasicBlock::Create(llvm_, "isa.end", currentFn_);

    llvm::Value* objIsNull = builder_.CreateICmpEQ(
        obj, llvm::ConstantPointerNull::get(ptrTy()));
    builder_.CreateCondBr(objIsNull, nullBB, loadBB);

    builder_.SetInsertPoint(nullBB);
    builder_.CreateBr(endBB);

    builder_.SetInsertPoint(loadBB);
    llvm::Value* vptr = builder_.CreateLoad(ptrTy(), obj);
    llvm::Value* desc = builder_.CreateLoad(ptrTy(), vptr);  // vtable[0]
    builder_.CreateBr(bodyBB);

    builder_.SetInsertPoint(bodyBB);
    auto* idx = builder_.CreatePHI(i32(), 2);
    idx->addIncoming(builder_.getInt32(0), loadBB);
    llvm::Value* elem = builder_.CreateLoad(
        ptrTy(), builder_.CreateGEP(ptrTy(), desc, {idx}));
    llvm::Value* atNull = builder_.CreateICmpEQ(
        elem, llvm::ConstantPointerNull::get(ptrTy()));
    builder_.CreateCondBr(atNull, endBB, matchBB);

    builder_.SetInsertPoint(matchBB);
    llvm::Value* match = builder_.CreateICmpEQ(elem, targetDesc);
    builder_.CreateCondBr(match, endBB, nextBB);

    builder_.SetInsertPoint(nextBB);
    idx->addIncoming(builder_.CreateAdd(idx, builder_.getInt32(1)), nextBB);
    builder_.CreateBr(bodyBB);

    builder_.SetInsertPoint(endBB);
    auto* result = builder_.CreatePHI(i1(), 3);
    result->addIncoming(builder_.getInt1(false), nullBB);
    result->addIncoming(builder_.getInt1(false), bodyBB);    // hit null
    result->addIncoming(builder_.getInt1(true), matchBB);    // matched
    llvm::GlobalVariable* record =
        target ? variance_->targetRecord(
                     types_->substitute(target, subst_.semaTypes()))
               : nullptr;
    if (!record) return result;

    // Per §12.7 (v0.377): the test is that of the reference conversion, so an
    // instantiation that converts by variance (§12.9) passes as well.
    auto* variantBB = llvm::BasicBlock::Create(llvm_, "isa.variance", currentFn_);
    auto* doneBB = llvm::BasicBlock::Create(llvm_, "isa.done", currentFn_);
    builder_.CreateCondBr(result, doneBB, variantBB);
    builder_.SetInsertPoint(variantBB);
    llvm::Value* converts = variance_->emitConverts(obj, record);
    builder_.CreateBr(doneBB);
    builder_.SetInsertPoint(doneBB);
    auto* either = builder_.CreatePHI(i1(), 2);
    either->addIncoming(builder_.getInt1(true), endBB);
    either->addIncoming(converts, variantBB);
    return either;
}

// fix #6776 (§8.2 / §12.7 / stdlib §3.1 / §6.2, v0.340): see the declaration.
// The two descriptors are `extern "C" void* bz_sb_desc[2]` /
// `bz_mutex_desc[2]` in bezel_runtime_refcounting.cpp; this module only
// references them (getOrInsertGlobal), exactly as the fnval arm references
// bz_fnval_vtable, so the address every module compares is the runtime's one.
//
// fix #8000 (§12.7 / §8.7 / §19.3, v0.350): the THIRD runtime-owned
// descriptor, `bz_cts_desc`, was defined and exported by the runtime
// (bezel_runtime_refcounting.cpp — fix #7554, §8.7 / §5.1, v0.350: the
// CancellationTokenSource source opens with a vtable word, `bz_cts_vtable`,
// the #6776 Mutex shape) but was NOT in this map. So `o is
// CancellationTokenSource` at an `Object` carrier fell to the !targetDesc
// bail below and was DROPPED — the test read as `false` for a value that IS
// a CancellationTokenSource. The runtime tag existed; only the map was
// missing, so this is a pure omission, not a new mechanism.
//
// WHY IT IS SAFE TO MAP IT. `bz_cts_alloc` (bezel_runtime_concurrency.cpp)
// stamps `src->vtable = (void*)bz_cts_vtable` at allocation, so word 0 of a
// CancellationTokenSource IS a vtable pointer; `bz_cts_vtable[0]` is
// `bz_cts_desc`; `bz_cts_desc[0]` is `bz_cts_desc` itself. That is exactly
// the chain `emitIsA` walks (obj[0] -> vtable[0] -> desc[0..]), so the
// ordinary walk answers it by address — the same shape `bz_sb_desc` /
// `bz_mutex_desc` already answer.
//
// fix #8000 part (b) (§12.7 / §19.3 / §8.2, v0.355): the seven declaration-
// less built-in CLASSES that had NO runtime tag — `Stopwatch` (stdlib §8.1),
// `Random` (§2.7), `FileStream` (§7.2), `Lock` / `Semaphore` /
// `SemaphoreToken` (§6.2 / §6.3) and `TaskScope` (§6.10) — now carry one: the
// runtime gives each handle the same word-0 vtable in the class slot layout
// (bezel_runtime_refcounting.cpp's BZ_BUILTIN_TAG rows), stamped at
// allocation, with `bz_<name>_desc[0]` the descriptor itself. So they join
// this map, and `o is Stopwatch` is answered by the same address walk
// instead of falling to the dropped-test bail.
llvm::GlobalVariable* Emitter::runtimeBuiltinDescriptorFor(
        std::string_view head) {
    const char* sym = nullptr;
    if (head == "StringBuilder") sym = "bz_sb_desc";
    else if (head == "Mutex") sym = "bz_mutex_desc";
    else if (head == "CancellationTokenSource") sym = "bz_cts_desc";  // #8000
    else if (head == "Stopwatch") sym = "bz_stopwatch_desc";          // #8000 (b)
    else if (head == "Random") sym = "bz_random_desc";
    else if (head == "FileStream") sym = "bz_filestream_desc";
    else if (head == "Lock") sym = "bz_lock_desc";
    else if (head == "Semaphore") sym = "bz_semaphore_desc";
    else if (head == "SemaphoreToken") sym = "bz_semtoken_desc";
    else if (head == "TaskScope") sym = "bz_task_scope_desc";
    // fix #10521 (§12.7, §8.2, stdlib §2.1 / §7.4, v0.361): the CONSOLE
    // STREAM classes — the runtime gives each standard stream the singleton
    // object that IS its `Object` view, and that object's class slot carries
    // the runtime's `TextWriter` / `TextReader` tag, so `o is TextWriter`
    // over an `Object` carrier holding one is answered by the ordinary
    // address walk (the same shape `bz_sb_desc` / `bz_mutex_desc` answer).
    else if (head == "TextWriter") sym = "bz_textwriter_desc";
    else if (head == "TextReader") sym = "bz_textreader_desc";
    else return nullptr;
    auto* ty = llvm::ArrayType::get(ptrTy(), 2);
    return llvm::cast<llvm::GlobalVariable>(module_->getOrInsertGlobal(sym, ty));
}

bool Emitter::typeRefIsRuntimeConcrete(const sema::TypeRef* t) const {
    if (!t) return false;
    using K = sema::TypeRef::Kind;
    switch (t->kind) {
    case K::Primitive:
    case K::Unit:
        return true;
    case K::InlineArray:
        return typeRefIsRuntimeConcrete(t->arrayElement);
    case K::Function:
        for (const auto& p : t->funcParams)
            if (!typeRefIsRuntimeConcrete(p.type)) return false;
        return !t->funcReturn || typeRefIsRuntimeConcrete(t->funcReturn);
    case K::Named:
        // A declaration-less Named head that is not a reserved built-in name
        // is a bare type parameter (the isBareTypeParamRef shape).
        if (!t->declaration && !isBuiltinTypeRefName(t->headName()))
            return false;
        for (const sema::TypeRef* a : t->genericArgs)
            if (!typeRefIsRuntimeConcrete(a)) return false;
        return true;
    default:
        return false;
    }
}

llvm::GlobalVariable* Emitter::builtinInstanceDescriptorFor(
        const sema::TypeRef* rt) {
    if (!rt || rt->kind != sema::TypeRef::Kind::Named) return nullptr;
    // A declaration is admitted only when it is a builtinClassSym (null decl
    // AND no originating module — the FrozenArray<T> shape, #3249; an
    // imported user class has a module), which builtinTypeName names.
    if (rt->declaration &&
        (rt->declaration->decl || !rt->declaration->moduleName.empty()))
        return nullptr;
    if (!subst_.semaTypes().empty())
        rt = types_->substitute(rt, subst_.semaTypes());
    if (!rt) return nullptr;
    std::string_view bn = builtinTypeName(rt);
    if (bn.empty() || !common::isArrayBackedCollectionName(bn)) return nullptr;
    if (!typeRefIsRuntimeConcrete(rt)) return nullptr;
    sema::TypeRef bare = *rt;
    bare.nullable = false;
    const std::string rendered = vtablelessBuiltinQualifiedName(bn, &bare);
    auto it = builtinInstDescs_.find(rendered);
    if (it != builtinInstDescs_.end()) return it->second;
    // The symbol is a pure function of the rendered name (hex-escaped like
    // the `bz$fnsig$` descriptors'), so two modules' LinkOnceODR definitions
    // of one instantiation fold to one address at link time.
    std::string sym = "btd$builtin$";
    static const char* const hex = "0123456789abcdef";
    for (unsigned char c : rendered) {
        const bool plain = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') ||
                           (c >= 'A' && c <= 'Z') || c == '_' || c == '.';
        if (plain) {
            sym += static_cast<char>(c);
        } else {
            sym += '$';
            sym += hex[c >> 4];
            sym += hex[c & 15];
        }
    }
    std::string lexeme = "\"";
    for (char c : rendered) {
        if (c == '"' || c == '\\') lexeme += '\\';
        lexeme += c;
    }
    lexeme += "\"";
    llvm::Constant* nameStr =
        llvm::cast<llvm::Constant>(lowerStringLiteral(lexeme, false));
    auto* arrTy = llvm::ArrayType::get(ptrTy(), 3);
    auto* gv = new llvm::GlobalVariable(
        *module_, arrTy, /*isConstant=*/true,
        llvm::GlobalValue::LinkOnceODRLinkage, nullptr, sym);
    gv->setInitializer(llvm::ConstantArray::get(
        arrTy, {gv, llvm::ConstantPointerNull::get(ptrTy()), nameStr}));
    builtinInstDescs_[rendered] = gv;
    return gv;
}

void Emitter::stampBuiltinTypeDesc(llvm::Value* arr, const sema::TypeRef* rt) {
    if (!arr || !arr->getType()->isPointerTy()) return;
    llvm::GlobalVariable* d = builtinInstanceDescriptorFor(rt);
    if (!d) return;
    builder_.CreateCall(
        runtime_.declare("bz_array_set_type_desc", llvm::Type::getVoidTy(llvm_),
                         {ptrTy(), ptrTy()}),
        {arr, d});
}

// fix #8386 (§28.9 / §28.3.1 K1.6 / §28.11, v0.357): the retain / release
// thunk of a record element's embedded strings, applied to the ADDRESS of one
// element. One pair per concrete element type per module, found again by name.
// (Moved out of `lowerNew`'s `Array` arm by fix #8391 so the §9.8 deserialize
// arm builds the SAME stamp; the construction is unchanged.)
llvm::Function* Emitter::arrayEmbeddedStringThunk(const sema::TypeRef* et,
                                                  bool retain) {
    std::string name =
        std::string(retain ? "bz$arrEmbRetain$" : "bz$arrEmbRelease$") +
        type_identity::mangleTypeRefForSymbol(et);
    if (llvm::Function* have = module_->getFunction(name)) return have;
    auto* fnTy = llvm::FunctionType::get(llvm::Type::getVoidTy(llvm_),
                                         {ptrTy()}, /*isVarArg=*/false);
    auto* fn = llvm::Function::Create(fnTy, llvm::Function::InternalLinkage,
                                      name, module_.get());
    auto* entry = llvm::BasicBlock::Create(llvm_, "entry", fn);
    // The two walkers emit through builder_/currentFn_ — point both at the
    // thunk, then restore (the boxedRecordValueFreer pattern).
    llvm::Function* savedFn = currentFn_;
    auto* savedBB = builder_.GetInsertBlock();
    auto savedIP =
        savedBB ? builder_.GetInsertPoint() : decltype(savedBB->begin()){};
    currentFn_ = fn;
    builder_.SetInsertPoint(entry);
    llvm::Value* elemAddr = &*fn->args().begin();
    if (retain)
        emitRecordStringFieldRetains_impl(elemAddr, et);
    else
        emitRecordStringFieldReleases_impl(elemAddr, et);
    if (!terminatorOrNull(builder_.GetInsertBlock())) builder_.CreateRetVoid();
    currentFn_ = savedFn;
    if (savedBB) builder_.SetInsertPoint(savedBB, savedIP);
    return fn;
}

// fix #6557 / #8386 (§28.9 / §28.3.1 K1.6 / §28.11, v0.357): stamp a fresh,
// still-EMPTY (or just-filled) borrowing `Array<E>` so it co-owns the strings
// its slots embed — see the long note at `lowerNew`'s Array arm. `arrTy` is
// the array's static type (`Array<E>`), `elemSize` its element stride.
// Returns the element RELEASE thunk when the embedded-string stamp was applied
// (a caller that built each element with its own +1 per string must give that
// +1 back once the array has taken its own), else nullptr.
llvm::Function* Emitter::stampArrayStringCoOwner(llvm::Value* arr,
                                                 const sema::TypeRef* arrTy,
                                                 int64_t elemSize) {
    if (!arrTy || arrTy->headName() != "Array" || arrTy->genericArgs.empty() ||
        !arrTy->genericArgs[0])
        return nullptr;
    const sema::TypeRef* et = resolveTypeParamRef(arrTy->genericArgs[0]);
    if (isDictEntryStringKeyTypeRef(et)) {
        auto* ownFn = runtime_.declare("bz_array_own_str_dict_keys",
                                       llvm::Type::getVoidTy(llvm_),
                                       {ptrTy(), i64()});
        builder_.CreateCall(ownFn, {arr, builder_.getInt64(elemSize)});
        emitStringDeathTrackingCtor();  // fix #8592: see below
        return nullptr;
    }
    // fix #8386: a record element with string components. Gated on a CONCRETE
    // element type: inside an unspecialized generic body the element layout is
    // not known here, and the array is left exactly as it was.
    //
    // fix #8592 (§28.9 / §28.11, v0.357): the stamp carries ONE walk —
    // `coOwnLeafVisitThunk` (which applies the gate above), reporting each
    // embedded string to the runtime — in place of the retain / release thunk
    // pair: the runtime now decides per string whether a reference is taken
    // (every string not proven dead; see bezel_runtime_collections.cpp). A
    // module that creates a co-owner also turns the runtime's record of freed
    // string addresses on, before `main`. The RELEASE thunk is still what this
    // returns: the §9.8 reader holds a real +1 on each string it built, and
    // gives exactly that back.
    llvm::Function* visitFn = coOwnLeafVisitThunk(et);
    if (!visitFn) return nullptr;
    auto* ownFn = runtime_.declare("bz_array_coown_stamp",
                                   llvm::Type::getVoidTy(llvm_),
                                   {ptrTy(), i64(), ptrTy()});
    builder_.CreateCall(ownFn, {arr, builder_.getInt64(elemSize), visitFn});
    emitStringDeathTrackingCtor();
    return arrayEmbeddedStringThunk(et, false);
}


// fix #6891 (§8.5, §12.7, v0.340): an Array<T> a RUNTIME producer allocated
// (String.Split, a lazy pipeline's ToArray, File.ReadAllLines, GroupBy,
// Distinct, ...) carries no per-instantiation descriptor in word 1. The call
// site knows the static result type, so stamp it after the call when the array
// has none. Additive store only; bz_array_stamp_if_unset ignores null, a
// non-bz_array_t and an already-stamped array, so an array a user method
// stamped (or a copy that carried its source's tag) is never overwritten.
void Emitter::stampRuntimeProducedArray(llvm::Value* arr,
                                        const sema::TypeRef* rt) {
    if (!arr || !rt || rt->kind != sema::TypeRef::Kind::Named) return;
    if (builtinTypeName(rt) != "Array") return;
    llvm::GlobalVariable* d = builtinInstanceDescriptorFor(rt);
    if (!d) return;
    builder_.CreateCall(
        runtime_.declare("bz_array_stamp_if_unset", llvm::Type::getVoidTy(llvm_),
                         {ptrTy(), ptrTy()}),
        {arr, d});
}

// fix #8533 (§28.4 step 2 / §28.5 / §28.11, v0.357): a LinkedList, a
// Dictionary and a hash-backed Set are disposed through an `IDisposable` slot
// (an `owned F: IDisposable?` field, an `OwningArray<IDisposable>` element, an
// `owned d: IDisposable` parameter) by their runtime vtable's Dispose slot,
// which knows the backing but not the ELEMENT TYPE — and the element type is
// what decides whether disposing the collection disposes its elements
// (§28.11: an owning collection's `Dispose()` "disposes every live element";
// a borrowing one's slots "are never disposed"). The static type is known
// where the value is constructed, so record there, in the header, exactly
// what the TYPED scope-end free of that type runs:
//
//   list   the element disposer `bz_llist_free` is handed;
//   table  the value disposer `bz_dict_free` is handed, plus the two key
//          steps a set's free runs before it (`bz_set_string_keys_release`
//          for a string element, `bz_set_coll_keys_dispose` for an owning
//          set of borrowing collections — #4091).
//
// The policy is `buildCollectionTempDisposal`'s, read rather than restated,
// so the erased and the typed disposal of one type cannot drift apart. The
// record is read ONLY by the vtable Dispose slot; every typed path keeps the
// disposer its own static type derives.
//
// `onlyIfUnset` is the post-CALL form (the #6891 shape): a table or list the
// runtime allocated (`Environment.Variables()`, a pipeline's `ToDictionary`)
// has no record, the call site knows its static result type, and a value that
// was recorded at its own construction is left alone. The runtime setters
// ignore null and anything whose word 0 is not the matching vtable, so a
// Set the static type mis-predicts as hash-backed is untouched.
//
// The name is the §8.5 default rendering `emitVtablelessBuiltinToString`
// produces statically, for the through-`Object` `ToString()` the vtable now
// also answers; null (the runtime renders the bare head) when a type argument
// is still a type parameter.
//
// An event source (`EventSource<T>` / `AsyncEventSource<T>` /
// `SharedEventSource<T>`, stdlib §6.5) and an atomic cell (`Atomic<T>` /
// `AtomicInteger<T>`, stdlib §6.4) need no disposal policy — the first's
// vtable Dispose slot releases the handler closures it owns, the second owns
// nothing but its block — so their record is the name alone, written at a
// `new`.
void Emitter::stampErasedDisposalRecord(llvm::Value* h,
                                        const sema::TypeRef* rt,
                                        bool onlyIfUnset) {
    if (!h || !h->getType()->isPointerTy()) return;
    if (!rt || rt->kind != sema::TypeRef::Kind::Named || rt->declaration)
        return;
    if (!subst_.semaTypes().empty())
        rt = types_->substitute(rt, subst_.semaTypes());
    if (!rt || rt->kind != sema::TypeRef::Kind::Named || rt->declaration)
        return;
    const std::string_view bn = builtinTypeName(rt);
    llvm::Constant* nullPtr = llvm::ConstantPointerNull::get(ptrTy());
    // §8.5's default rendering of the instantiation, as a string literal;
    // null when `rt` still mentions a type parameter (the runtime then
    // renders the bare head).
    auto nameLiteral = [&]() -> llvm::Value* {
        if (!typeRefIsRuntimeConcrete(rt)) return nullPtr;
        sema::TypeRef bare = *rt;
        bare.nullable = false;
        std::string lexeme = "\"";
        for (char c : vtablelessBuiltinQualifiedName(bn, &bare)) {
            if (c == '"' || c == '\\') lexeme += '\\';
            lexeme += c;
        }
        lexeme += "\"";
        return lowerStringLiteral(lexeme, false);
    };
    // An event source's / atomic cell's disposal needs no policy; the record
    // is the name only, and only a `new` writes it.
    const bool isEvent =
        isEventSourceTypeName(rt) || isSharedEventSourceTypeName(rt);
    // fix #8608 (§8.5, v0.357): a Channel<T> and a completion source likewise
    // (their vtable Dispose slot needs no policy: the channel recorded its
    // element disposer at `new` already, and the completion source's owned-
    // result disposer is registered by `bz_tcs_set_owned_disposer`).
    const bool isChannel = bn == "Channel";
    const bool isTcs = bn == "TaskCompletionSource" ||
                       bn == "OwningTaskCompletionSource";
    if (isEvent || bn == "Atomic" || bn == "AtomicInteger" || isChannel ||
        isTcs) {
        if (onlyIfUnset) return;
        llvm::Value* name = nameLiteral();
        if (name == nullPtr) return;
        const char* setter = isEvent     ? "bz_event_source_set_type_name"
                             : isChannel ? "bz_channel_set_type_name"
                             : isTcs     ? "bz_tcs_set_type_name"
                                         : "bz_atomic_set_type_name";
        builder_.CreateCall(
            runtime_.declare(setter, llvm::Type::getVoidTy(llvm_), {ptrTy(), ptrTy()}),
            {h, name});
        return;
    }
    const bool isList = isLinkedListTypeName(rt);
    const bool isSet = bn == "Set" || bn == "OwningSet" || bn == "SortedSet";
    if (!isList && !isDictTypeName(rt) &&
        !(isSet && genericBackingType(rt, 0, /*isSet=*/true, nullptr)))
        return;
    Disposal d = buildCollectionTempDisposal(nullptr, rt);
    if (!d.linkedList && !d.dict) return;
    auto orNull = [&](llvm::Value* f) -> llvm::Value* {
        return f ? f : nullPtr;
    };
    llvm::Value* name = nameLiteral();
    llvm::Value* unset = builder_.getInt32(onlyIfUnset ? 1 : 0);
    if (d.linkedList) {
        builder_.CreateCall(
            runtime_.declare("bz_llist_set_dyn_disposer", llvm::Type::getVoidTy(llvm_),
                             {ptrTy(), ptrTy(), ptrTy(), builder_.getInt32Ty()}),
            {h, orNull(d.collectionElemDisposer), name, unset});
        return;
    }
    // #4091: an OWNING set of borrowing built-in collections disposes its
    // keys. `buildCollectionTempDisposal` does not derive this one (the typed
    // local registration does, inline), so derive it the same way here.
    llvm::Function* keyDisposer = nullptr;
    if (isSet && common::isOwningPrefixedName(bn) &&
        rt->genericArgs.size() == 1) {
        ElementPolicy kp =
            elementPolicyFor(rt->genericArgs[0], /*owningFamily=*/true);
        if (kp.disposerThunk && kp.cat == ElementPolicy::Category::ClassOwned)
            keyDisposer = kp.disposerThunk;
    }
    // #9543 lane C (§28.9 / §8.1, v0.361): an `Object` value / key column is
    // paired by occupant (the runtime stamps only an EMPTY table).
    emitDictObjFnStamp(h, rt);
    builder_.CreateCall(
        runtime_.declare("bz_dict_set_dyn_disposers", llvm::Type::getVoidTy(llvm_),
                         {ptrTy(), ptrTy(), ptrTy(), builder_.getInt8Ty(), ptrTy(),
                          builder_.getInt32Ty()}),
        {h, orNull(d.dictValueDisposer), orNull(keyDisposer),
         builder_.getInt8(d.dictStringKeys ? 1 : 0), name, unset});
}

// §8.6: box an already-lowered value `value` (static type `srcTy`) into a heap
// wrapper `{ boxVtable*, i64 rc, value-bytes }` and return the box pointer. The
// leading vtable word lets `emitIsA` and virtual dispatch recognize the box
// uniformly with a class instance; the #422 rc word (offset 8, BZ_BOX_RC_OFFSET)
// is the producer's reference (initialized to 1). The payload follows at offset
// 16 (two words in) — every payload accessor (the `as` unbox load above, the
// interface-dispatch box thunk in setupBoxDescriptors) advances two words. A
// nullable value type whose source is null boxes to a null Object reference
// (§8.6 Nullable value-type boxing). Boxed values are runtime-managed (§28.9):
// this is a codegen-internal +1 PRODUCER. The box is released at scope end by a
// conservative, escape-proven placement (lowerLocalDecl + emitDisposals) so that
// only a box codegen knows is uniquely held is freed — never a class instance
// (a class coerced to Object keeps its bare pointer and never reaches boxValue),
// and an escaping box is conservatively LEFT leaked rather than double-freed.
llvm::Value* Emitter::boxValue(llvm::Value* value, const sema::TypeRef* srcTy,
                               ImportedCalleeBox* imported) {
    if (!value || !srcTy) return value;
    // §14.1: inside a generic body the value has its instantiation's type, so
    // that type decides whether it boxes, with which vtable and what it owns.
    srcTy = types_->substitute(srcTy, subst_.semaTypes());
    // A nullable value type: strip the wrapper (§8.6). null → null Object;
    // non-null → box the underlying value. The lowered value is the tagged
    // {i8 hasValue; T value} struct; a site that hands over anything else has
    // taken the value out already.
    const bool nullableValue = isNullableValueTy(srcTy);
    if (nullableValue) {
        auto* st = llvm::dyn_cast<llvm::StructType>(value->getType());
        if (!st || st->getNumElements() != 2 ||
            st->getElementType(0) != nullablePrimHasValTy())
            return value;
    } else if (!isBoxableValueType(srcTy)) {
        return value;  // ref: no box
    }
    // The vtable of the value the box holds: `T`'s for a `T?` (fix #8476).
    llvm::GlobalVariable* vt = boxVtableFor(srcTy);
    if (!vt) return value;  // no descriptor (e.g. unsupported value kind)
    // §37.8: the box owns what its value owns exactly when its vtable can give
    // it back. Read before an imported callee's vtable replaces `vt`: that is
    // the same type's, declared here without its slots.
    const bool ownsPayload = !vt->getInitializer()
                                  ->getAggregateElement(kBoxPayloadOwnerSlot)
                                  ->isNullValue();
    // fix #10661 (§8.6 / §2.8.3 rule 4, v0.362): a box that crosses into an
    // IMPORTED callee carries the vtable that callee can recognise — and a
    // source type that has none is not boxed at all (the caller reports it).
    // Decided HERE, where a box is certain to be minted, so nothing is
    // refused that was not about to be boxed.
    if (imported) {
        vt = importedCalleeBoxVtable(srcTy, vt);
        if (!vt) {
            imported->refused = true;
            return value;
        }
    }

    llvm::Value* hasValue = nullptr;
    llvm::Value* payload = value;
    llvm::Type* payloadTy = value->getType();
    if (nullableValue) {
        // {i8 hasValue, T value} → hasValue bit + the stripped T value.
        hasValue = builder_.CreateICmpNE(
            builder_.CreateExtractValue(value, {0u}),
            llvm::ConstantInt::get(nullablePrimHasValTy(), 0), "box.hasval");
        payload = builder_.CreateExtractValue(value, {1u}, "box.payload");
        payloadTy = payload->getType();
    }

    // fix #7817 / #7844 (§8 "The Object Class" / §8.5 / §8.6 / §8.3, stdlib
    // §2.5 / §2.6, v0.353): the Object surface of a BOXED built-in VALUE type
    // must speak about the VALUE, not about the box — `o.ToString()` renders the
    // value, `o.Equals(o2)` compares by value, `o.GetHashCode()` hashes the
    // value (§8.5 / §8.3), instead of the box's class-default answers (the
    // type's qualified name; §8.3's reference identity).
    //
    // The box's vtable for a built-in value type is therefore the REPLACEMENT
    // `pvtvb$<nm>` (the base `pvt$<nm>` with slots 3/4/5 replaced by thunks that
    // read the box's PAYLOAD) — and it is NOT minted HERE, in the module that
    // happens to box, but EAGERLY, FOR EVERY MODULE, by `setupBoxDescriptors` →
    // `valueBuiltinBoxVtableFor` (src/codegen/LlvmBackend_Setup.cpp), which also
    // repoints the `primBoxVtable_` map entry this function's `boxVtableFor`
    // reads. ⚠ THE REASON IS CROSS-MODULE: `bz_obj_is_string` decides "is this
    // Object a string?" by asking whether the value's word 0 is listed in the
    // CALLING module's `bz$vtable$table`, and that table is built from THAT
    // module's `allVtables_`. A lazily-minted replacement is listed in the
    // boxing module's table only, so a box that CROSSES a module boundary was
    // answered "this is a string" — `o is DateTime` answered False and
    // `o.ToString()` printed garbage bytes, a REGRESSION against the parent
    // (§2.8.3 rule 4: program-wide type identity). Eager minting puts the
    // replacement in EVERY module's table.

    // The box struct { vtable*, i64 rc, payload }. The rc word (#422) sits at a
    // FIXED offset 8 between the vtable word and the payload, so bz_box_release's
    // single runtime offset works for every box regardless of payload size; the
    // payload then lives two words in. Use calloc so any tail padding is zeroed
    // (deterministic box bytes).
    auto* boxTy = llvm::StructType::get(llvm_, {ptrTy(), i64(), payloadTy});
    uint64_t sz = module_->getDataLayout().getTypeAllocSize(boxTy);
    auto emitBox = [&]() -> llvm::Value* {
        llvm::Value* box = builder_.CreateCall(
            callocFn(), {builder_.getInt64(1), builder_.getInt64((int64_t)sz)});
        builder_.CreateStore(vt, box);  // vtable* at offset 0
        // #422 / §28.9: the producer's reference — rc := 1 at offset 8 (the box
        // is a +1 producer, released at scope end when proven non-escaping).
        llvm::Value* rcPtr = builder_.CreateGEP(
            i64(), box, {builder_.getInt32(1)}, "box.rcptr");
        builder_.CreateStore(builder_.getInt64(1), rcPtr);
        // value bytes after the vtable + rc words (offset 16, two words in).
        llvm::Value* pptr = builder_.CreateGEP(
            ptrTy(), box, {builder_.getInt32(2)}, "box.valptr");
        builder_.CreateStore(payload, pptr);
        if (ownsPayload)
            emitPlanLeaves(pptr, componentPlanOf(boxedTypeOf(srcTy)),
                           RcKind::Aggregate, LeafOp::Retain);
        return box;
    };

    if (!nullableValue) {
        // fix #2865 (§8.6/§28.9/§28.3, v0.240): record the mint so a consumer
        // that provably DISCARDS it can reclaim it — see `lastBoxMint_`'s note
        // in LlvmBackend_impl.hpp and its one reader, lowerTypeTest.
        llvm::Value* b = emitBox();
        lastBoxMint_ = b;
        return b;
    }

    // Nullable source: branch on hasValue — box only when present, else null.
    auto* boxBB = llvm::BasicBlock::Create(llvm_, "box.some", currentFn_);
    auto* contBB = llvm::BasicBlock::Create(llvm_, "box.cont", currentFn_);
    llvm::BasicBlock* preBB = builder_.GetInsertBlock();
    builder_.CreateCondBr(hasValue, boxBB, contBB);
    builder_.SetInsertPoint(boxBB);
    llvm::Value* boxed = emitBox();
    llvm::BasicBlock* boxEndBB = builder_.GetInsertBlock();
    builder_.CreateBr(contBB);
    builder_.SetInsertPoint(contBB);
    auto* phi = builder_.CreatePHI(ptrTy(), 2);
    phi->addIncoming(boxed, boxEndBB);
    phi->addIncoming(llvm::ConstantPointerNull::get(ptrTy()), preBB);
    // fix #2865: the nullable arm's mint is the PHI (null when the source was
    // absent — bz_box_release is null-safe, so the reader needs no extra guard).
    lastBoxMint_ = phi;
    return phi;
}


// fix #10179 (§5.1 / §14.2 rule 6 / §11.8, v0.361): is `t` a USER interface —
// a DECLARED interface that is not one of the compiler's synthesized built-in
// interfaces?
//
// The distinction is #10103's: §14.2's constraint table admits a primitive only
// for a bound the standard library declares it against, so a USER interface has
// NO primitive conformance and a generic template over such a bound has no
// reachable substitution (the placeholder it lowers to is never observed). The
// synthesized built-in interfaces (IComparable<T>, IEquatable<T>, …) DO have a
// primitive conformance, so their templates are LIVE at `int` — a placeholder
// there would be an observable wrong answer, and those templates keep their
// own placeholder dispatch (#6907 / #6933) instead.
static bool isUserInterfaceTargetTy(const sema::TypeRef* t) {
    if (!t || t->kind != sema::TypeRef::Kind::Named) return false;
    const sema::TypeSymbol* ts = t->declaration;
    if (!ts || ts->kind != ast::TypeDeclKind::Interface) return false;
    return !ts->isSynthesizedBuiltinInterface;
}


// §8.6: box `v` (the lowered value of `init`) when the declared location
// `declTy` is Object/interface and the source expression is a value type.
// A no-op for reference sources and non-Object/interface targets — the #399
// reference-type Object path (a class pointer coerced to Object stays a bare
// pointer) is preserved by only boxing boxable VALUE sources.
llvm::Value* Emitter::boxForTarget(llvm::Value* v, const sema::TypeRef* declTy,
                                   const ast::Expr* init,
                                   ImportedCalleeBox* imported) {
    // ⚠ MERGE NOTE (#2901 + #2915): the opening guard deliberately does NOT
    // test `!v`. #2915 needs a null `v` to reach the unit rescue below (unit
    // lowers to LLVM `void`, so `lowerExpr` returns nullptr for `()`), and that
    // rescue is placed BEFORE this function's own `!v` bail for exactly that
    // reason. #2901's type-parameter resolution below is null-`v`-safe: it
    // reads only `declTy`.
    if (!declTy || !init) return v;
    // fix #6998 review (§16.3, §5.1, v0.340): a `Range<T>` value reaching an
    // `IEnumerable<T>` location (§16.3: `Range<T>` implements `IEnumerable<T>`).
    // Sema admits the conversion only where the owning frame has a disposal
    // edge — local initializer, call argument, non-`async` return, including a
    // lambda's — and rejects it elsewhere (#7029); this function is the
    // coercion the argument and return sites already call. The by-value
    // `%bz.range` struct has no vtable — passing it raw put 32 bytes where a
    // pointer was read — so it becomes the same owning enumerator the
    // local-decl arm builds. Not a box: `lastBoxMint_` is untouched, so no
    // caller releases it with `bz_box_release`. An already-pointer value was
    // wrapped by an earlier call and passes through.
    if (v && !v->getType()->isPointerTy() &&
        isRangeToIEnumerableCoercion(ctx_.exprType(*init), declTy))
        return wrapRangeAsOwnedIEnumerable(v, ctx_.exprType(*init), declTy);
    // fix #10808 (§4.6 / §5.1 / §29.2; stdlib §9.6, v0.363): a `string`
    // reaching an `IEnumerable<char>` location. This function is the ONE
    // coercion the local-declaration, argument, return and assignment faces
    // all call (the `Range<T>` arm above is its precedent: the same
    // `IEnumerable<T>` coercion, the same four faces, the same reason it
    // sits BEFORE the `isObjectOrInterfaceTarget` gate — a declaration-less
    // `IEnumerable<T>` is not an "interface target" for §8.6's boxing, but
    // it IS a location this conversion must realize).
    //
    // `string` implements `IEnumerable<char>` (stdlib §9.6; §4.6), so §5.1
    // admits the conversion — but a string's run-time representation is a
    // BARE `bz_string*` (its first word is the `char* data`, not a vtable),
    // and the interface dispatch read that word as a vtable: MEASURED on
    // r30-c1 (6714958fc), `scripts/agent_check.sh --probe --asan` on
    // `var e: IEnumerable<char> := "abc"; for var c in e do … end for;` gave
    // `ERROR: AddressSanitizer: global-buffer-overflow … READ of size 8 … in
    // main` and the program never printed its count. The conversion must
    // produce a value the dispatch can iterate, so the string's code points
    // are materialized and wrapped in the vtable-backed enumerator — see
    // `wrapStringAsIEnumerable`.
    if (v && v->getType()->isPointerTy() &&
        isStringToCharEnumerableCoercion(declTy, init))
        return wrapStringAsIEnumerable(v, declTy);
    // fix #2901 (§8.6 / §14.1, v0.240): resolve a bare TYPE-PARAMETER target
    // through the active monomorphization before classifying it. §8.6 states,
    // verbatim: "When a value type is used where `Object` (or an interface
    // implemented by the value type) is expected, the value is **boxed**: a
    // heap-allocated wrapper holds the value. Boxed values are runtime-managed
    // ([§28.9])." Under `Nm<IArea>(rb)` the formal `v: T` IS "an interface
    // implemented by the value type" — but only after substitution. Before it,
    // `declTy` is the bare `T` ref (Named, `declaration == nullptr`), which
    // `isObjectOrInterfaceTarget` cannot classify, so it answered "not an
    // Object/interface target" and the box was skipped for EVERY generic
    // parameter at EVERY call site.
    //
    // This is the exact mirror of what #1279 already did on the SOURCE side a
    // few lines below (a `T` bound to a value type, returned where `Object` is
    // expected, must be boxed as its concrete type). The two halves were never
    // symmetric: the source got its substitution, the target never did.
    //
    // The gate stays a PROPERTY, not a list: after resolution the same
    // `isObjectOrInterfaceTarget` decides, so nothing is admitted that a
    // written-out `Object`/interface target would not admit. A bare `T` bound
    // to a value type, a class, or nothing at all resolves to something that
    // predicate still rejects, leaving those paths byte-identical.
    if (!isObjectOrInterfaceTarget(declTy)) {
        const sema::TypeRef* concreteTarget = resolveTypeParamRef(declTy);
        if (concreteTarget == declTy ||
            !isObjectOrInterfaceTarget(concreteTarget))
            return v;
        declTy = concreteTarget;
    }
    const sema::TypeRef* srcTy = ctx_.exprType(*init);
    // fix #7075 (§41.1, §38.3, v0.390): a borrowing array that holds a
    // reference per element (an `Array<string>`, an array of function values)
    // gives each back at its disposal, and only its static type says so. That
    // type ends here, at an `Object` or interface location, so the header takes
    // the record that the array's `Dispose` slot reads; a list and a table have
    // theirs from `stampErasedDisposalRecord`. A typed free hands its own
    // element release over and does not read the record.
    if (v && v->getType()->isPointerTy() && isCollectionTypeName(srcTy) &&
        !common::isOwningPrefixedName(builtinTypeName(srcTy))) {
        const Disposal typed = buildCollectionTempDisposal(nullptr, srcTy);
        llvm::Value* release = typed.collectionElemDisposer;
        if (!release && !srcTy->genericArgs.empty() &&
            isFunctionElementSlotPaired(srcTy, srcTy->genericArgs[0]))
            release = functionElementReleaseThunk();
        if (typed.collection && release)
            builder_.CreateCall(
                runtime_.declare("bz_array_set_elem_disposer",
                                 llvm::Type::getVoidTy(llvm_),
                                 {ptrTy(), ptrTy()}),
                {v, release});
    }
    // fix #6320 (§8.6 / §9.4 / §35.1, v0.338): sema leaves a record/choice
    // `this` untyped (see lowerWith), so its source type is the receiver's
    // own. `v` is the loaded receiver value (lowerExpr), boxed like any other
    // record or choice value. A generic receiver takes its type arguments from
    // the active substitution; with any one unbound, nothing is boxed.
    sema::TypeRef thisSrcTy;
    if (!srcTy) {
        auto* tid = dynamic_cast<const ast::IdentifierExpr*>(init);
        const sema::TypeSymbol* rec =
            tid && (tid->name == "this" || tid->name == "base")
                ? currentReceiverRecordType()
                : nullptr;
        bool bound = rec && v && !v->getType()->isPointerTy();
        if (bound) {
            for (const sema::Symbol* gp : rec->genericParams) {
                auto it = gp ? subst_.semaTypes().find(gp->name)
                             : subst_.semaTypes().end();
                if (it == subst_.semaTypes().end() || !it->second) {
                    bound = false;
                    break;
                }
                thisSrcTy.genericArgs.push_back(
                    const_cast<sema::TypeRef*>(it->second));
            }
        }
        if (bound) {
            thisSrcTy.kind = sema::TypeRef::Kind::Named;
            thisSrcTy.declaration = const_cast<sema::TypeSymbol*>(rec);
            srcTy = &thisSrcTy;
        }
    }
    // fix #10608 (§8.1 / §8.6, stdlib §2.1 / §7.4, v0.361): the CONSOLE
    // STREAM's `Object` VIEW at a general `Object` UPCAST.
    //
    // stdlib §7.4 declares `public abstract class TextReader` and `public
    // abstract class TextWriter` — CLASSES. So §8.1 ("`Object` is the
    // universal root. Every type derives from it: classes … directly through
    // the inheritance chain") makes a console stream an `Object` by
    // INHERITANCE, and §8.6's BOXING rules — which govern VALUE types — do
    // NOT apply to it: a `TextWriter` in an `Object`-typed position is an
    // ordinary reference upcast.
    //
    // But a console-stream VALUE is the i32 standard-stream DESCRIPTOR
    // (`lowerTypeRef` answers `i32` for `TextWriter`), NOT a heap reference,
    // so the upcast had NOTHING to carry: the call site lowered the argument
    // as `i32` while the callee's `Object` formal is a `ptr` — malformed IR
    // ("Call parameter type does not match function signature! / IR
    // verification failed"), and the LOCAL position degraded instead of
    // failing loudly (a zero-initialised slot behind #2434's note, so
    // `o.ToString()` emitted nothing at all). MEASURED on r30-c1 @
    // 012af5805: the issue's literal repro emitted exactly that malformed IR.
    //
    // THE `Object` VIEW. It is the runtime-owned SINGLETON that the stream
    // denotes (`bz_console_stream_object`, fix #10521): stdlib §2.1 / §7.4
    // admit exactly ONE `TextReader` instance (`Console.In`) and exactly the
    // two `TextWriter`s (`Console.Out` / `Console.Error`), so the descriptor
    // decides WHICH object and the object is the SAME one every time —
    // `Console.Out` and a `TextWriter` local holding it are ONE value, and
    // §8.3's reference equality says so. The object's class slot carries the
    // runtime's `TextWriter` / `TextReader` tag, so the ordinary vtable
    // dispatch IS the `Object` view — exactly the `Random` shape (stdlib
    // §2.7) and the `Stream` shape (#10513) — and §8.5's class default (the
    // type's qualified name) is what `o.ToString()` reads.
    //
    // OWNERSHIP. The object is STATIC storage in the runtime, so there is
    // nothing to release: the runtime's `bz_obj_is_tagged_builtin` answers
    // "a tagged built-in" for it (#10521's `bz_word0_is_builtin_vtable`
    // entries), and `emitObjectSlotDisposal`'s tagged arm discharges NOTHING
    // for a tagged built-in that is not an array — so an `Object` slot
    // holding it is neither disposed nor reclaimed, and the value is a
    // BORROW of the singleton (§26.7's rule for a value the program does not
    // own).
    //
    // THE TWO SOURCE SHAPES. (a) The SYNTACTIC property read (`Console.Out`
    // / `Console.Error` / `Console.In`), which sema leaves UNTYPED outside a
    // call-argument position (§2.1's rule) — so the source type cannot
    // classify it, and `syntacticConsoleStreamRef` does. (b) The TYPED
    // source — a `TextWriter` / `TextReader` local, parameter, field or call
    // result — whose value IS the descriptor. Both produce the SAME object.
    //
    // ⇒ THE TARGET is the discriminator: only an `Object` slot (nullable or
    // not — `Object?` is the same pointer slot) is converted. An interface
    // target is NOT (a console stream implements no user interface), and a
    // `TextWriter`-typed slot is NOT (that is the descriptor's own slot —
    // #7792's general `TextWriter` value, a separate defect).
    if (declTy->kind == sema::TypeRef::Kind::Primitive &&
        declTy->primitive == sema::PrimitiveType::Object &&
        v && v->getType()->isIntegerTy(32)) {
        bool reader = false;
        bool isStream = false;
        ConsoleStreamRef cs = syntacticConsoleStreamRef(ctx_, init);
        if (cs.fd >= 0) {
            reader = cs.reader;
            isStream = true;
        } else if (srcTy && srcTy->kind == sema::TypeRef::Kind::Named &&
                   !srcTy->declaration && !srcTy->nullable &&
                   (srcTy->headName() == "TextWriter" ||
                    srcTy->headName() == "TextReader")) {
            reader = srcTy->headName() == "TextReader";
            isStream = true;
        }
        if (isStream) {
            auto* objFn = runtime_.declare("bz_console_stream_object", ptrTy(),
                                           {i32(), i32()});
            return builder_.CreateCall(
                objFn, {v, builder_.getInt32(reader ? 0 : 1)}, "console.obj");
        }
    }
    if (!srcTy) return v;
    // fix #2915 (§4.7 / §8.6 "Boxing of the unit value", v0.240): the unit
    // source is the one boxable kind with NO lowered value — `()` lowers to
    // LLVM `void`, so `lowerExpr` returns nullptr for it and every caller's
    // `if (v)` guard skipped the box, leaving the `Object` slot zero — the NULL
    // reference. §4.7 is explicit that `var o: Object := ();` "produces a boxed
    // `()`", and §8.1 lists the unit type among the kinds that derive from
    // Object via boxing; neither reading §8.6 permits (interned or fresh) is
    // satisfiable by null. Handled BEFORE the `!v` bail below for exactly that
    // reason. Callers that already had a value are untouched.
    //
    // ⚠ The `!v` in this condition is load-bearing, not defensive. Several
    // positions call boxForTarget TWICE on the same argument (the arm that
    // rescues the null value, then the shared boxing site downstream); without
    // it the second call minted a SECOND wrapper and the first leaked —
    // measured under LSan as 48 bytes in 2 allocations for `p := ();` and for
    // `Take(())`, against 24/1 and 0/0 for the same shapes with an `int`. With
    // it, the second call reaches the "already a pointer" bail below and the
    // count matches the int baseline exactly.
    if (!v && srcTy->kind == sema::TypeRef::Kind::Unit && !srcTy->nullable)
        return boxUnitValue();
    if (!v) return v;
    // #1279 / §8.6 / §14.1: a generic value-type parameter `T` / `T?` (declared
    // `where T: value`) returned where `Object`/`Object?` is expected must be
    // boxed like its CONCRETE monomorphized type. Under an active
    // monomorphization the source's sema type is still the bare type-parameter
    // ref (declaration == null), which isBoxableValueType / isNullableValueTy do
    // not recognise as a value type — so the box was skipped and the raw
    // `{i8, T}` / `T` value was `ret`'d into the `ptr` (Object) return (IR-verify
    // failure). Resolve the parameter to its concrete value type first (reusing
    // the #567/#568 substitution helpers), then box that.
    sema::TypeRef concrHolder;
    if (srcTy->kind == sema::TypeRef::Kind::Named && !srcTy->declaration) {
        if (srcTy->nullable) {
            if (nullableTypeParamConcrete(srcTy, concrHolder)) srcTy = &concrHolder;
        } else if (const sema::TypeRef* c = resolveTypeParamRef(srcTy);
                   c && c != srcTy) {
            srcTy = c;
        }
    }
    // fix #10179 (§5.1 / §14.2 rule 6 / §11.8, v0.361): the SOURCE is still a
    // BARE TYPE PARAMETER after the #1279 resolution above — there is NO active
    // substitution for it, so this is the ERASED (unspecialised) TEMPLATE, whose
    // type parameters are erased to the `int` (i32) placeholder (§11.8 leaves
    // the realisation strategy open; the erased template is an implementation
    // choice).
    //
    // §14.2 admits a RECORD for an interface bound, and a record arrives BY
    // VALUE where a class arrives as a pointer, so there is no uniform erased
    // representation: the #6870 reference erasure covers the `class`-bound and
    // the class-type-bound shapes, and the INTERFACE-bound shape is the part
    // #6870 leaves OPEN. ⇒ So inside the template a `T`-typed value is an i32,
    // and §5.1's "a type parameter converts to an interface its constraints
    // guarantee conformance to" (§14.2 rule 6) has NOTHING TO CONVERT: the
    // placeholder cannot become an interface reference.
    //
    // ⇒ MEASURED, the placeholder reached the callee as an i32 where the
    // interface reference (a `ptr`) was expected — at a CALL-ARGUMENT position
    // "Call parameter type does not match function signature!" and at a RETURN
    // position "Function return type does not match operand type of return
    // inst!" — malformed IR, and the compile ABORTED on a legal program (§5.1
    // admits the conversion).
    //
    // THE FIX.  The template lowers the conversion to the PLACEHOLDER of the
    // TARGET's representation — the null of the interface reference — the same
    // placeholder #10103's erased-template bound-member call lowers to, and the
    // same one the enclosing return already degrades to.
    //
    // ⇒⇒ WHY THE PLACEHOLDER IS UNOBSERVABLE (#10103's argument).  The erased
    // template is reachable only by a substitution that FITS the i32
    // placeholder (the #1943 / #428 width gate) — a primitive-width type. A
    // USER interface admits no primitive, so a template whose TARGET is a user
    // interface has NO reachable substitution: the SPECIALISED body — the one
    // that runs — converts the concrete value (a class pointer directly, a
    // record through a §8.6 box).
    //
    // ⇒ The TARGET is the discriminator, not the source's constraint: §5.1's
    // conversion is admitted only where the source's constraints guarantee the
    // conformance, so the target's being a user interface already implies that
    // guarantee, and reading the constraint set here would only re-derive it
    // (and would have to re-derive the INHERITED one an override that omits
    // its `where` clause carries).
    //
    // ⇒ The VALUE's shape is the second half of the predicate: the source's
    // erased representation is the PLACEHOLDER — the i32 for a non-nullable
    // type parameter, the `{i8, i32}` tagged form for a nullable one — and a
    // CONCRETE source (a class pointer, a record by value) is never the
    // placeholder, so it is left to the §8.6 boxing path above.
    if (isUserInterfaceTargetTy(declTy) &&
        srcTy->kind == sema::TypeRef::Kind::Named && !srcTy->declaration) {
        llvm::Type* want = lowerTypeRef(declTy);
        if (want && want->isPointerTy() && want != v->getType()) {
            llvm::Type* payload = slotPayloadTy(v->getType());
            const bool placeholder =
                v->getType()->isIntegerTy() ||
                (payload != v->getType() && payload->isIntegerTy());
            if (placeholder)
                return llvm::Constant::getNullValue(want);
        }
    }
    // Only box a value-typed source. A reference source (class/interface/
    // string/Object) already lowers to a pointer and reaches Object directly.
    // fix #5978 (§8.1 / §12.7, v0.338): a function value reaches `Object`
    // "via [its] reference-type heap representation" — not a box — but the
    // cell base's word 0 is the code pointer, which every `Object` operation
    // would read as a vtable (`o is string` answered true and `o.ToString()`
    // freed the cell as a string). Hand the slot the cell's object view.
    if (srcTy->kind == sema::TypeRef::Kind::Function &&
        declTy->kind == sema::TypeRef::Kind::Primitive &&
        v->getType()->isPointerTy())
        return isFnValuedExpr(*init) ? fnValToObjectView(v) : v;
    // §14.1: a type that names a type parameter below its head (`[2]T`) is
    // classified, like the bare `T` above, by its instantiation.
    srcTy = types_->substitute(srcTy, subst_.semaTypes());
    if (!isBoxableValueType(srcTy) && !isNullableValueTy(srcTy)) return v;
    // The lowered value must be a scalar/struct (a value), not already a ptr
    // (which would mean it was lowered as a reference — leave it alone).
    if (v->getType()->isPointerTy() && !isNullableValueTy(srcTy)) return v;
    return boxValue(v, srcTy, imported);
}


// fix #10661 (§8.6 *Boxing of values* / §2.8.3 rule 4, v0.362): the vtable a
// §8.6 box must carry to cross into an IMPORTED callee — see the declaration.
//
// The runtime recognises a vtable of ANY module of the program (the
// program-wide vtable index, #10219 / #10261), so the question left is the
// box's IDENTITY in the callee's module: its type tests compare the box's
// descriptor chain against the descriptors THAT module names, and `Equals`
// on two boxes of one type must see one vtable.
llvm::GlobalVariable* Emitter::importedCalleeBoxVtable(
        const sema::TypeRef* srcTy, llvm::GlobalVariable* ownVt) {
    if (!srcTy || !ownVt) return nullptr;
    using K = sema::TypeRef::Kind;
    // §8.6: "The nullable wrapper is stripped during boxing" — the box's
    // identity is the non-nullable type's.
    sema::TypeRef bare = *srcTy;
    bare.nullable = false;
    // `pvt$<nm>` / `pvtvb$<nm>`: linkonce_odr, one address program-wide.
    if (valueBuiltinBoxName(&bare)) return ownVt;
    if (bare.kind == K::Primitive) return ownVt;
    // The entry's box vtable is one per program (ensureDictEntryBoxVtable).
    if (isDictEntryRecordTy(&bare)) return ownVt;
    // fix #11371 (round 3) (§8.6 / §2.8.3 rule 4 / §31.4 / stdlib §2.15,
    // v0.376): the WHOLE built-in record family crosses with the vtable of
    // THIS module's mint — the same footing the entry has just above.
    //
    // A built-in record's box vtable (and its descriptor) are minted under
    // the type's FULL §2.8.3 rule-4 identity as a `linkonce_odr` global, so
    // every module's copy of ONE instantiation merges into ONE address
    // program-wide — exactly the entry's, and exactly the `Range<T>`'s
    // (#10782's arm just below). So the callee CAN name the type and
    // recognise the box this module minted.
    //
    // Without this the arm below ("a declaration-less Named built-in … stays
    // REFUSED") fired for the built-in records, and passing one to an
    // IMPORTED member's `Object` parameter was refused outright — a §8.6
    // boxing the spec requires, refused because the box's identity was
    // looked up through the USER-declaration path, which a built-in record
    // (no user `ast::TypeDecl`) never has.
    //
    // ONE predicate for the family (`sema::isBuiltinRecordWithComponents`).
    if (sema::isBuiltinRecordWithComponents(&bare)) return ownVt;
    // An INLINE ARRAY, a SPAN and the unit value box with a vtable and a
    // descriptor minted on demand PER MODULE and with no exported twin: the
    // callee cannot recognise such a box, so they stay REFUSED.
    if (bare.kind != K::Named || !bare.declaration) return nullptr;
    // fix #10782 (§8.6 / §2.8.3 rule 4, v0.363): a `Range<T>` boxes like every
    // other value type (§8.6 "Boxing of `Range<T>`") — its box vtable is
    // minted on demand and is now PROGRAM-WIDE (linkonce_odr, see
    // ensureRangeBoxVtable), and the callee can name the type, so the box
    // crosses with the vtable of THIS module's mint.
    if (rangeBoxable(&bare)) return ownVt;
    const sema::TypeSymbol* ts = bare.declaration;
    if (ts->kind != ast::TypeDeclKind::Record &&
        ts->kind != ast::TypeDeclKind::Enum &&
        ts->kind != ast::TypeDeclKind::Choice)
        return nullptr;
    // A type THIS module declares: no module compiled before this one can
    // name it, so the callee reaches the box only through the box's own
    // vtable slots and descriptor chain — the same footing a class instance
    // this module declares already crosses on.
    if (!ctx_.isImported(ts)) return ownVt;
    // An IMPORTED type: this module's own box vtable for it is an internal
    // copy. The exporter's is exported, and declared here (declareVtables),
    // for a public non-generic record/enum/choice only (#2797's gate).
    //
    // fix #10782 (§8.6 / §2.8.3 rule 4, v0.363): a CHOICE joins the
    // record/enum here — the exporter mints its box vtable under the SAME
    // export gate (setupBoxDescriptors Pass D: a public, non-generic type's
    // box vtable is `bvt$box$<module>.<Type>`, ExternalLinkage), so the box
    // that crosses into the imported callee carries the vtable the callee's
    // own module emits and recognises (§2.8.3 rule 4: one runtime type
    // identity, whichever artifact produced the value).
    //
    // fix #10782: an imported GENERIC RECORD keeps its OWN per-instantiation
    // box vtable (minted by specializedBoxVtableFor, linkonce_odr under the
    // instantiation's full §2.8.3 rule-3 identity, so every module's copy of
    // ONE instantiation merges and two types never do): the exporter mints one only for the
    // instantiations IT uses, so there is no exported twin to name (an
    // undefined symbol at link time). What the callee compares is the box's
    // DESCRIPTOR chain, and the per-instantiation descriptor IS program-wide
    // (`td$<Type>_<args>`, linkonce_odr — the #3359 precedent), so the
    // callee's `is Gen<int>` answers for the box the importer minted.
    //
    // ONLY a RECORD takes that arm: a generic CHOICE or ENUM has no
    // per-instantiation box vtable (specializedBoxVtableFor is the record's
    // factory) and no exported twin either (#2797's gate is non-generic), so
    // it keeps the refusal below.
    if (ts->visibility != ast::Visibility::Public)
        return nullptr;
    if (ts->kind == ast::TypeDeclKind::Record &&
        !ts->genericParams.empty())
        return ownVt;
    llvm::GlobalVariable* exported =
        module_->getNamedGlobal("bvt$box$" + type_identity::mangledTypeName(ts));
    return exported && exported->isDeclaration() ? exported : nullptr;
}


llvm::Value* Emitter::boxValueArgForImportedFormal(
        llvm::Value* v, const sema::TypeRef* formalTy, const ast::Expr* arg) {
    if (!v || !formalTy || !arg) return v;
    // A value that already is a pointer is what this path always passed: a
    // class instance, a string, a function value, a nullable reference, an
    // enumerable an earlier conversion wrapped. Untouched.
    if (v->getType()->isPointerTy()) return v;
    // The WRITTEN formal decides. A type-parameter formal is not resolved
    // here: the imported arm lowers its arguments before the callee's own
    // substitution is installed, so a name could resolve through the
    // CALLER's binding of a like-named parameter.
    if (!isObjectOrInterfaceTarget(formalTy)) return v;
    const sema::TypeRef* argTy = ctx_.exprType(*arg);
    // §16.3: a `Range<T>` at an `IEnumerable<T>` formal is converted by its
    // own rule (the owning enumerator, with its disposal — #6998), never by
    // §8.6's box.
    if (argTy && isRangeToIEnumerableCoercion(argTy, formalTy)) return v;
    ImportedCalleeBox imported;
    // Nothing discharges this box (see the declaration), so the mint must not
    // be left where a later argument-box consumer would adopt it.
    llvm::Value* savedBoxMint = lastBoxMint_;
    lastBoxMint_ = nullptr;
    llvm::Value* boxed = boxForTarget(v, formalTy, arg, &imported);
    lastBoxMint_ = savedBoxMint;
    if (!imported.refused && boxed && boxed->getType()->isPointerTy())
        return boxed;
    // Refused above, or a value §8.6's helper has no box for at all: either
    // way the callee's reference parameter cannot take what is left, and the
    // call would be malformed IR. Say so at the argument.
    ctx_.diagnostics().report(
        Severity::Error, arg->span.begin,
        "passing " +
            (argTy ? "a `" + sema::spellTypeRefWithArgs(argTy) + "` value"
                   : std::string("this value")) +
            " to the `" + sema::spellTypeRefWithArgs(formalTy) +
            "` parameter of an imported member is not yet supported: the "
            "argument has to be boxed there (§8.6), and this module cannot "
            "mint a box of that type the declaring module would recognise "
            "(§2.8.3 rule 4)");
    return llvm::ConstantPointerNull::get(ptrTy());
}


// fix #10783 (§8.1 / §12.7 *Function-typed targets*, §27.7.1, v0.363): a
// FUNCTION VALUE at an IMPORTED member's `Object` formal must reach the
// callee as the cell's OBJECT VIEW, not as the cell base.
//
// WHY. §8.1: "function types reaching `Object` ... via their reference-type
// heap representation". The representation a function value presents at
// `Object` is the cell's object-view HEADER (the runtime's `bz_fnval_vtable`
// at word 0, the formed type's descriptor at word 1 — #5978). The CELL BASE
// is not that representation: its word 0 is the closure's CODE pointer.
//
// The LOCAL callee path already converts (`boxForTarget` → `fnValToObjectView`),
// but the IMPORTED callee's argument list is hand-built (#1221: no
// reconstructed AST, so `buildOrderedArgs` — and its `boxForTarget` — never
// ran), and the twin helper here SKIPPED every pointer-typed argument
// ("a class instance, a string, a function value, a nullable reference ... Untouched").
// So the cell BASE crossed the module boundary.
//
// MEASURED (issue #10783): the callee's `x is string` answered `True` — the
// runtime's `bz_obj_is_string` reads word 0 and finds a code pointer, which is
// no vtable, which is exactly how it recognises a string — and `x as string`
// then handed the cell back as a `bz_string*`, so the program SEGFAULTED. The
// local twin of the same program answered `False`, because the local path
// converts.
//
// The conversion is `bz_fnval_as_object`, the runtime's own idempotent
// "give me the object view of this cell" (a cell already presenting the view
// is returned unchanged), so it is safe on a value that was converted before.
//
// §12.7 *Function-typed targets* is the other half of the story: a test
// against a FUNCTION type is decided by the identity of the formed type, read
// from word 1 of the view — so the view is what carries it across.
llvm::Value* Emitter::fnValViewForImportedFormal(
        llvm::Value* v, const sema::TypeRef* formalTy, const ast::Expr* arg) {
    if (!v || !formalTy || !arg) return v;
    // Only a reference-typed value can be a function value's cell.
    if (!v->getType()->isPointerTy()) return v;
    // Only an `Object` formal takes a function value: §8.1 gives the function
    // type its `Object` membership "via [its] reference-type heap
    // representation", and no interface is implemented by a function type.
    if (!resolvesToObject(formalTy)) return v;
    // The SOURCE decides: the argument's own static type is the function
    // type. `isFnValuedExpr` reads the same type (and rules out the `??`
    // shape whose right operand is not a function value).
    if (!isFnValuedExpr(*arg)) return v;
    return fnValToObjectView(v);
}


void Emitter::boxValueArgsForImportedCallee(
        sema::MethodSymbol* ms, std::vector<llvm::Value*>& args,
        const std::vector<const ast::Expr*>* argExprs) {
    if (!ms || !argExprs || !ctx_.hasImports() || !ctx_.isImported(ms))
        return;
    const std::size_t off = symbol_queries::isStaticMethod(ms) ? 0u : 1u;
    if (args.size() != off + ms->params.size()) return;
    // Where the callee's own declaration is at hand (a direct call), ITS
    // parameter type decides: only a pointer parameter handed a non-pointer
    // value is boxed — the very call the verifier refused. A dispatched call
    // (no declaration here) goes by the formal alone.
    llvm::FunctionType* fnTy = nullptr;
    if (auto it = methodFns_.find(ms);
        it != methodFns_.end() && it->second)
        fnTy = it->second->getFunctionType();
    if (fnTy && fnTy->getNumParams() != args.size()) return;
    for (std::size_t ai = off; ai < args.size(); ++ai) {
        if (ai >= argExprs->size() || !(*argExprs)[ai]) continue;
        if (!args[ai]) continue;
        auto* ps = dynamic_cast<sema::ParameterSymbol*>(ms->params[ai - off]);
        if (!ps || isByRefMod(ps->modifier)) continue;
        // fix #10783 (§8.1 / §12.7 *Function-typed targets*, v0.363): a
        // FUNCTION VALUE at this formal crosses as the cell's object view.
        // It is a pointer, so it never reaches the §8.6 value box below —
        // and before this it crossed as the cell BASE, which the callee read
        // as a string.
        if (args[ai]->getType()->isPointerTy()) {
            args[ai] = fnValViewForImportedFormal(
                args[ai], ps->resolvedDeclType, (*argExprs)[ai]);
            continue;
        }
        if (fnTy && !fnTy->getParamType(ai)->isPointerTy()) continue;
        args[ai] = boxValueArgForImportedFormal(args[ai], ps->resolvedDeclType,
                                                (*argExprs)[ai]);
    }
}


// fix #5978 (§8.1 / §27.7.1, v0.338): see `fnAtObject_`. The operands of `e`
// that sit where an `Object` is expected.
namespace {

// fix #5978 (§8.1 / §27.7.1, v0.338): the builtin members whose parameter is
// DECLARED at the receiver's own element / key / value type parameter
// (Bezel_Standard_Library.md, each type's declaration) — the positions where
// an argument meets an `Object` slot when that parameter is bound to
// `Object`. The compiler holds no signatures for builtin members, so the
// table is keyed on (receiver head type, member, parameter) and lists each
// (callee, parameter) pair explicitly: a head type that is not listed has no
// site, and a parameter of FUNCTION type (an event handler, a predicate, a
// comparer, a factory) is never listed — its argument is a function value
// used as one. `"new"` is the constructor, `"[]"` the indexer.
struct FnObjSite {
    std::string_view head, member;
    int arg;                    // positional index of the parameter
    std::string_view param;     // its declared name (a named argument)
    int slot;                   // which type argument of the receiver it is
    // Does the built-in COMPARE its occupants with this argument? The scan
    // keep (`keepFnValueAtObjectScan`) is for a compared position only: the
    // comparison is a user `Equals` / `GetHashCode`, which may keep the
    // argument anywhere, so the call site keeps a reference of its own
    // (§28.9, v0.361). A position the built-in only STORES into is not
    // compared: the store's own take is the slot's reference (§28.11,
    // v0.361), and a store that does not happen (`TryAdd` on a present key,
    // stdlib §4.8, v0.361) takes the value by no rule at all — a reference of
    // its own there is one nothing gives back (#10436).
    bool compared = true;
};
constexpr FnObjSite kFnObjSites[] = {
    {"ICollection", "Add", 0, "item", 0},
    {"ICollection", "Contains", 0, "item", 0},
    {"ICollection", "Remove", 0, "item", 0},
    {"IList", "Add", 0, "item", 0},
    {"IList", "Contains", 0, "item", 0},
    {"IList", "Remove", 0, "item", 0},
    {"IList", "Insert", 1, "item", 0},
    {"Array", "new", 1, "fill", 0},
    {"Array", "Add", 0, "item", 0},
    {"Array", "Insert", 1, "item", 0},
    {"Array", "Remove", 0, "item", 0},
    {"Array", "Contains", 0, "item", 0},
    {"Array", "IndexOf", 0, "item", 0},
    {"Array", "LastIndexOf", 0, "item", 0},
    {"Set", "Add", 0, "item", 0},
    {"Set", "TryAdd", 0, "item", 0},
    {"Set", "Contains", 0, "item", 0},
    {"Set", "Remove", 0, "item", 0},
    {"LinkedList", "Add", 0, "item", 0},
    {"LinkedList", "Contains", 0, "item", 0},
    {"LinkedList", "Remove", 0, "item", 0},
    {"LinkedList", "AddFirst", 0, "item", 0},
    {"LinkedList", "AddLast", 0, "item", 0},
    {"LinkedList", "AddBefore", 1, "item", 0},
    {"LinkedList", "AddAfter", 1, "item", 0},
    {"LinkedList", "Find", 0, "item", 0},
    {"Stack", "Push", 0, "item", 0},
    {"Stack", "Contains", 0, "item", 0},
    {"Queue", "Enqueue", 0, "item", 0},
    {"Queue", "Contains", 0, "item", 0},
    {"ArraySpan", "IndexOf", 0, "value", 0},
    {"ArraySpan", "Contains", 0, "value", 0},
    {"ArraySpan", "Fill", 0, "value", 0},
    {"ReadOnlyArraySpan", "IndexOf", 0, "value", 0},
    {"ReadOnlyArraySpan", "Contains", 0, "value", 0},
    {"Dictionary", "[]", 0, "key", 0},
    {"Dictionary", "Add", 0, "key", 0},
    {"Dictionary", "Add", 1, "value", 1, /*compared=*/false},
    {"Dictionary", "TryAdd", 0, "key", 0},
    {"Dictionary", "TryAdd", 1, "value", 1, /*compared=*/false},
    {"Dictionary", "ContainsKey", 0, "key", 0},
    {"Dictionary", "Contains", 0, "key", 0},
    {"Dictionary", "Remove", 0, "key", 0},
    {"Dictionary", "TryGetValue", 0, "key", 0},
    {"Dictionary", "GetOrNull", 0, "key", 0},
    {"Dictionary", "GetOrAdd", 0, "key", 0},
    {"Counter", "Increment", 0, "key", 0},
    {"Counter", "CountOf", 0, "key", 0},
    {"Counter", "Contains", 0, "key", 0},
    {"Counter", "Remove", 0, "key", 0},
    {"EventSource", "Raise", 0, "payload", 0},
    {"SharedEventSource", "Raise", 0, "payload", 0},
    {"AsyncEventSource", "RaiseAsync", 0, "payload", 0},
    {"TaskCompletionSource", "SetResult", 0, "result", 0},
    {"TaskCompletionSource", "TrySetResult", 0, "result", 0},
};

// The receiver type argument `(head, member)`'s parameter at position `arg`
// (or named `name`) is declared at, or -1. `compared` (when asked) reports
// whether the built-in COMPARES its occupants with that parameter: the scan
// keep's condition (`keepFnValueAtObjectScan`).
int fnObjSiteSlot(std::string_view head, std::string_view member,
                  std::size_t arg, std::string_view name,
                  bool* compared = nullptr) {
    for (const FnObjSite& s : kFnObjSites) {
        if (s.head != head || s.member != member) continue;
        if (name.empty() ? static_cast<std::size_t>(s.arg) == arg
                         : s.param == name) {
            if (compared) *compared = s.compared;
            return s.slot;
        }
    }
    return -1;
}

}  // namespace

// The builtin generic type `t` names, as the table spells its head, with its
// type arguments; null for a user type or a non-generic one.
const sema::TypeRef* Emitter::fnObjSiteReceiver(const sema::TypeRef* t,
                                                std::string_view& head) {
    if (t) t = resolveTypeParamRef(t);
    if (!t || t->kind != sema::TypeRef::Kind::Named || t->genericArgs.empty())
        return nullptr;
    // Builtin heads only (the test `isCollectionTypeName` makes): a user
    // type's arguments are converted against its declared formals.
    if (t->declaration &&
        (t->declaration->decl || !t->declaration->moduleName.empty()))
        return nullptr;
    head = builtinTypeName(t);
    return head.empty() ? nullptr : t;
}

// fix #10670 (§28.9 / §28.11, v0.361): the built-in collections whose
// `Object` element / key slot the RUNTIME pairs (`bz_seq_objfn_pair` /
// `bz_dict_objfn_pair` / `bz_llist_objfn_pair`): their store takes a
// reference of its own, so the scan keep's reference of its own is the
// SLOT's and the call site may give it back where the member stores
// NOTHING (a compare-only member, a `TryAdd` on a present element or key, a
// duplicate `Add`).
//
// The other compared positions may NOT: a member that DISPATCHES the value
// (an event source's payload, a task's result) hands the runtime a COPY of
// the pointer and uses it after the call, and a USER collection's
// `Object`-typed field store takes no reference of its own (#10254's
// family) — in both the caller's reference is what keeps the value alive, so
// giving it back would leave a dangling pointer (a use-after-free).
bool fnObjSiteGivesBack(std::string_view head) {
    return head == "Set" || head == "Dictionary" || head == "Array" ||
           head == "Stack" || head == "Queue" || head == "LinkedList";
}

void Emitter::noteFnAtObjectArgs(const sema::TypeRef* recv,
                                 std::string_view member,
                                 const std::vector<ast::CallArgument>& args) {
    std::string_view head;
    recv = fnObjSiteReceiver(recv, head);
    if (!recv) return;
    const bool givesBack = fnObjSiteGivesBack(head);
    for (std::size_t i = 0; i < args.size(); ++i) {
        const ast::Expr* a = args[i].value.get();
        if (!a) continue;
        bool compared = true;
        const int slot =
            fnObjSiteSlot(head, member, i, args[i].name, &compared);
        if (slot >= 0 &&
            static_cast<std::size_t>(slot) < recv->genericArgs.size())
            noteFnAtObject(a, recv->genericArgs[slot], /*namedSlot=*/false,
                           /*scanned=*/compared,
                           /*giveBack=*/compared && givesBack);
    }
}

// A literal's elements are stores into the collection it builds: its elements
// at the element type, a dictionary literal's keys and values at the key and
// value types. A literal is not a general expression (§15.4) — `lowerExpr`
// answers null for one and each materializer lowers the elements against the
// target it was handed — so the materializers call this with that target. (A
// spread element is a collection, never a function value: left alone at
// apply.)
void Emitter::noteFnAtObjectLiteral(const ast::CollectionLiteralExpr& cl,
                                    const sema::TypeRef* collTy) {
    std::string_view head;
    const sema::TypeRef* ct = fnObjSiteReceiver(collTy, head);
    if (!ct) return;
    if (ct->genericArgs.size() == 2) {
        if (fnObjSiteSlot(head, "Add", 1, {}) != 1) return;
        for (auto& k : cl.keys) noteFnAtObject(k.get(), ct->genericArgs[0]);
        for (auto& v : cl.elements)
            noteFnAtObject(v.get(), ct->genericArgs[1]);
    } else if (ct->genericArgs.size() == 1 && !cl.isDict &&
               fnObjSiteSlot(head, "Contains", 0, {}) == 0) {
        for (auto& v : cl.elements)
            noteFnAtObject(v.get(), ct->genericArgs[0]);
    }
}

void Emitter::noteFnAtObjectChildren(const ast::Expr& e) {
    if (auto* bin = dynamic_cast<const ast::BinaryExpr*>(&e)) {
        if (!bin->left || !bin->right) return;
        if (bin->op == "??") {
            // §7.7 (v0.338): "for a left operand of type `T?`, the right
            // operand must be implicitly convertible (§5.1) to `T` or to
            // `T?`". Only where `T` is `Object` is an operand a function
            // value at an `Object` position; each is then converted on ITS
            // OWN static type (the apply step in `lowerExpr` tests it). A
            // `??` typed at a function type (`nn ?? throw …`, `nn ?? g`)
            // yields a function-typed value: its operands stay cell bases,
            // and the whole is converted by whichever `Object` position it
            // reaches, if any — see `isFnValuedExpr`.
            const sema::TypeRef* t = ctx_.exprType(e);
            // The `Object`-typed result is uncounted and outlives the
            // operand it selected, so the operand keeps a reference (§28.9).
            if (resolvesToObject(t)) {
                noteFnAtObject(bin->left.get(), t, /*namedSlot=*/true);
                noteFnAtObject(bin->right.get(), t, /*namedSlot=*/true);
            }
        } else if (bin->op == "=" || bin->op == "<>") {
            // §27.7.1 (v0.338): a function value's hash "holds at `Object`,
            // where a capture-free function value is admitted (§28.3's
            // *Set-erasing positions*) and is an ordinary key", and §8.3 has
            // the hash agree with equality — compare the two as objects.
            const sema::TypeRef* lt = ctx_.exprType(*bin->left);
            const sema::TypeRef* rt = ctx_.exprType(*bin->right);
            if (resolvesToObject(lt)) noteFnAtObject(bin->right.get(), lt);
            if (resolvesToObject(rt)) noteFnAtObject(bin->left.get(), rt);
        } else if (bin->op == "in") {
            // §4.8: `x in coll` is `coll.Contains(x)`.
            std::string_view head;
            if (const sema::TypeRef* ct =
                    fnObjSiteReceiver(ctx_.exprType(*bin->right), head)) {
                const int slot = fnObjSiteSlot(head, "Contains", 0, {});
                if (slot >= 0 &&
                    static_cast<std::size_t>(slot) < ct->genericArgs.size())
                    noteFnAtObject(bin->left.get(), ct->genericArgs[slot],
                                   /*namedSlot=*/false, /*scanned=*/true);
            }
        }
        return;
    }
    if (auto* lam = dynamic_cast<const ast::LambdaExpr*>(&e)) {
        // §27.3: the expression body of a lambda whose function type returns
        // `Object`. (A block body's `return` is noted as a statement.)
        const sema::TypeRef* lt = ctx_.exprType(e);
        if (lt && lt->kind == sema::TypeRef::Kind::Function &&
            !lam->isBlockBody)
            noteFnAtObject(lam->exprBody.get(), lt->funcReturn,
                           /*namedSlot=*/true);
        return;
    }
    if (auto* ix = dynamic_cast<const ast::IndexExpr*>(&e)) {
        if (ix->target)
            noteFnAtObjectArgs(ctx_.exprType(*ix->target), "[]", ix->indices);
        return;
    }
    if (auto* ne = dynamic_cast<const ast::NewExpr*>(&e)) {
        noteFnAtObjectArgs(ctx_.exprType(e), "new", ne->args);
        return;
    }
    auto* call = dynamic_cast<const ast::CallExpr*>(&e);
    if (!call || call->args.empty()) return;
    auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(call->callee.get());
    if (!ma || !ma->target) return;
    noteFnAtObjectArgs(ctx_.exprType(*ma->target), ma->member, call->args);
}

void Emitter::noteFnAtObjectStmt(const ast::Stmt& s) {
    if (auto* as = dynamic_cast<const ast::AssignmentStmt*>(&s)) {
        // `:=` and `??=` into an `Object` location of any shape.
        if (as->target && as->value && (as->op == ":=" || as->op == "??=")) {
            // A dynamic function-value storage field is a counted slot: its
            // `:=` store takes its own reference (lowerDynFnvalFieldStore).
            sema::Symbol* tsym = ctx_.exprSymbol(*as->target);
            const bool countedField =
                as->op == ":=" && tsym && isDynFnvalStorageMember(tsym) &&
                !localSlot(*as->target) && !staticFieldGlobal(*as->target);
            noteFnAtObject(
                as->value.get(), ctx_.exprType(*as->target),
                /*namedSlot=*/!countedField &&
                    !dynamic_cast<const ast::IndexExpr*>(as->target.get()));
        }
        // An indexer store's key (`d[f] := v`): the target is lowered as a
        // place, not through `lowerExpr`, so its indices are noted here.
        if (auto* ix = dynamic_cast<const ast::IndexExpr*>(as->target.get()))
            if (ix->target)
                noteFnAtObjectArgs(ctx_.exprType(*ix->target), "[]",
                                   ix->indices);
    } else if (auto* ys = dynamic_cast<const ast::YieldStmt*>(&s)) {
        // §29: `yield return` into an iterator of `Object`.
        if (ys->value) noteFnAtObject(ys->value.get(), iterElemSemaTy_);
    } else if (auto* rs = dynamic_cast<const ast::ReturnStmt*>(&s)) {
        if (!rs->value) return;
        // A block-bodied lambda's `return` (a method's is converted by
        // `boxForTarget` against its declared return type).
        if (!currentReturnTypeNode_)
            noteFnAtObject(rs->value.get(), currentLambdaReturnSemaTy_,
                           /*namedSlot=*/true);
        // §30.5: an async body's `return` stores into its task's result; the
        // declared type is the `Task<Object>`, so `boxForTarget` does not see
        // an `Object` target.
        if (asyncResultSemaType_)
            noteFnAtObject(rs->value.get(), asyncResultSemaType_);
    }
}

// fix #4619 (§8.6 / §25.2 / §8.4 / §28.9, v0.307): §8.6-box a collection
// MEMBERSHIP QUERY — the `x` of `.Contains(x)` / `.IndexOf(x)` / `.Remove(x)` /
// `x in coll` — into the element slot's type, before it reaches
// `emitRemoveElementEquality`.
//
// THE DEFECT THIS CLOSES. Every membership lowering used to hand the query to
// `emitRemoveElementEquality` exactly as `lowerExpr` produced it, at the
// query's OWN type. Against an `Object`/interface element that is a raw scalar
// facing a boxed pointer, so `bothPtr` is false and the Object arm (step 4,
// #4573) never fires; control reaches the value-family tail, whose "one side
// is a spilled aggregate" coercion then LOADS THROUGH THE ELEMENT POINTER at
// the query's type — i.e. it reads the box's `{ vtable*, i64 rc, payload }`
// HEADER as if it were the payload at offset 16. MEASURED on
// `var a: Array<Object> := [1, 2];`: the emitted body was
// `%el = load ptr …; %h = load i32, ptr %el; %eq = icmp eq i32 %h, 1`, so
// `a.Contains(1)`/`a.Contains(2)` answered `false` for a PRESENT element and
// `a.IndexOf(2)` answered -1, while the same query spelled through a pre-boxed
// `var o: Object := 1;` answered correctly. With a `bool` query the load was
// `load i1, ptr %el` — one bit of the box's vtable address — and
// `a.Contains(true)` answered TRUE on an array holding only `1` and `2`.
//
// §8.6 ("when a value type is used where `Object` … is expected, the value is
// boxed") is what makes the pre-boxed spelling work; this applies the same rule
// to the argument position, so both spellings reach §8.4's `Equals` dispatch.
// `boxForTarget` already IS that rule and is a no-op for a reference source or
// a non-Object/interface element, so wrapping a call site cannot disturb a
// shape that was already correct (a pre-boxed `Object` query, a class element,
// a string/record/primitive element).
//
// ⚠ THE BOX IS DELIBERATELY NOT DISCHARGED, and the mint is NOT published in
// `lastBoxMint_` — a leak, taken knowingly in place of a use-after-free. The
// box is passed as the `other` ARGUMENT of a vtable dispatch
// (`lowerObjectEquals` → `vtable[kEqualsSlot]`) on an element loaded at runtime
// out of a heterogeneous `Object` slot, so the callee is not statically known:
// it may be a compiler box thunk (`bz$boxeq$<T>`, which never stores `other`)
// or a user class's `Equals` override, which §28.3's *deliberate asymmetry*
// admits storing a parameter-sourced borrow into a field. #3480 measured
// exactly that shape as a heap-use-after-free when the release was made
// unconditional, and #3447's `knownBoxReceiverShape` — the predicate that
// licenses the discharge for `<knownBox>.Equals(x)` — cannot be satisfied here
// because the receiver is the ELEMENT. #2952's stated conservative direction
// ("the compiler's escape analysis conservatively leaks rather than guessing")
// therefore applies, and the residual is the one #3480 already accepted, once
// per membership CALL and NOT per element.
//
// MEASURED, both sides, `var a: Array<Object> := [1, 2];` with
// `a.Contains(1)` in a 500-iteration loop, compiled `--sanitize=address`:
//
//   pre-fix   0 B / 0 allocations leaked, and the program answered 0 matches
//             out of 500 (the defect: no box is minted on that path at all).
//   post-fix  12,000 B / 500 allocations leaked, 500 matches out of 500.
//
// i.e. exactly 24 B (one `int` box) per membership CALL. The same loop over
// `1 in a` plus `a.IndexOf(2)` leaked 24,000 B / 1,000 allocations — two
// operations, still one box each, which is what pins "per call, not per
// element" (the array holds two elements). The trade is therefore a bounded
// per-call leak bought against an unconditionally WRONG answer, on a path
// where the correct spelling (a pre-boxed `Object` local) already carries a
// one-off 24 B residual of its own. Recorded as a decline-with-reasons on
// #4619 rather than taken silently; the way out is a runtime box-vtable guard
// that discharges the box when the scan provably reached no user `Equals`.
llvm::Value* Emitter::boxMembershipQuery(llvm::Value* v,
                                         const sema::TypeRef* elemTy,
                                         const ast::Expr* queryExpr) {
    // #2952's save/clear/restore discipline: a sibling's mint must not leak
    // into this one, and — the load-bearing half here — THIS mint must not
    // leak OUT. Publishing it would offer a downstream consumer the very
    // discharge the paragraph above rules out.
    llvm::Value* saved = lastBoxMint_;
    lastBoxMint_ = nullptr;
    v = boxForTarget(v, elemTy, queryExpr);
    lastBoxMint_ = saved;
    // fix #6683 (§5.1 v0.339, §17.5): `x in c` is `c.Contains(x)`, so a
    // numeric query that sema admitted by implicit WIDENING (`float` into
    // `Array<double>`, `int` into `Array<long>`/`Array<double>`, `byte` into
    // `Array<int>`) is converted to the element type once, here, before any
    // per-element compare. A no-op for every non-primitive / equal-width pair.
    v = coerceDictKeyToKeyType(v, elemTy, queryExpr);
    return v;
}


// fix #3090 (§12.7 / §8.6, v0.252). See the declaration comment in
// LlvmBackend_impl.hpp for the mechanism and why the gate is a positive
// conjunction.
const sema::TypeRef* Emitter::narrowedIdentDeclaredType(const ast::Expr& e) {
    auto* id = dynamic_cast<const ast::IdentifierExpr*>(&e);
    if (!id || id->name == "this" || id->name == "base") return nullptr;
    sema::Symbol* sym = ctx_.exprSymbol(e);
    if (!sym) return nullptr;
    // §12.7 narrows only SIMPLE VARIABLES — "Narrowing applies to the original
    // variable" — which sema keys by LocalSymbol / ParameterSymbol
    // (narrowFromTypeTest). Anything else (a field, a property, a static) is not
    // a narrowing site at all, so it is not a narrowed read either.
    const sema::TypeRef* declTy = nullptr;
    if (auto* ls = dynamic_cast<const sema::LocalSymbol*>(sym)) {
        declTy = ls->declType;
    } else if (auto* ps = dynamic_cast<const sema::ParameterSymbol*>(sym)) {
        declTy = ps->resolvedDeclType;
        if (!declTy && ps->declType) declTy = ctx_.resolvedType(*ps->declType);
    } else {
        return nullptr;
    }
    // Only an `Object`/interface DECLARED location holds a §8.6 box (or, for a
    // string/class source, the bare pointer that IS the value — #399/#1071). A
    // local declared at the value type itself already stores the value directly.
    if (!isObjectOrInterfaceTarget(declTy)) return nullptr;
    const sema::TypeRef* nt = ctx_.exprType(e);
    if (!nt || nt == declTy) return nullptr;
    // Narrowing from `Object` to an INTERFACE leaves the operand classified as a
    // reference either way, so there is nothing to correct and the published type
    // is the more precise one — leave those callers reading it.
    if (isObjectOrInterfaceTarget(nt)) return nullptr;
    return declTy;
}


const sema::TypeRef* Emitter::narrowedBoxedValueTypeOf(const ast::Expr& e) {
    if (narrowedUnboxSuppressed_) return nullptr;  // see the flag's comment
    const sema::TypeRef* declTy = narrowedIdentDeclaredType(e);
    if (!declTy) return nullptr;
    const sema::TypeRef* nt = ctx_.exprType(e);
    if (!nt) return nullptr;
    // A §12.7 narrowing is non-nullable by construction (narrowFromTypeTest
    // strips it): a nullable published type here is some OTHER rule's, not this
    // one's, so decline rather than guess.
    if (nt->nullable) return nullptr;
    // §4.7/§8.6: the unit type lowers to LLVM `void`, so there is no value to
    // load — the same exclusion #2915 made on the `as` unbox arm. Sema does not
    // narrow to it either (narrowFromTypeTest's positive list), so this is a
    // belt-and-braces guard on an unreachable shape rather than a live arm.
    if (nt->kind == sema::TypeRef::Kind::Unit) return nullptr;
    if (!isBoxableValueType(nt)) return nullptr;
    return nt;
}


// fix #3090 (§12.7 / §8.6, v0.252). See the declaration comment.
llvm::Value* Emitter::narrowedBoxPayloadAddr(const ast::Expr& e,
                                             llvm::Type*& elemTy) {
    const sema::TypeRef* nt = narrowedBoxedValueTypeOf(e);
    if (!nt) return nullptr;
    llvm::Type* payloadTy = lowerTypeRef(nt);
    if (!payloadTy || payloadTy->isVoidTy()) return nullptr;
    // The STORAGE still holds the `Object` reference, so read the box pointer
    // out of the slot exactly as the un-narrowed read would. Deliberately does
    // NOT go through lvalueAddr — that function calls this one.
    llvm::Type* slotTy = nullptr;
    llvm::Value* slotAddr = refParamAddr(e, slotTy);
    if (!slotAddr) {
        if (llvm::AllocaInst* slot = localSlot(e))
            slotAddr = boxedStorage(slot, slotTy);  // §27.5 capture cell
    }
    if (!slotAddr || !slotTy || !slotTy->isPointerTy()) return nullptr;
    llvm::Value* boxPtr = builder_.CreateLoad(ptrTy(), slotAddr, "narrow.box");
    // Payload two words in — past the vtable word and the #422 rc word, the
    // same `{ vtable*, i64 rc, payload }` layout boxValue writes and the §17.4
    // `as` arm reads.
    elemTy = payloadTy;
    return builder_.CreateGEP(ptrTy(), boxPtr, {builder_.getInt32(2)},
                              "narrow.payload");
}


// fix #3090 (§12.7 / §8.6, v0.252). See the declaration comment.
llvm::Value* Emitter::unboxNarrowedRead(const ast::Expr& e) {
    llvm::Type* payloadTy = nullptr;
    llvm::Value* p = narrowedBoxPayloadAddr(e, payloadTy);
    if (!p || !payloadTy) return nullptr;
    return builder_.CreateLoad(payloadTy, p, "narrow.unbox");
}

// fix #3095 (§4.7, v0.252): the `()?` sibling of boxForTarget's unit rescue.
//
// A unit-typed source expression has NO lowered value — `()` lowers to LLVM
// `void`, so `lowerExpr` returns nullptr for it (#2915). At a `()?` LOCATION
// that nothing must become the PRESENT optional `{i8 1, i8 0}`: §4.7 gives
// `()?` "an optional with two values, `null` and `()`", and leaving the slot as
// it was (the pre-fix behaviour) collapses the two — MEASURED on 663a68e,
// `var u: ()? := null; u := ();` left `u` reading as `null`, behind the #2961
// "store dropped" Warning.
//
// Called from the SAME four value-demanding positions #2915 enumerates — local
// declaration, assignment, call argument, `return` — immediately alongside the
// `boxForTarget` call each of them already makes, so the two rescues agree by
// construction. It is a no-op whenever a value WAS lowered, whenever the target
// is not `()?`, and whenever the source is not the non-nullable unit value
// (a `()?`-typed source already carries its own tag).
// fix #3421 (§4.7, v0.283): this predicate now answers for the PLAIN `()`
// target as well, making it the ONE place that says what a unit source lowers
// to at a value-demanding location. Its call sites in argument position each
// carried their own copy of that second arm — the duplicated-classification
// shape #3419 tracks, and the reason #2915/#3095/#3105/#3421 were four
// separately-filed bugs over one root cause.
//
// The placeholder byte is the same one `lowerParamType` and `lowerFieldType`
// substitute for the `void` a unit parameter or field would otherwise lower to,
// and the same one `lowerLocalDecl`'s #1619 slot swap uses: `void` is not a
// valid parameter, field, or `alloca` type. Its CONTENTS are never meaningfully
// read — §4.7 gives `()` "exactly one value", so no byte pattern is
// distinguishable from another — it exists only to keep arity and types
// matching at a location whose signature has a slot for it.
llvm::Value* Emitter::unitValueForTarget(llvm::Value* v,
                                         const sema::TypeRef* declTy,
                                         const ast::Expr* init) {
    if (v || !declTy || !init) return v;
    const bool nullableTarget = isNullableUnitTy(declTy);
    const bool unitTarget =
        declTy->kind == sema::TypeRef::Kind::Unit && !declTy->nullable;
    if (!nullableTarget && !unitTarget) return v;
    const sema::TypeRef* srcTy = ctx_.exprType(*init);
    if (!srcTy || srcTy->kind != sema::TypeRef::Kind::Unit || srcTy->nullable)
        return v;
    if (unitTarget) return llvm::ConstantInt::get(unitPlaceholderTy(), 0);
    return nullableUnitPresent(declTy);
}


// fix #3433 (§4.7 / §12.8 "Constructor chaining" / §22.7 "Constructors" /
// §22.8, v0.283): the
// constructor-chain face of `unitValueForTarget` — see the declaration comment.
//
// §4.7 makes a method declared without a return type a producer of the unit
// value, and "The unit type is a value type"; §22.7 places no restriction on
// the argument types a chain call may carry. `new B(C.Nothing())` already
// compiled (that path runs `buildOrderedArgs`, which carries the #2915/#3095/
// #3421 rescue); only the `base(...)`/`this(...)` and `: Base(...)` spellings
// of the SAME argument at the SAME constructor rejected it.
//
// The formal comes from `paramTypeOf` — the existing #1592 authority for "the
// resolved declared TypeRef of a formal", which prefers an imported symbol's
// `resolvedDeclType` and falls back to resolving a local one's `ast::Type`, so
// an imported chain target answers as well as a local one. `concr` is kept
// alive across the `unitValueForTarget` call deliberately: it is a
// caller-owned holder, not a cached TypeRef.
//
// ⚠ THE GENERIC ARM IS NOT REACHED — an earlier revision of this comment
// claimed it was. A generic formal monomorphized to `()`/`()?` (§7.10's
// `where T: value` admitted substitutions) arrives as a bare `Named T`, and
// this code does try to resolve it through the ACTIVE substitution — but
// `subst_` is EMPTY here. The argument loop is `Setup.cpp:11497`,
// while the base-class substitution (`T -> ()`, the #617 mechanism) is built
// and activated at `:11560`-`:11593`, i.e. AFTER the loop has run. So
// `resolveTypeParamRef` is a no-op and the formal stays a bare `Named T`.
// MEASURED, identical on this tree and on 0c5ecd1:
//     class D: B<()>   … base(C.Nothing());   -> #1386 at :7:10
//     class D(): B<()>(C.Nothing())           -> #1386 at :7:18
// No test covers that arm. Tracked as issue 3501, which also records that the
// `new B<()>(C.Nothing())` spelling is broken too — a whole missing family
// rather than a gap in this fix. Do not read the paragraph above as covering
// it.
llvm::Value* Emitter::unitValueForCtorParam(llvm::Value* v,
                                            sema::ConstructorSymbol* target,
                                            std::size_t idx,
                                            const ast::Expr* arg) {
    if (v || !target || !arg || idx >= target->params.size()) return v;
    sema::TypeRef* formal = paramTypeOf(target->params[idx]);
    if (!formal) return v;
    if (formal->kind == sema::TypeRef::Kind::Named && !formal->declaration &&
        formal->nullable) {
        sema::TypeRef concr;
        if (nullableTypeParamConcrete(formal, concr))
            return unitValueForTarget(v, &concr, arg);
        return unitValueForTarget(v, formal, arg);
    }
    return unitValueForTarget(v, resolveTypeParamRef(formal), arg);
}


llvm::Value* Emitter::refParamAddr(const ast::Expr& e, llvm::Type*& elemTy) {
    if (!dynamic_cast<const ast::IdentifierExpr*>(&e)) return nullptr;
    sema::Symbol* sym = ctx_.exprSymbol(e);
    if (!sym) return nullptr;
    auto it = refParams_.find(sym);
    if (it == refParams_.end()) return nullptr;
    elemTy = it->second.second;
    return it->second.first;
}


llvm::AllocaInst* Emitter::localSlot(const ast::Expr& e) {
    if (!dynamic_cast<const ast::IdentifierExpr*>(&e)) return nullptr;
    sema::Symbol* sym = ctx_.exprSymbol(e);
    if (!sym) return nullptr;
    if (dynamic_cast<sema::ParameterSymbol*>(sym)) {
        auto it = paramSlots_.find(sym);
        return it == paramSlots_.end() ? nullptr : it->second;
    }
    if (auto* loc = dynamic_cast<sema::LocalSymbol*>(sym)) {
        if (!loc->decl) return nullptr;
        auto it = locals_.find(loc->decl);
        return it == locals_.end() ? nullptr : it->second;
    }
    return nullptr;
}


// The slot of a local or `owned` parameter whose null-guarded disposal covers the
// paths that did not consume it (`dischargedByArmTransfer`, §38.4 K7.4). The variable
// of an owning `for` (§29.2) has the same disposal at the end of each iteration.
llvm::AllocaInst* Emitter::perPathDisposedSlot(const ast::IdentifierExpr& id) {
    sema::Symbol* sym = ctx_.exprSymbol(id);
    bool perPath = false;
    if (auto* ps = dynamic_cast<const sema::ParameterSymbol*>(sym)) {
        // §37.5 #11358: the disposal of an auto-dropped parameter runs on every path
        // too, and so does the one of a built-in without a vtable. A path that hands
        // the value over (`if c then return a; end;`) has to say so.
        const sema::TypeRef* const t = resolveTypeParamRef(parameterTypeOf(*ps));
        perPath = ps->dischargedByArmTransfer ||
                  (ps->modifier == "owned" && t &&
                   t->kind == sema::TypeRef::Kind::Named &&
                   (t->declaration
                        ? ps->autoDropAtScopeEnd && !t->declaration->isValueBuiltin &&
                              (t->declaration->kind == ast::TypeDeclKind::Class ||
                               t->declaration->kind == ast::TypeDeclKind::Interface)
                        : ps->autoDropAtScopeEnd ||
                              vtablelessBuiltinReleaseIsKnown(builtinTypeName(t))));
    } else if (auto* ls = dynamic_cast<const sema::LocalSymbol*>(sym)) {
        // LOCALDECL-ONLY: a `const` binds no owned value (§21.1)
        if (auto* ld = dynamic_cast<const ast::LocalDecl*>(ls->decl))
            perPath = ld->dischargedByArmTransfer;
        else if (auto* loop = dynamic_cast<const ast::ForStmt*>(ls->decl))
            perPath = loop->ownedIterVarAutoDropAtBodyEnd;
    }
    return perPath ? localSlot(id) : nullptr;
}

// §27.5: route a local/param access through its shared heap cell when the
// variable has been boxed for capture; otherwise use the alloca directly.
//
// fix #3484 (§27.5, v0.283): the cell-holder alloca is NOT valid on every path
// that reaches a read. boxLocalSlot's GUARDED strategy deliberately makes the
// holder null-checkable — it null-initialises it in the entry block and
// allocates the cell behind a `cell.isnull` branch emitted AT THE CAPTURE SITE.
// When that capture site sits in a conditionally-executed block (a `case` arm,
// an `if` body, an if-EXPRESSION arm, a loop that may run zero times), the
// not-taken path never runs the allocation, so the holder is still the entry
// block's null when a LATER read of the same variable loads it — and this
// function handed that null straight back as the address to load from
// (`SEGV on unknown address 0x0`, measured on six spellings — a `case` arm with
// and without a `do … end`, an `if` body, an if-EXPRESSION arm, and a zero-trip
// `while` with either an ordinary read or a `using var`'s scope-end DISPOSAL as
// the surviving reader — over a captured parameter and a captured local alike,
// purely synchronous, with no `await` and no unsafe construct in the program).
//
// WHICH HALF IS WRONG is decided by the design of the holder, not by taste: the
// guarded strategy is what makes the holder nullable in the first place (that
// null is how the runtime tells a first pass from a later one across a loop
// back-edge), so the holder is CORRECT and the reads are the wrong half. Repair
// them here, at the single funnel every boxed read and write already goes
// through, rather than growing a second null-discipline at ~40 call sites.
//
// fix #4612 (§27.5, v0.306) extends the repair to boxLocalSlot's OTHER
// strategy. The fresh-each-iteration path stores the holder unconditionally,
// which reads as "not this defect's shape" and is why it recorded no
// `cellVarSyncSlot_` entry and so enrolled no read below — but that store is
// itself AT THE CAPTURE SITE, and the reclaim sites (`boxedCellFree`, #1017's
// deferred free, #4509's `cellRelease`) NULL the holder afterwards so the next
// capture re-allocates. A loop iteration that does not reach the capture site
// again therefore reads exactly the same null. Same defect, same repair; the
// fresh path now null-initialises its holder and records its fall-back slot.
//
// The repair is NOT emitted inline, because whether a given read is exposed
// depends on the FINISHED CFG — a read the capture site's join block dominates
// can never see the null — and at the moment a read is emitted the blocks and
// edges above it do not all exist yet. So the read is recorded here and patched
// once, from run(), by fixupCapturedCellHolderReads below. Emitting the guard
// unconditionally would be both dead code on the dominated reads and an
// observable perturbation: see cellHolderReadyBlocks_'s declaration comment for
// the five one-shot LeakSanitizer rows that measured it.
llvm::Value* Emitter::boxedStorage(llvm::AllocaInst* slot, llvm::Type*& elemTy) {
    auto it = cellVars_.find(slot);
    if (it != cellVars_.end()) {
        elemTy = it->second;
        // The alloca holds a pointer to the heap cell; the value lives there.
        llvm::Value* cell = builder_.CreateLoad(ptrTy(), slot, "cell");
        // Only a GUARDED/fresh boxing of THIS emission records a sync slot, and
        // it records it in the same breath as cellVars_[slot] (boxLocalSlot's
        // tail), so a cellVars_ hit current enough for the load above makes the
        // paired sync entry current too. A cell holder with no sync entry — an
        // async-lambda capture restored from its env, a captured ref/out param
        // aliasing the caller's storage — is not this defect's shape and is left
        // exactly as it was.
        auto syncIt = cellVarSyncSlot_.find(slot);
        if (syncIt != cellVarSyncSlot_.end() && syncIt->second) {
            PendingHolderRead p;
            p.load = llvm::WeakTrackingVH(cell);
            p.syncSlot = llvm::WeakTrackingVH(syncIt->second);
            // Snapshot now, while `slot` is certainly live — see the map's
            // declaration comment.
            auto rb = cellHolderReadyBlocks_.find(slot);
            if (rb != cellHolderReadyBlocks_.end()) p.readyBlocks = rb->second;
            // Inside a STATE MACHINE the fall-back slot is only usable if it
            // round-trips the frame. A local's does once lowerLambda has given it
            // its own field; a parameter's does via the resume prologue's
            // unconditional restore, which is why parameters are admitted here
            // whether or not they carry a field of their own.
            //
            // ⚠ This sentence used to name "an async LAMBDA's own body local
            // (its frame is hand-rolled and reserves no such field)" as the
            // leading example of what is declined. `fix #3499` reserves that
            // field and publishes it into smAllocaToField_, so an async
            // lambda's body local now ROUND-TRIPS and is admitted here — the
            // predicate below did not change, the world underneath it did.
            //
            // What is still declined: anything the predicate cannot see a field
            // for. A catch-arm binding's holder WAS declined here because its
            // fall-back address (the binding's OWN alloca) is moved into the
            // handler SPILL AREA rather than a frame field — so it failed the
            // `frame field` predicate only. `fix #3506` admits it as a third
            // branch of `syncSurvivesSuspend`, recording the fact at read-time
            // while `asyncHandlerSpillSlots_` still names the slot. The fixup
            // side relaxes DECLINE 2 to also accept a `GetElementPtrInst` in
            // the read's own function (the spill-area GEP the demotion RAUWs
            // the alloca into — computed in `entry.spillcont` which dominates
            // every state block). Together the two admits close the
            // conditional-capture-in-awaiting-arm shape (#3506) without
            // widening the predicate generically.
            //
            // The reason to decline when in doubt is unchanged: addressing a
            // slot that did NOT round-trip after a resume turns a loud SIGSEGV
            // into a quiet wrong value, and the read then stays exactly as it
            // was before #3484.
            if (smStateStruct_ && smSelf_) {
                p.syncSurvivesSuspend =
                    smAllocaToField_.count(syncIt->second) != 0 ||
                    smRestoredParamSlots_.count(syncIt->second) != 0 ||
                    // A parameter or a local of a constructor or an accessor
                    // that is inlined here: such a body cannot suspend
                    // (§30.1), and it names no variable of its caller.
                    inlinedParamBindStore(syncIt->second, nullptr) ||
                    capturedParamDeclScopeFn_ == currentFn_ ||
                    (inlinedAccessorEnd_ &&
                     inlinedAccessorEnd_->getParent() == currentFn_) ||
                    // `fix #3506` (§27.5 / §30.9 / §31.2): a catch-arm binding
                    // whose arm awaits is registered in `asyncHandlerSpillSlots_`
                    // by `lowerTry`; `promoteDemotedSlotsToFrame` then RAUWs
                    // the slot into a GEP into the calloc'd spill area. The
                    // spill area is heap-persistent for the frame's lifetime,
                    // and the GEP is computed in `entry.spillcont` which
                    // dominates every state block — so addressing it reads a
                    // genuine round-tripped value, exactly as the frame-field
                    // branch does. The membership test runs BEFORE
                    // `fixupSuspendDominance` clears the vector, so it sees
                    // the slot the same way `promoteDemotedSlotsToFrame`
                    // will. Admitting here is necessary; the matching relax of
                    // DECLINE 2 below is also necessary.
                    std::find(asyncHandlerSpillSlots_.begin(),
                              asyncHandlerSpillSlots_.end(),
                              syncIt->second) !=
                        asyncHandlerSpillSlots_.end();
            }
            pendingHolderReads_.push_back(std::move(p));
        }
        return cell;
    }
    elemTy = slot->getAllocatedType();
    return slot;
}


// fix #3484 (§27.5, v0.283): give every EXPOSED capture-cell holder read a null
// fallback, and leave every dominated one untouched. Run once from run(), after
// every function body is complete, because the dominance question is about the
// finished CFG (see boxedStorage).
//
// The fallback address is the PRE-BOXING alloca recorded in cellVarSyncSlot_ —
// exactly the storage boxLocalSlot itself reads to seed the cell if the capture
// site is reached later on. So the fallback is not an approximation:
//   * holder null  ⇒ no closure over this variable exists yet, nothing else can
//                    observe it, and the original slot IS its storage; reads see
//                    the live value and writes land where a later `cell.alloc`
//                    will seed itself from (its `preboxed` load);
//   * holder set   ⇒ the select folds to the cell and §27.5 sharing is exactly
//                    as before.
//
// DIRECTION OF DANGER: this widens no free and shortens no lifetime. It turns a
// null dereference into a load/store of storage that lives as long as the frame;
// a cell that is never allocated was already never freed (`free(null)` is a
// no-op), so nothing here can double-free or free early.
// fix #8743 (§28.9 / §30.5, v0.359): see objectAwaitResultReads_. A recorded
// read keeps the default bz_task_await_sync - which disowns a function-value
// result the task holds a reference to - unless the finished IR proves the
// result word goes nowhere:
//   - the runtime call's only user is the load of the result word;
//   - every user of that load is a store OF it INTO an alloca;
//   - every user of each such alloca is a store INTO it (the alloca is never
//     loaded, never stored anywhere, never passed to a call - a frame spill,
//     a capture cell or a later read of the local each fail this).
// Then nothing can hold the result past the task, and the read is moved onto
// bz_task_await_sync_unobserved, leaving the task's own release armed. Any
// instruction this does not recognize keeps the default: the function value
// is left alive, never released under a holder.
void Emitter::retargetUnobservedObjectAwaitReads() {
    if (objectAwaitResultReads_.empty()) return;
    llvm::Function* unobservedFn = nullptr;
    for (const auto& [callVH, loadVH] : objectAwaitResultReads_) {
        auto* call = llvm::dyn_cast_or_null<llvm::CallInst>(
            static_cast<llvm::Value*>(callVH));
        auto* load = llvm::dyn_cast_or_null<llvm::LoadInst>(
            static_cast<llvm::Value*>(loadVH));
        if (!call || !load || !call->getParent() || !load->getParent())
            continue;
        llvm::Function* callee = call->getCalledFunction();
        if (!callee || callee->getName() != "bz_task_await_sync") continue;
        if (load->getPointerOperand() != call || !call->hasOneUse()) continue;
        bool unobserved = true;
        for (const llvm::User* u : load->users()) {
            auto* st = llvm::dyn_cast<llvm::StoreInst>(u);
            auto* slot = st ? llvm::dyn_cast<llvm::AllocaInst>(
                                  st->getPointerOperand())
                            : nullptr;
            if (!slot || st->getValueOperand() != load) {
                unobserved = false;
                break;
            }
            for (const llvm::User* su : slot->users()) {
                auto* sst = llvm::dyn_cast<llvm::StoreInst>(su);
                if (!sst || sst->getPointerOperand() != slot ||
                    sst->getValueOperand() == slot) {
                    unobserved = false;
                    break;
                }
            }
            if (!unobserved) break;
        }
        if (!unobserved) continue;
        if (!unobservedFn)
            unobservedFn = runtime_.declare("bz_task_await_sync_unobserved", ptrTy(),
                                            {ptrTy()});
        call->setCalledFunction(unobservedFn);
    }
    objectAwaitResultReads_.clear();
}

// fix #9609 (§22.16 / §27.5 / §28.9, v0.360): the capture-cell HOLDER load
// with the #9210 NULL FALL-BACK funnel, as a MEMBER.
//
// It was a local lambda in `emitDisposals` (LlvmBackend_Disposal.cpp); the
// ENSURES EPILOGUE needs the same load — it drops the frame's counted
// reference to a capture cell AFTER the §22.16 clause evaluation, and that
// release has to read the holder through the same funnel, so a holder whose
// capture site never ran reads as the constant null (and
// `bz_cell_release(null)` is a no-op) instead of an undefined value.
llvm::Value* Emitter::loadCaptureCellHolder(llvm::AllocaInst* holder,
                                           const char* name) {
    llvm::Value* cell = builder_.CreateLoad(ptrTy(), holder, name);
    // A holder that is not a capture-cell holder (no `cellVars_` entry) is
    // not this defect's shape: leave the read exactly as it was.
    if (!cellVars_.count(holder)) return cell;
    PendingHolderRead p;
    p.load = llvm::WeakTrackingVH(cell);
    // NO sync slot: the fall-back is the constant null, not the
    // pre-boxing storage (see above).
    p.syncSlot = llvm::WeakTrackingVH();
    // Snapshot the holder's completion blocks NOW, while `holder` is
    // certainly live — the capture site was lowered before this scope's
    // reclaim was emitted.
    auto rb = cellHolderReadyBlocks_.find(holder);
    if (rb != cellHolderReadyBlocks_.end()) p.readyBlocks = rb->second;
    pendingHolderReads_.push_back(std::move(p));
    return cell;
}

void Emitter::fixupCapturedCellHolderReads() {
    if (pendingHolderReads_.empty()) return;
    // Group by function so one DominatorTree serves every read in it.
    std::unordered_map<llvm::Function*, std::vector<const PendingHolderRead*>>
        byFn;
    for (const PendingHolderRead& p : pendingHolderReads_) {
        // DECLINE 1 — the read itself is gone. fixupSuspendDominance's
        // DemoteRegToStack erases the registers it demotes, and a resume
        // function's holder load is a candidate.
        auto* ld = llvm::dyn_cast_or_null<llvm::Instruction>(
            static_cast<llvm::Value*>(p.load));
        if (!ld || !ld->getParent() || !ld->getFunction()) continue;
        // fix #9210 (§27.5 / §28.9, v0.359): a read whose fall-back is NULL
        // carries NO sync slot. It is a capture cell's scope-end RECLAIM
        // (`Emitter::emitDisposals`'s `boxedCellFree` / deferred-free /
        // `cellRelease` arms), which wants "the cell, or NOTHING" — not the
        // variable's pre-boxing storage, which is not a cell at all. Its
        // fall-back is the constant null, so it needs neither the sync slot
        // (DECLINE 2 below) nor the state-machine round-trip (DECLINE 3): a
        // constant is the same after a resume.
        const bool nullFallback =
            !static_cast<llvm::Value*>(p.syncSlot);
        // DECLINE 2 — the fall-back slot is gone, has been moved out of this
        // function, or is now a value the lowered read cannot address.
        // Originally: "must be an AllocaInst of this function" — that is what
        // `fix #3484 (follow-up)`'s D2 needed because the original alloca's
        // memory was being recycled into another function's alloca, producing
        // malformed IR. `fix #3506` widens the ADMISSION to also accept a
        // `GetElementPtrInst` in the read's own function: that is the
        // post-RAUW form of a slot in `asyncHandlerSpillSlots_`, computed in
        // `entry.spillcont` which dominates every state block, and whose
        // pointee is the heap-persistent spill area. `WeakTrackingVH` still
        // nulls on true deletion, so a destroyed GEP still declines.
        // Anything else (a constant, a phi, an unrelated instruction) is
        // declined exactly as before.
        if (!nullFallback) {
            auto* syncInst = llvm::dyn_cast_or_null<llvm::Instruction>(
                static_cast<llvm::Value*>(p.syncSlot));
            if (!syncInst || !syncInst->getParent() ||
                syncInst->getFunction() != ld->getFunction()) continue;
            if (!llvm::isa<llvm::AllocaInst>(syncInst) &&
                !llvm::isa<llvm::GetElementPtrInst>(syncInst)) continue;
        }
        // DECLINE 3 — inside a state machine, the fall-back slot is not restored
        // across a suspension, so addressing it after a resume would read a
        // fresh-stack alloca: a plausible WRONG VALUE in place of a loud SIGSEGV,
        // which is strictly worse. Leave the read exactly as it was.
        if (!nullFallback && !p.syncSurvivesSuspend) continue;
        byFn[ld->getFunction()].push_back(&p);
    }
    for (auto& [fn, reads] : byFn) {
        if (!fn || fn->isDeclaration()) continue;
        ScopedCloseOpenBlocks closeOpen(*fn);  // an open block has no successors
        llvm::DominatorTree dt(*fn);
        // fix #4612: holders this pass has already null-initialised, so a
        // second repaired read of the same holder does not emit a second store.
        std::unordered_set<llvm::AllocaInst*> nulledHolders;
        for (const PendingHolderRead* p : reads) {
            auto* ld = llvm::cast<llvm::Instruction>(
                static_cast<llvm::Value*>(p->load));
            // `sync` may be the original `AllocaInst` or its post-RAUW GEP
            // form (the matched DECLINE 2 above already accepted both); an
            // `Instruction` is sufficient here because we only pass it as a
            // pointer-typed operand to `CreateSelect`.
            //
            // fix #9210 (§27.5 / §28.9, v0.359): a NULL-fall-back read (a
            // capture cell's scope-end RECLAIM) has NO sync slot — its
            // fall-back is the constant null, because "no cell" is what the
            // reclaim wants when the capture site never ran. The select below
            // then folds to the loaded holder, and the null-initialisation
            // above is what makes "no cell" mean NULL rather than UNDEF.
            const bool nullFallback =
                !static_cast<llvm::Value*>(p->syncSlot);
            llvm::Value* sync = nullptr;
            if (nullFallback) {
                sync = llvm::ConstantPointerNull::get(ptrTy());
            } else {
                sync = llvm::cast<llvm::Instruction>(
                    static_cast<llvm::Value*>(p->syncSlot));
            }
            // Dominated by any completion point of this holder's boxing ⇒ the
            // cell is allocated on every path that reaches this read. Leave the
            // IR untouched — that bit-identity is what keeps a program with an
            // unconditional capture out of this fix entirely.
            bool ready = false;
            for (llvm::BasicBlock* b : p->readyBlocks) {
                if (!b || b->getParent() != fn) continue;
                if (dt.dominates(b, ld->getParent())) { ready = true; break; }
            }
            if (ready) continue;
            // fix #4612 (§27.5, v0.306): the discriminator below is `== null`,
            // so it is only as good as the holder's initial value. The GUARDED
            // strategy null-initialises its holder in the entry block; the
            // FRESH one leaves a bare `entryAlloca`, whose content on a path
            // that never reached the capture site is UNDEF — measured as a
            // SEGV reading a holder back as 0x01f86bab63189069 (stack residue)
            // on the issue's program with the guard flipped so iteration 0
            // skips the capture. Supply the missing init HERE, for exactly the
            // holders that are getting a guard, rather than at the boxing site
            // for all of them.
            //
            // WHY HERE AND NOT THERE, measured: an entry-block `store null` is
            // not inert. It clears a stack slot that LeakSanitizer's
            // conservative scan may have been treating as a live reference, so
            // emitting it unconditionally turned
            // `codegen_const_narrowing_capture_2597.loop_declared_const_captures_per_iteration_spec_27_5`
            // red — a row whose 64 B/iteration capture-cell leak is
            // PRE-EXISTING (#2640 family; amplified 500x it is 32000 B / 1500
            // allocations on `cafdfc52` and 31936 B / 1497 with this fix, i.e.
            // the same leak either way) and whose one-shot green was the scan
            // accident #3484's own note warns about. Restricting the store to
            // the holders that actually receive a guard keeps every
            // unconditional-capture program bit-identical, which is the same
            // discipline that already keeps the guard off dominated reads.
            auto* ldInst = llvm::dyn_cast<llvm::LoadInst>(ld);
            if (auto* holder =
                    ldInst ? llvm::dyn_cast<llvm::AllocaInst>(
                                 ldInst->getPointerOperand())
                           : nullptr;
                holder && holder->getParent() == &fn->getEntryBlock() &&
                nulledHolders.insert(holder).second) {
                bool alreadyNulled = false;
                for (llvm::Instruction& i : fn->getEntryBlock()) {
                    auto* st = llvm::dyn_cast<llvm::StoreInst>(&i);
                    if (!st || st->getPointerOperand() != holder) continue;
                    if (llvm::isa<llvm::ConstantPointerNull>(
                            st->getValueOperand()))
                        alreadyNulled = true;
                    // Either way the FIRST store to the holder settles it: a
                    // non-null one means the slot is written before any read
                    // this pass would reach, and prepending a null ahead of it
                    // would be dead.
                    break;
                }
                if (!alreadyNulled) {
                    llvm::IRBuilder<> eb(&fn->getEntryBlock(),
                                         std::next(holder->getIterator()));
                    eb.CreateStore(llvm::ConstantPointerNull::get(ptrTy()),
                                   holder);
                }
            }
            llvm::IRBuilder<> b(ld->getParent(), std::next(ld->getIterator()));
            llvm::Value* isNull = b.CreateICmpEQ(
                ld, llvm::ConstantPointerNull::get(ptrTy()), "cell.unset");
            llvm::Value* sel = b.CreateSelect(isNull, sync, ld, "cell.orslot");
            ld->replaceAllUsesWith(sel);
            // RAUW also rewrote the two uses INSIDE the guard it just built,
            // which would make the select its own operand. Point them back.
            llvm::cast<llvm::Instruction>(isNull)->setOperand(0, ld);
            llvm::cast<llvm::Instruction>(sel)->setOperand(2, ld);
        }
    }
    pendingHolderReads_.clear();
}


// fix #9004 (§27.5, v0.359): does the value a store writes into `slot` depend
// on the slot's PREVIOUS value?  A store that does is an ACCUMULATION
// (`k := k + i`); a store that does not is a RE-INITIALISATION (`k := 5`).
// The distinction decides the capture mode (§27.5: one cell per binding).
namespace {
// The walk is bounded: the value of a store is a shallow expression tree, and
// a cycle is impossible in SSA IR.
constexpr unsigned kStoreValueWalkDepth = 16;

bool valueReadsSlot(llvm::Value* v, llvm::Value* slot, unsigned depth) {
    if (!v || depth > kStoreValueWalkDepth) return false;
    if (auto* li = llvm::dyn_cast<llvm::LoadInst>(v))
        return li->getPointerOperand() == slot;
    auto* user = llvm::dyn_cast<llvm::User>(v);
    if (!user) return false;
    for (llvm::Value* op : user->operands())
        if (valueReadsSlot(op, slot, depth + 1)) return true;
    return false;
}

// Does the value a store writes into `slot` depend on the slot's PREVIOUS
// value?  A store that does is an ACCUMULATION (`k := k + i`); a store that
// does not is a RE-INITIALISATION (`k := 5`).
bool storeValueReadsSlot(llvm::StoreInst* si, llvm::Value* slot) {
    return si && valueReadsSlot(si->getValueOperand(), slot, 0);
}
}  // namespace

// fix #9569 (§27.5 / §28.9, v0.360): `bz_cell_born` for the refcounted cells.
// See `cellHolderAllocs_` (LlvmBackend_impl.hpp) and the #9569 note above
// `g_cell_rc` (bezel_runtime_refcounting.cpp) for the false over-release it
// prevents.
void Emitter::emitCellBornAfter(llvm::Instruction* cellAlloc) {
    llvm::IRBuilder<> b(cellAlloc->getParent(),
                        std::next(cellAlloc->getIterator()));
    b.SetCurrentDebugLocation(cellAlloc->getDebugLoc());
    b.CreateCall(runtime_.declare("bz_cell_born", llvm::Type::getVoidTy(llvm_),
                                  {ptrTy()}),
                 {cellAlloc});
}

void Emitter::noteCellHolderAlloc(llvm::AllocaInst* holder,
                                  llvm::Value* cell) {
    auto* inst = llvm::dyn_cast_or_null<llvm::Instruction>(cell);
    if (!holder || !inst) return;
    cellHolderAllocs_[holder].emplace_back(inst);
    if (cellBornHolders_.count(holder)) emitCellBornAfter(inst);
}

void Emitter::markCellHolderBorn(llvm::AllocaInst* holder) {
    if (!holder || !cellBornHolders_.insert(holder).second) return;
    auto it = cellHolderAllocs_.find(holder);
    if (it == cellHolderAllocs_.end()) return;
    for (const llvm::WeakVH& vh : it->second)
        if (auto* inst = llvm::dyn_cast_or_null<llvm::Instruction>(vh))
            emitCellBornAfter(inst);
}


void nullHolderFromBirth(LocalBirth* born, llvm::AllocaInst* holder,
                         llvm::Function& fn) {
    if (born && born->holderNulled) return;
    auto* null = llvm::ConstantPointerNull::get(
        llvm::PointerType::getUnqual(fn.getContext()));
    auto* block = born ? llvm::dyn_cast_or_null<llvm::BasicBlock>(
                             static_cast<llvm::Value*>(born->block))
                       : nullptr;
    if (born && !born->parameter && born->loops > 0 && block &&
        block->getParent() == &fn) {
        auto* after = llvm::dyn_cast_or_null<llvm::Instruction>(
            static_cast<llvm::Value*>(born->after));
        llvm::IRBuilder<> b(fn.getContext());
        if (after && after->getParent() == block && !after->isTerminator())
            b.SetInsertPoint(block, std::next(after->getIterator()));
        else
            b.SetInsertPoint(block, block->getFirstInsertionPt());
        b.CreateStore(null, holder);
        born->holderNulled = true;
        return;
    }
    // Born once in an activation (or not through mapSuspendLocalSlot): null
    // from the entry on.
    llvm::BasicBlock& entry = fn.getEntryBlock();
    if (holder->getParent() == &entry &&
        llvm::none_of(entry, [&](llvm::Instruction& i) {
            auto* st = llvm::dyn_cast<llvm::StoreInst>(&i);
            return st && st->getPointerOperand() == holder;
        }))
        storeNullAtEntry(holder);
}


// §27.5: promote a local/param slot to a shared heap cell so that the
// enclosing function and any capturing closure access the same storage.
// Idempotent: a slot already boxed is reused (multiple lambdas capturing the
// same variable share one cell). Returns the cell pointer and, through
// `newSlot`, the `ptr`-typed alloca that now holds it.
//
// BUG-L2 / §27.5: `forLoopVar` selects the boxing strategy. When false
// (regular local/param), a single shared cell is allocated and reused across
// all loop iterations via a null-guard — the cell is not re-allocated on each
// iteration so accumulated writes are never discarded. When true (for-var loop
// variable), a fresh cell is created on every pass (the for-loop incBB keeps
// the original slot current, so each pass reads the correct iteration value).
llvm::Value* Emitter::boxLocalSlot(llvm::AllocaInst* slot,
                                   llvm::AllocaInst*& newSlot,
                                   bool forLoopVar,
                                   bool* wasGuardedBoxing,
                                   bool declaredOutsideLoop,
                                   bool localOutsideEveryLoop,
                                   FnCell fnCell) {
    // §27.5: this function asks the holder "is the cell made?". The answer is
    // right only if the holder is null from the variable's birth on.
    auto bornOf = [&](llvm::AllocaInst* own) -> LocalBirth* {
        auto found = localBirths_.find(own);
        return found == localBirths_.end() ? nullptr : &found->second;
    };
    auto it = cellVars_.find(slot);
    if (it != cellVars_.end()) {
        //
        // fix #2303 / §27.5: the cell allocation is emitted at the FIRST
        // boxLocalSlot call site, behind a null-check guard. A SUBSEQUENT call
        // (a second lambda capturing the same local) used to return the slot
        // value directly, assuming the first call's alloc had run. That is
        // sound only when the first call's basic block is always reached at
        // runtime — which is NOT the case when the first lambda lives behind
        // a conditional the runtime did not take. The second lambda then
        // stored the entry-block zero into its env, and the body dereferenced
        // address 0 → SEGV.
        //
        // Emit the guard HERE too: null-check the cell-holder, and if it is
        // still null (first alloc was skipped), allocate now from the
        // original-slot sync entry. The cell is then guaranteed to exist
        // before any lambda uses it, regardless of which capture path the
        // runtime took. The branch is predictable (non-null after the first
        // lambda runs), so the cost is one load + compare + predictable
        // branch per capture — well within the noise floor.
        //
        // `wasGuardedBoxing` stays FALSE: the cell was already allocated by
        // the first call (the caller is the SECOND+ capture, and the lower
        // lambda's additional-capture retain for strings/closures — #672,
        // lines ~1365-1376 — must still fire to balance the N envdtor
        // releases; that retain is gated on `!wasGuardedLocal`). Setting the
        // flag true here would suppress the retain → over-release / double
        // free on multi-lambda string/closure captures (the
        // `spec_27_5_28_9_672_string_two_lambda_capture_no_uaf` and three-
        // lambda siblings, which were green on base). The cell-free / box-
        // release branches the flag would otherwise gate are all in the
        // `!alreadyBoxed` path and are skipped for this call regardless.
        newSlot = slot;
        if (wasGuardedBoxing) *wasGuardedBoxing = false;

        llvm::Type* valTy = it->second;
        llvm::Function* fn = currentFn_;
        auto* allocBB = llvm::BasicBlock::Create(llvm_, "cell.alloc", fn);
        auto* doneBB  = llvm::BasicBlock::Create(llvm_, "cell.done",  fn);

        if (auto own = cellVarSyncSlot_.find(newSlot);
            own != cellVarSyncSlot_.end() && own->second)
            nullHolderFromBirth(bornOf(own->second), newSlot, *currentFn_);
        llvm::Value* existingCell = builder_.CreateLoad(
            ptrTy(), newSlot, "cell.existing");
        // fix #4210 (§27.5 / §28.9, v0.298): check if the cached cell was freed
        // by boxedCellFree in a previous loop iteration. The envdtor stores the
        // freed cell pointer to bz_freed_slot before calling free(); if our
        // cached cell matches, it is stale and fresh allocation runs.
        llvm::GlobalVariable* freedGlobal = getFreedSlotGlobal();
        llvm::Value* freedCell = builder_.CreateLoad(ptrTy(), freedGlobal, "freed.cell");
        llvm::Value* isStale = builder_.CreateICmpEQ(existingCell, freedCell, "cell.isstale");
        llvm::Value* isNull = builder_.CreateICmpEQ(
            existingCell, llvm::ConstantPointerNull::get(ptrTy()),
            "cell.isnull");
        llvm::Value* needsAlloc = builder_.CreateOr(isNull, isStale, "cell.needsalloc");
        builder_.CreateCondBr(needsAlloc, allocBB, doneBB);

        // Allocation branch: first pass (or previous alloc was skipped).
        builder_.SetInsertPoint(allocBB);
        llvm::Value* cellSize = builder_.CreatePtrToInt(
            builder_.CreateGEP(valTy,
                               llvm::ConstantPointerNull::get(ptrTy()),
                               {builder_.getInt32(1)}),
            i64());
        llvm::Value* cell = builder_.CreateCall(
            callocFn(), {builder_.getInt64(1), cellSize});
        noteCellHolderAlloc(newSlot, cell);  // fix #9569
        // Read the original slot's value (tracked in cellVarSyncSlot_) to
        // initialise the cell. If the sync entry is missing for any reason,
        // the cell stays at its calloc zero (the safe default for a value
        // type — the lambda will read 0, which is observably wrong but
        // never a crash; the spec's normal-edge release + the envdtor's
        // null-safe release keep the bookkeeping sound).
        auto syncIt = cellVarSyncSlot_.find(newSlot);
        if (syncIt != cellVarSyncSlot_.end()) {
            llvm::Value* cur = builder_.CreateLoad(
                valTy, syncIt->second, "preboxed");
            builder_.CreateStore(cur, cell);
            // fix #9025 / §27.5 / §28.9 (v0.359): the cell's own reference
            // to its seed (cellSeedRetainSlots_) — this branch allocates the
            // cell when the first capture site's allocation did not run.
            emitCellSeedRetain(syncIt->second, cur);
        }
        builder_.CreateStore(cell, newSlot);
        builder_.CreateBr(doneBB);

        // Done: cell ptr is in *newSlot.
        builder_.SetInsertPoint(doneBB);
        // fix #3484: from this join on, the holder is non-null on every path
        // through it — the guard above allocated it if it was not. Recorded so
        // fixupCapturedCellHolderReads can leave every read this block dominates
        // exactly as emitted.
        cellHolderReadyBlocks_[newSlot].push_back(doneBB);
        return builder_.CreateLoad(ptrTy(), newSlot, "cell");
    }
    llvm::Type* valTy = slot->getAllocatedType();

    // A variable that a state machine's frame carries has its holder already.
    llvm::AllocaInst* frameHolder = nullptr;
    for (const auto& [holder, own] : cellVarSyncSlot_)
        if (own == slot && smAllocaToField_.count(holder)) frameHolder = holder;
    // Null from the function's entry on, for "no cell yet".
    auto holderNullAtEntry = [&] {
        if (frameHolder) return frameHolder;
        llvm::AllocaInst* holder = entryAlloca(ptrTy());
        storeNullAtEntry(holder);
        return holder;
    };
    // Determine whether to use a fresh cell each iteration or a single reused
    // cell (null-guard).  A fresh cell is required when:
    //   (a) the slot is a for-var loop variable (forLoopVar=true), OR
    //   (b) the slot's value is re-initialised each iteration by code outside
    //       the boxing mechanism — detected by checking if any StoreInst that
    //       writes to `slot` is in the current basic block (the loop body).
    //       E.g. `using var r := new R()` inside a while loop re-stores into
    //       r_slot each iteration; using the null-guard would preserve the
    //       first iteration's (disposed) pointer in the cell.
    bool freshEachIteration = forLoopVar;
    // #823 / §27.5: a local declared inside a loop body is re-initialised each
    // iteration → fresh cell each pass. This is robust to nested control flow
    // (an inner loop / if-then) that puts the init store in a different basic
    // block than the capture site, which the current-BB store heuristic below
    // misses (it would then reuse one stale first-iteration cell).
    //
    // fix #9702 (§23.3 / §23.4 / §27.5, v0.360): an INLINED accessor's
    // parameter (an indexer parameter, a setter's `value`) carries #8864's
    // mark too — its binding re-executes in the caller's function on every
    // invocation, so a capture in the CALLER's loop must not keep a previous
    // invocation's cell. But a capture inside a loop of the accessor body
    // itself, DEEPER than the binding (`inlinedParamBinds_`, #9659), is one
    // activation's loop: the parameter is ONE variable across its passes
    // (§27.5), and the per-pass snapshot cell the mark chose there let the
    // loop's next write release the string a chained closure's cell still
    // held (MEASURED: heap-use-after-free in `lam$2`). That capture skips the
    // mark and takes #9659's one-cell choice below.
    std::size_t inlinedBindDepth = 0;
    const bool inlinedParamInBodyLoop =
        inlinedParamBindStore(slot, &inlinedBindDepth) &&
        loopStack_.size() > inlinedBindDepth;
    // fix #9737 (§22.4 / §27.5, v0.360): an inline-`out` recipient declared
    // outside every loop (the caller's `localOutsideEveryLoop`) is one
    // variable across the loop this capture sits in; its fresh mark
    // (`noteInlineOutVarSlot`) does not apply here, as it does not for the
    // declared `var` twin.
    const bool inlineOutOneVariable =
        localOutsideEveryLoop && inlineOutVarSlots_.count(slot);
    // §27.5 (v0.376): a variable born outside the loop that this capture is in
    // is ONE variable for the passes of that loop, wherever it was born: its
    // cell is made once in its life (the test below, with the holder null from
    // the birth on). A fresh cell at every pass of this loop would be a second
    // cell for the same variable, seeded from a slot that no longer has its
    // value. Fresh is right when the birth is in this very loop: the capture
    // then runs at most once in the variable's life.
    const auto born = localBirths_.find(slot);
    const bool bornOutsideThisLoop =
        born != localBirths_.end() && !born->second.parameter &&
        born->second.loops < loopStack_.size();
    if (!freshEachIteration && !inlinedParamInBodyLoop &&
        !inlineOutOneVariable && !bornOutsideThisLoop &&
        loopBodyDeclaredSlots_.count(slot))
        freshEachIteration = true;
    if (!freshEachIteration) {
        llvm::BasicBlock* cur = builder_.GetInsertBlock();
        // fix #9004 (§27.5, v0.359): the fresh (by-VALUE) mode snapshots the
        // variable's value into a per-iteration cell, so it is right only for a
        // RE-INITIALISATION — a store whose new value does not depend on the
        // old one (`using var r := new R()` inside a while loop, which
        // re-stores into r_slot each iteration; using the null-guard would
        // preserve the first iteration's (disposed) pointer in the cell).
        // A store that READS the slot is an ACCUMULATION (`k := k + i`), and
        // the by-value mode resets the accumulated value to the snapshot at
        // every iteration — so the capture observes a stale value (#9004).
        // §27.5 gives one cell per binding ("Modifications to a captured
        // variable inside the lambda are visible outside, and vice versa"),
        // so an accumulating local takes the by-CELL (guarded) mode, whose
        // cell the redirection below keeps in step with the loop's accesses.
        bool reInitialises = false;
        bool accumulates = false;
        for (llvm::Use& u : slot->uses()) {
            if (auto* si = llvm::dyn_cast<llvm::StoreInst>(u.getUser())) {
                if (si->getPointerOperand() != slot || si->getParent() != cur ||
                    si->hasMetadata(kFrameCopyMark))
                    continue;
                if (storeValueReadsSlot(si, slot))
                    accumulates = true;
                else
                    reInitialises = true;
            }
        }
        // An async or iterator body chooses the same way (#6279): the frame keeps
        // the holder and the slot from the declaration on (mapSuspendLocalSlot),
        // and the redirection of the pre-capture accesses, without which the
        // by-CELL mode is wrong, works there too.
        //
        // fix #9648 (§27.5, v0.360): a PARAMETER of the function being emitted
        // is ONE variable for the whole activation — it is bound once, by the
        // prologue's store of the incoming argument, BEFORE any loop of this
        // body is entered (a function body, a lambda body included, starts
        // with an empty `loopStack_`). So a store into its slot in the capture
        // site's block is a REASSIGNMENT of that one variable (`s := "ab" +
        // i.ToString()` in the loop), never a fresh binding, however little
        // the stored value depends on the old one. The by-VALUE mode got this
        // wrong: each pass captured a per-pass SNAPSHOT cell seeded from the
        // pre-boxing alloca, and the loop's next write — emitted against that
        // alloca, before the capture site — released the string the previous
        // pass's cell still pointed at. A closure kept alive through a chain
        // (`f := lambda() => prev() + s.Length`) then read the freed string:
        // a heap-use-after-free (#9648). §27.5 gives the variable one cell
        // ("Modifications to a captured variable inside the lambda are
        // visible outside, and vice versa"), so the parameter takes the
        // by-CELL (guarded) mode inside a loop, exactly as #9004's
        // accumulating store does, with `redirectSlotToCellHolder` keeping
        // the loop's pre-capture accesses on the cell and the loop-shared
        // parameter cell's own reclamation (#9556 / #9625's counted route)
        // unchanged. Recognised by the prologue's bind store — an
        // `llvm::Argument` of THIS function stored in its entry block — so a
        // parameter an INLINED body binds inside the caller's loop (an
        // inlined constructor's, an indexer's) is not mistaken for one. A
        // state machine's prologue binds from the frame (smRestoredParamSlots_).
        //
        // fix #9652 (§27.5, v0.360): the LOCAL twin. A `var` declared OUTSIDE
        // every loop of this body is bound once per activation too, so the
        // loop's `s := "ab" + i.ToString()` is a reassignment of that one
        // variable and the same snapshot cell made the same use-after-free.
        // A local has no prologue marker, so the caller says so
        // (`localOutsideEveryLoop`: the declaration's recorded scope depth is
        // at or outside the OUTERMOST loop's, in this body). A local declared
        // INSIDE a loop body is a fresh binding per pass (§27.5's freshness
        // sentence) and never reaches here — `loopBodyDeclaredSlots_` above
        // already chose the fresh cell for it.
        //
        // fix #9659 (§27.5, v0.360): the INLINED constructor body's twin of
        // #9648. Its parameters are bound to fresh slots at the `new` site, in
        // the caller's function, so the prologue marker below never sees them.
        // The binding site records each one (`inlinedParamBinds_`) with the
        // loop depth it was bound at: a capture inside a loop DEEPER than that
        // depth sits in a loop of the inlined body, entered after the binding,
        // so the parameter is one variable across that loop's passes. A
        // capture whose innermost loop is the CALLER's (the binding is
        // re-executed by each of its passes) keeps the choice below.
        bool oneVariableInLoop =
            !loopStack_.empty() &&
            (localOutsideEveryLoop || smRestoredParamSlots_.count(slot));
        if (inlinedParamInBodyLoop || bornOutsideThisLoop)
            oneVariableInLoop = true;
        if (!oneVariableInLoop && !loopStack_.empty() && currentFn_) {
            llvm::BasicBlock* entryBB = &currentFn_->getEntryBlock();
            for (llvm::Use& u : slot->uses()) {
                auto* si = llvm::dyn_cast<llvm::StoreInst>(u.getUser());
                if (!si || si->getPointerOperand() != slot ||
                    si->getParent() != entryBB)
                    continue;
                auto* arg =
                    llvm::dyn_cast<llvm::Argument>(si->getValueOperand());
                if (arg && arg->getParent() == currentFn_) {
                    oneVariableInLoop = true;
                    break;
                }
            }
        }
        if (!oneVariableInLoop && reInitialises && !accumulates)
            freshEachIteration = true;
    }

    if (freshEachIteration) {
        // Fresh cell each iteration: allocate and initialise from slot on every
        // pass (for-var loop variable fresh binding, or per-iteration re-init).
        // NOT guarded: a fresh cell is created every time this code runs.
        if (wasGuardedBoxing) *wasGuardedBoxing = false;
        // fix #8949 (§27.5 / §28.9, v0.359): the local is declared OUTSIDE
        // the loop this capture sits in and is only REASSIGNED by it (the
        // current-BB store above is the loop's own `k := k + i`, not a
        // re-initialisation), so this path allocates one cell per iteration
        // for ONE variable, each overwriting the holder. The deferred
        // owner-scope free reclaims the holder's LAST value only: MEASURED
        // 4 of 5 cells leaked per call. The caller proved the lambda
        // non-escaping, so by the time the NEXT pass reaches this capture
        // site the previous pass's closure is gone and nothing reads the
        // previous cell (the original slot is kept in sync, `cellVarSyncSlot_`
        // below, and is what this pass seeds from): free it before it is
        // overwritten. The holder is null-initialised in the entry block so
        // the first pass frees nothing; every other path to this site leaves
        // the holder either null or a live, not-yet-freed cell.
        llvm::AllocaInst* prevHolder = nullptr;
        if (declaredOutsideLoop && !forLoopVar) {
            prevHolder = holderNullAtEntry();
            llvm::Value* old =
                builder_.CreateLoad(ptrTy(), prevHolder, "cell.prev");
            if (fnCell == FnCell::Inherits) {
                // §27.5 / §28.9 (v0.361): the first pass's cell took over the
                // local's reference; each later pass's cell takes its own.
                // The frame gives back the previous pass's cell, and that
                // cell's last holder gives back its value.
                refs_->emitClosureRetain(builder_.CreateSelect(
                    builder_.CreateICmpEQ(
                        old, llvm::ConstantPointerNull::get(ptrTy())),
                    llvm::ConstantPointerNull::get(ptrTy()),
                    builder_.CreateLoad(ptrTy(), slot, "fn.rebox")));
                emitCellReleaseClosure(old);
            } else if (fnCell == FnCell::Seeded) {
                emitCellReleaseClosure(old);
            } else if (fnCell == FnCell::Unreleased) {
                // Counted by its environments only: nothing here frees it.
            } else {
                builder_.CreateCall(freeFn(), {old});
            }
        }
        llvm::Value* cellSize = builder_.CreatePtrToInt(
            builder_.CreateGEP(valTy, llvm::ConstantPointerNull::get(ptrTy()),
                               {builder_.getInt32(1)}),
            i64());
        llvm::Value* cell = builder_.CreateCall(callocFn(),
                                                {builder_.getInt64(1), cellSize});
        llvm::Value* cur2 = builder_.CreateLoad(valTy, slot, "preboxed");
        builder_.CreateStore(cur2, cell);
        emitCellSeedRetain(slot, cur2);  // fix #9025: see cellSeedRetainSlots_
        // Deliberately a BARE `entryAlloca`: this path's holder is NOT
        // null-initialised here (except for `prevHolder`, above, and the holder
        // that a frame carries). On a path that never reaches this capture site
        // its content is undef, which `fix #4612` repairs — but only for the
        // holders whose reads that fix actually guards, from
        // `fixupCapturedCellHolderReads`, so an unconditional capture keeps the
        // IR it had. An entry-block `store null` is not inert: see the measured
        // LeakSanitizer row quoted at that site.
        newSlot = prevHolder    ? prevHolder
                  : frameHolder ? frameHolder
                                : entryAlloca(ptrTy());
        builder_.CreateStore(cell, newSlot);
        noteCellHolderAlloc(newSlot, cell);  // fix #9569
        cellVars_[newSlot] = valTy;
        if (LocalBirth* b = bornOf(slot)) b->holder = newSlot;
        // fix #3484: the fresh path stores unconditionally, so the holder is
        // non-null from here on through this block. The block is recorded so
        // every read this capture site DOMINATES stays bit-identical to what it
        // was before #3484 — an unconditional capture never reaches the fixup.
        cellHolderReadyBlocks_[newSlot].push_back(builder_.GetInsertBlock());
        // fix #4612 (§27.5, v0.306): record the fall-back slot for the fresh
        // path too. #3484 gave every EXPOSED holder read a null fallback, but
        // `boxedStorage` enrols a read only when the holder has a
        // `cellVarSyncSlot_` entry — and this path recorded none, so the whole
        // fresh family (a local DECLARED IN A LOOP BODY, per #823's
        // `loopBodyDeclaredSlots_` arm, or one re-initialised each pass) was
        // outside the repair. That is precisely the shape the reclaim sites
        // rely on the repair for: `boxedCellFree`, #1017's deferred free and
        // #4509's `cellRelease` each NULL the holder after reclaiming, by
        // design, "leaving boxLocalSlot's guard to allocate a fresh cell on the
        // next capture" — which never happens on an iteration that does not
        // reach the capture site. The next iteration's scope-end disposal then
        // loaded the null holder and dereferenced it (`SEGV on unknown address
        // 0x0`, the issue's repro: a `using var` local declared in a `for` body
        // and captured by a lambda inside an `if`).
        //
        // The fall-back is sound for exactly the reason it is on the guarded
        // path: `slot` is the variable's pre-boxing storage, it is what this
        // path's own `preboxed` load seeds the cell from, and on this family it
        // is re-initialised by the declaration on every pass (the declaration
        // was lowered BEFORE the boxing, so its store still targets `slot`).
        // Holder null ⇒ no cell exists for this pass, nothing else can observe
        // the variable, and `slot` IS its storage. Holder set ⇒ the select folds
        // to the cell and §27.5 sharing is unchanged.
        //
        // NOT for a for-var loop variable. The entry doubles as the write-back
        // registration `syncCellToOrigSlot` consults, and a for-var's original
        // slot is the loop's own induction storage, which its `incBB` manages
        // directly — mirroring a body write into it would perturb the iteration
        // count. The for-var's conditional-capture shape is measured NOT to
        // crash (its stale holder still addresses a live cell, since nothing
        // reclaims it) and is left alone here.
        if (!forLoopVar) cellVarSyncSlot_[newSlot] = slot;
        return cell;
    }

    // Regular local declared outside the loop: guarded boxing — allocate and
    // initialise the cell exactly once (first pass); reuse it on subsequent
    // passes (loop re-entry) so accumulated writes are never reset from the
    // stale original slot.
    // The cell-holder alloca lives in the entry block and is null-initialised
    // there so the runtime guard can distinguish first vs. subsequent passes.
    // GUARDED: the cell outlives any inner scope (loop body) where it is used.
    // The caller must NOT free this cell at inner-scope exit.
    if (wasGuardedBoxing) *wasGuardedBoxing = true;
    newSlot = holderNullAtEntry();
    nullHolderFromBirth(bornOf(slot), newSlot, *currentFn_);
    if (LocalBirth* b = bornOf(slot)) b->holder = newSlot;

    // Runtime guard.
    llvm::Function* fn = currentFn_;
    auto* allocBB = llvm::BasicBlock::Create(llvm_, "cell.alloc", fn);
    auto* doneBB  = llvm::BasicBlock::Create(llvm_, "cell.done",  fn);

    llvm::Value* existingCell =
        builder_.CreateLoad(ptrTy(), newSlot, "cell.existing");
    llvm::Value* isNull = builder_.CreateICmpEQ(
        existingCell, llvm::ConstantPointerNull::get(ptrTy()), "cell.isnull");
    builder_.CreateCondBr(isNull, allocBB, doneBB);

    // Allocation branch: first pass only.
    builder_.SetInsertPoint(allocBB);
    llvm::Value* cellSize = builder_.CreatePtrToInt(
        builder_.CreateGEP(valTy, llvm::ConstantPointerNull::get(ptrTy()),
                           {builder_.getInt32(1)}),
        i64());
    llvm::Value* cell = builder_.CreateCall(callocFn(),
                                            {builder_.getInt64(1), cellSize});
    llvm::Value* cur = builder_.CreateLoad(valTy, slot, "preboxed");
    builder_.CreateStore(cur, cell);
    emitCellSeedRetain(slot, cur);  // fix #9025: see cellSeedRetainSlots_
    builder_.CreateStore(cell, newSlot);
    noteCellHolderAlloc(newSlot, cell);  // fix #9569
    builder_.CreateBr(doneBB);

    // Done: cell ptr is in *newSlot.
    builder_.SetInsertPoint(doneBB);
    llvm::Value* cellPtr = builder_.CreateLoad(ptrTy(), newSlot, "cell");

    // fix #3484 (§27.5, v0.283): this join is where the holder becomes valid.
    // Any read the block DOMINATES is safe as emitted; any read it does not —
    // the whole point of the issue, a capture site inside a `case` arm / `if`
    // body / if-expression arm / zero-trip loop — needs the null fallback
    // fixupCapturedCellHolderReads adds.
    cellHolderReadyBlocks_[newSlot].push_back(doneBB);

    cellVars_[newSlot] = valTy;
    // §27.5 / #673: record the original slot so writes to the cell also
    // sync back to the pre-boxing alloca.  This keeps pre-emitted code
    // (e.g. a while-loop condition already lowered before boxing) in sync.
    cellVarSyncSlot_[newSlot] = slot;
    return cellPtr;
}


// fix #9004 (§27.5, v0.359): the address a captured local's VALUE is read from
// and written to once the capture site has been lowered: the cell the holder
// names when there is one, the pre-boxing alloca when there is not.
//
// This is the funnel `boxedStorage` hands to the accesses emitted AFTER the
// capture site (fix #3484's null fall-back), written out here because the
// accesses it serves are emitted BEFORE the capture site.  The fixup cannot
// serve them: it decides "does this read need a fall-back" by asking whether
// the capture's join block DOMINATES the read, and a pre-capture read is never
// dominated by it (it precedes the capture in the block order) — so the fixup
// would leave those reads addressing a null holder on the first pass.  Its
// DECLINE 3 (a fall-back slot that does not round-trip across a suspend)
// would leave them without a fall-back at all.
llvm::Value* Emitter::cellHolderAddress(llvm::AllocaInst* holder,
                                        llvm::AllocaInst* fallBack) {
    llvm::Value* cell = builder_.CreateLoad(ptrTy(), holder, "cell");
    llvm::Value* isNull = builder_.CreateICmpEQ(
        cell, llvm::ConstantPointerNull::get(ptrTy()), "cell.unset");
    return builder_.CreateSelect(isNull, fallBack, cell, "cell.orslot");
}


// fix #9004 (§27.5, v0.359): redirect the accesses the enclosing body already
// emitted against a captured local's PRE-BOXING alloca to the cell holder's
// address, so the variable has ONE storage in the enclosing body too.
//
// §27.5: "Captured variables are heap-allocated in a closure object ...
// Modifications to a captured variable inside the lambda are visible outside,
// and vice versa."  The compiler lowers the enclosing body's statements in
// order, so the accesses to the local that come BEFORE the capture site were
// emitted against the pre-boxing alloca and only the accesses that come AFTER
// it go through the cell holder.  Two storages for one binding, and in a loop
// the closure observes a stale value (#9004).
//
// The redirection is the same funnel the post-capture accesses use, so the
// variable's value lives in the cell from the moment the cell exists and in
// the pre-boxing alloca before that — one binding, one value.
// The redirection is needed exactly when the capture site sits INSIDE a loop:
// the accesses emitted before the capture site then run again on the next
// iteration, AFTER the cell exists, and would otherwise read and write the
// pre-boxing alloca while the closure reads and writes the cell.  Outside a
// loop the pre-capture accesses run before the cell exists, so the pre-boxing
// alloca IS the variable's storage there and the two agree.
//
// Every use of the slot goes, not a list of shapes: an address that stayed on the
// slot when it was handed to a `ref` / `out` parameter made the callee write, and
// release, a second storage (#9699, #9725). The one exception:
//
// In an async or iterator body the copies between the slot and the frame stay
// on the slot (kFrameCopyMark): the slot and the holder each have a field, and a
// restore sent to the cell would undo what a closure wrote while the body was
// suspended.
//
// An exit of the scope that was lowered before the capture gives back the
// reference that the slot holds (kOwnSlotMark). That stays on the slot too: once
// the cell exists it has the reference, and a closure can still hold the cell.
// So the exit gives back what the slot holds where there is no cell.
//
// The caller admits only the GUARDED (by-CELL) capture: in the FRESH
// (by-VALUE) mode the cell is a per-pass SNAPSHOT seeded from the pre-boxing
// alloca, so the pre-boxing alloca is that pass's storage and the redirection
// would make the seed read the cell it is about to replace.  The by-CELL mode
// keeps ONE cell for the binding's lifetime, so the cell — and the pre-boxing
// alloca before it exists — is the binding's storage.
//
// `users` is the slot's user list as it stood BEFORE the capture's own
// instructions were emitted: the allocation branch's seed load reads the
// pre-boxing alloca on purpose (it is what seeds the cell), and the guard's
// holder load reads the holder.
void Emitter::redirectSlotToCellHolder(llvm::AllocaInst* slot,
                                       llvm::AllocaInst* holder,
                                       const std::vector<llvm::User*>& users) {
    // fix #9659 / #9702 (§27.5 / §28.9, v0.360): a parameter of an INLINED body
    // (a constructor's, an accessor's) bound inside a CALLER loop is a fresh
    // variable for every activation, but a guarded holder is an entry-block
    // alloca of the caller, null-initialised once per CALLER activation. Null
    // the holder at the parameter's recorded binding store, so every activation
    // allocates its own cell at its first capture; that store stays on the
    // pre-boxing alloca, which is the parameter's storage until that capture.
    // See captureParam for the measured failure.
    std::size_t bindLoopDepth = 0;
    llvm::StoreInst* bind = inlinedParamBindStore(slot, &bindLoopDepth);
    if (bindLoopDepth == 0 || slot == holder) bind = nullptr;
    if (bind)
        llvm::IRBuilder<>(bind).CreateStore(
            llvm::ConstantPointerNull::get(ptrTy()), holder);
    if (loopStack_.empty()) return;
    // An already-boxed slot IS the cell holder (boxLocalSlot's already-boxed
    // path sets the holder to the slot it is handed): the "pre-capture accesses"
    // of that call are reads and writes of the CELL POINTER, not of the
    // variable's value, and the first capture already redirected the value
    // accesses.
    if (slot == holder) return;
    llvm::IRBuilder<>::InsertPointGuard guard(builder_);
    // The stores of the variable's own binding run before the birth nulls the
    // holder: the slot is the variable then, whatever cell an earlier life of
    // the variable left in the holder.
    const auto born = localBirths_.find(slot);
    auto bindsVariable = [&](llvm::Instruction* inst) {
        return born != localBirths_.end() &&
               llvm::any_of(born->second.binds, [&](const llvm::WeakVH& b) {
                   return static_cast<llvm::Value*>(b) == inst;
               });
    };
    for (llvm::User* u : users) {
        auto* inst = llvm::dyn_cast<llvm::Instruction>(u);
        if (!inst || inst == bind || inst->getFunction() != currentFn_) continue;
        if (bindsVariable(inst)) continue;
        if (inst->hasMetadata(kFrameCopyMark)) continue;
        if (inst->hasMetadata(kOwnSlotMark)) {
            // A seeded cell took a reference of its own, not the slot's.
            auto seed = cellSeedRetainSlots_.find(slot);
            const bool slotKeepsItsOwn =
                seed != cellSeedRetainSlots_.end() &&
                seed->second != CellSeedKind::TakenOver;
            if (!llvm::isa<llvm::LoadInst>(inst) || slotKeepsItsOwn) continue;
            nullHolderFromBirth(
                born == localBirths_.end() ? nullptr : &born->second, holder,
                *currentFn_);
            builder_.SetInsertPoint(inst->getNextNode());
            auto* nullp = llvm::ConstantPointerNull::get(ptrTy());
            llvm::Value* held = builder_.CreateSelect(
                builder_.CreateICmpEQ(
                    loadCaptureCellHolder(holder, "cell.none.ptr"), nullp,
                    "cell.none"),
                inst, nullp);
            inst->replaceUsesWithIf(held, [&](const llvm::Use& use) {
                return use.getUser() != held;
            });
            continue;
        }
        // These describe the alloca itself, not the variable's value.
        if (inst->isLifetimeStartOrEnd() || inst->isDebugOrPseudoInst())
            continue;
        // Every other use is a use of the variable, whatever the instruction:
        // a load, a store, a field address, or the address handed to a callee
        // (`ref` / `out`, §22.3; a record's `this`).
        //
        // fix #9099 (§27.5 / §28.3, v0.359): the instruction is changed in
        // place, never erased and rebuilt. A receiver that is already in a C++
        // vector of call arguments when a lambda index argument captures it
        // would otherwise name a freed instruction.
        if (auto* phi = llvm::dyn_cast<llvm::PHINode>(inst)) {
            // The address is needed at the end of the incoming block.
            std::unordered_map<llvm::BasicBlock*, llvm::Value*> atEnd;
            for (unsigned i = 0, e = phi->getNumIncomingValues(); i < e; ++i) {
                if (phi->getIncomingValue(i) != slot) continue;
                llvm::Value*& addr = atEnd[phi->getIncomingBlock(i)];
                if (!addr) {
                    builder_.SetInsertPoint(
                        phi->getIncomingBlock(i)->getTerminator());
                    addr = cellHolderAddress(holder, slot);
                }
                phi->setIncomingValue(i, addr);
            }
            continue;
        }
        // A user that names the slot twice is in `users` twice.
        if (llvm::none_of(inst->operands(),
                          [&](const llvm::Use& op) { return op == slot; }))
            continue;
        builder_.SetInsertPoint(inst);
        inst->replaceUsesOfWith(slot, cellHolderAddress(holder, slot));
    }
}


// §27.5: the pending disposals of a captured variable go to its cell with it.
//
// §37.8 (v0.377): not the release of an inline array of strings. The slot and
// the cell hold one reference each per element (CellSeedKind::StringSlots), and
// the slot gives its own back wherever the variable's scope ends, whether a
// cell was made or not. The cell's end does not release the elements yet (a
// leak). The cell of an array of records or choices takes no references, so it
// has the slot's and that release goes (a leak as well).
void Emitter::rebindDisposalSlot(llvm::AllocaInst* oldSlot,
                                 llvm::AllocaInst* newSlot) {
    if (oldSlot == newSlot) return;
    for (auto& scope : disposeStack_) {
        std::erase_if(scope, [&](const Disposal& d) {
            return d.slot == oldSlot && d.inlineArrayStringFields &&
                   !holdsStringSlots(d.inlineArrayElemType);
        });
        for (Disposal& d : scope)
            if (d.slot == oldSlot && !d.inlineArrayStringFields)
                d.slot = newSlot;
    }
}


namespace {
// §27.5: recursive capture-set walker. Visits every sub-expression and
// sub-statement of a node, recording the symbol of any identifier reference.
// Nested lambdas are descended into so their captures of an outer scope are
// counted too. The walk over-approximates harmlessly (e.g. it records a
// lambda's own parameters and inner locals as well); the caller intersects
// the result against the enclosing function's known locals/params.
struct CaptureWalker {
    const sema::SemaContext& ctx;
    std::unordered_set<const sema::Symbol*>& out;
    // When set, the walk stays in the expressions of this ONE statement: it
    // enters neither the statements nested in it nor a lambda.
    const ast::Stmt* own = nullptr;
    bool insideExpr = false;

    void expr(const ast::Expr* e) {
        if (!e) return;
        if (auto* id = dynamic_cast<const ast::IdentifierExpr*>(e)) {
            if (sema::Symbol* s = ctx.exprSymbol(*id)) out.insert(s);
            return;
        }
        if (auto* m = dynamic_cast<const ast::MemberAccessExpr*>(e)) {
            expr(m->target.get()); return; }
        if (auto* m = dynamic_cast<const ast::NullCondMemberExpr*>(e)) {
            expr(m->target.get()); return; }
        if (auto* c = dynamic_cast<const ast::CallExpr*>(e)) {
            expr(c->callee.get());
            for (auto& a : c->args) expr(a.value.get());
            return; }
        if (auto* c = dynamic_cast<const ast::NullCondCallExpr*>(e)) {
            expr(c->callee.get());
            for (auto& a : c->args) expr(a.value.get());
            return; }
        if (auto* ix = dynamic_cast<const ast::IndexExpr*>(e)) {
            expr(ix->target.get());
            for (auto& a : ix->indices) expr(a.value.get());
            return; }
        if (auto* b = dynamic_cast<const ast::BinaryExpr*>(e)) {
            expr(b->left.get()); expr(b->right.get()); return; }
        if (auto* u = dynamic_cast<const ast::UnaryExpr*>(e)) {
            expr(u->operand.get()); return; }
        if (auto* p = dynamic_cast<const ast::PostfixBangExpr*>(e)) {
            expr(p->operand.get()); return; }
        if (auto* t = dynamic_cast<const ast::TypeTestExpr*>(e)) {
            expr(t->operand.get()); return; }
        if (auto* c = dynamic_cast<const ast::ConditionalExpr*>(e)) {
            expr(c->condition.get()); expr(c->thenValue.get());
            expr(c->elseValue.get()); return; }
        if (auto* t = dynamic_cast<const ast::ThrowExpr*>(e)) {
            expr(t->operand.get()); return; }
        if (auto* r = dynamic_cast<const ast::RangeExpr*>(e)) {
            expr(r->lo.get()); expr(r->hi.get()); expr(r->step.get());
            return; }
        if (auto* n = dynamic_cast<const ast::NewExpr*>(e)) {
            for (auto& a : n->args) expr(a.value.get());
            return; }
        if (auto* w = dynamic_cast<const ast::WithExpr*>(e)) {
            expr(w->source.get());
            for (auto& a : w->assigns) expr(a.value.get());
            return; }
        if (auto* cl = dynamic_cast<const ast::CollectionLiteralExpr*>(e)) {
            for (auto& el : cl->elements) expr(el.get());
            for (auto& k : cl->keys) expr(k.get());
            return; }
        if (auto* is = dynamic_cast<const ast::InterpolatedStringExpr*>(e)) {
            for (auto& part : is->parts) expr(part.expr.get());
            return; }
        if (auto* lam = dynamic_cast<const ast::LambdaExpr*>(e)) {
            if (own) return;
            // Descend into nested lambdas: their references reach the
            // grandparent scope too.
            if (lam->exprBody) expr(lam->exprBody.get());
            for (auto& s : lam->stmts) stmt(s.get());
            return; }
        // The statements inside an expression are part of it.
        llvm::SaveAndRestore inside(insideExpr, true);
        if (auto* ce = dynamic_cast<const ast::CaseExpr*>(e)) {
            expr(ce->scrutinee.get());
            for (auto& arm : ce->arms) {
                expr(arm.guard.get());
                expr(arm.exprBody.get());
                for (auto& s : arm.stmts) stmt(s.get());
            }
            return; }
        // fix #4527 / §17.15 (v0.216): the BINDING ATOM `(var y := E; body)`.
        // Its clauses are embedded plain-`var` LocalDecl nodes and its body is
        // one full Expression, so an enclosing local it references can sit in
        // either — and without this arm a BindExpr fell through to the leaf
        // tail below, taking BOTH with it. A symbol invisible here never
        // reaches `capturedSyms`, so the closure gets no env field for it and
        // the reference does not lower at all: measured on origin/main
        // (6c05b4cf) as "internal: lowerLocalDecl's initializer expression
        // failed to lower to a value for this local's slot (degraded to a
        // zero-initialized value) — #2434" on
        // `var x := 7; var f := lambda(): int => (var y := x; y + 1);`.
        //
        // The same atom compiles today when it captures nothing, and when it
        // names the lambda's OWN parameter (bound by the lambda, never routed
        // through this walker) — so the gap is precisely the capture path.
        // Clauses go through `stmt`, whose LocalDecl arm already walks an
        // initializer; nothing about a clause differs from any other `var`.
        if (auto* bx = dynamic_cast<const ast::BindExpr*>(e)) {
            for (auto& c : bx->clauses) stmt(c.get());
            expr(bx->body.get());
            return; }
        // Literals and other leaf expressions: nothing to do.
    }

    void stmt(const ast::Stmt* s) {
        if (!s || (own && s != own && !insideExpr)) return;
        if (auto* ld = dynamic_cast<const ast::LocalDecl*>(s)) {
            expr(ld->initializer.get()); return; }
        if (auto* lc = dynamic_cast<const ast::LocalConstDecl*>(s)) {
            expr(lc->value.get()); return; }
        if (auto* r = dynamic_cast<const ast::ReturnStmt*>(s)) {
            expr(r->value.get()); return; }
        if (auto* es = dynamic_cast<const ast::ExpressionStmt*>(s)) {
            expr(es->expr.get()); return; }
        if (auto* ts = dynamic_cast<const ast::ThrowStmt*>(s)) {
            expr(ts->value.get()); return; }
        if (auto* as = dynamic_cast<const ast::AssignmentStmt*>(s)) {
            expr(as->target.get()); expr(as->value.get()); return; }
        if (auto* inc = dynamic_cast<const ast::IncrementStmt*>(s)) {
            expr(inc->target.get()); return; }
        if (auto* ds = dynamic_cast<const ast::DiscardStmt*>(s)) {
            expr(ds->value.get()); return; }
        if (auto* ys = dynamic_cast<const ast::YieldStmt*>(s)) {
            expr(ys->value.get()); return; }
        if (auto* is = dynamic_cast<const ast::IfStmt*>(s)) {
            expr(is->ifBranch.condition.get());
            for (auto& b : is->ifBranch.body) stmt(b.get());
            for (auto& br : is->elifBranches) {
                expr(br.condition.get());
                for (auto& b : br.body) stmt(b.get());
            }
            for (auto& b : is->elseBody) stmt(b.get());
            return; }
        if (auto* ws = dynamic_cast<const ast::WhileStmt*>(s)) {
            expr(ws->condition.get());
            for (auto& b : ws->body) stmt(b.get());
            return; }
        if (auto* fs = dynamic_cast<const ast::ForStmt*>(s)) {
            expr(fs->iterable.get()); expr(fs->withExpr.get());
            for (auto& b : fs->body) stmt(b.get());
            return; }
        if (auto* d = dynamic_cast<const ast::DoEndBlock*>(s)) {
            for (auto& b : d->body) stmt(b.get());
            return; }
        if (auto* ts = dynamic_cast<const ast::TryStmt*>(s)) {
            for (auto& b : ts->body) stmt(b.get());
            for (auto& c : ts->catches) {
                expr(c.guard.get());
                stmt(c.body.get());
            }
            for (auto& b : ts->finallyBody) stmt(b.get());
            return; }
        if (auto* cs = dynamic_cast<const ast::CaseStmt*>(s)) {
            expr(cs->scrutinee.get());
            for (auto& arm : cs->arms) {
                expr(arm.guard.get());
                expr(arm.exprBody.get());
                for (auto& a : arm.stmts) stmt(a.get());
            }
            return; }
        // BreakStmt / ContinueStmt: no sub-expressions.
    }
};

// §27.5 / #754: collect the OUTERMOST LambdaExpr nodes appearing in a statement
// list, WITHOUT descending into the lambdas themselves. The caller runs
// collectCapturedSyms on each (which DOES descend into nested lambdas), so a
// for-var captured only by a nested lambda is still detected. Mirrors
// CaptureWalker's traversal of the AST, but records lambdas instead of symbols.
struct LambdaCollector {
    std::vector<const ast::LambdaExpr*>& out;
    // §27.5 / #672: when true, also descend INTO each recorded lambda's body so
    // every nested LambdaExpr is collected (one entry per closure env). When
    // false (the #754 default), only the outermost lambdas are recorded.
    bool descend = false;
    // As CaptureWalker::own.
    const ast::Stmt* own = nullptr;
    bool insideExpr = false;

    void expr(const ast::Expr* e) {
        if (!e) return;
        if (auto* lam = dynamic_cast<const ast::LambdaExpr*>(e)) {
            out.push_back(lam);
            if (descend) {
                if (lam->exprBody) expr(lam->exprBody.get());
                for (auto& s : lam->stmts) stmt(s.get());
            }
            return;  // outermost only unless descend is set
        }
        if (auto* m = dynamic_cast<const ast::MemberAccessExpr*>(e)) {
            expr(m->target.get()); return; }
        if (auto* m = dynamic_cast<const ast::NullCondMemberExpr*>(e)) {
            expr(m->target.get()); return; }
        if (auto* c = dynamic_cast<const ast::CallExpr*>(e)) {
            expr(c->callee.get());
            for (auto& a : c->args) expr(a.value.get());
            return; }
        if (auto* c = dynamic_cast<const ast::NullCondCallExpr*>(e)) {
            expr(c->callee.get());
            for (auto& a : c->args) expr(a.value.get());
            return; }
        if (auto* ix = dynamic_cast<const ast::IndexExpr*>(e)) {
            expr(ix->target.get());
            for (auto& a : ix->indices) expr(a.value.get());
            return; }
        if (auto* b = dynamic_cast<const ast::BinaryExpr*>(e)) {
            expr(b->left.get()); expr(b->right.get()); return; }
        if (auto* u = dynamic_cast<const ast::UnaryExpr*>(e)) {
            expr(u->operand.get()); return; }
        if (auto* p = dynamic_cast<const ast::PostfixBangExpr*>(e)) {
            expr(p->operand.get()); return; }
        if (auto* t = dynamic_cast<const ast::TypeTestExpr*>(e)) {
            expr(t->operand.get()); return; }
        if (auto* c = dynamic_cast<const ast::ConditionalExpr*>(e)) {
            expr(c->condition.get()); expr(c->thenValue.get());
            expr(c->elseValue.get()); return; }
        if (auto* t = dynamic_cast<const ast::ThrowExpr*>(e)) {
            expr(t->operand.get()); return; }
        if (auto* r = dynamic_cast<const ast::RangeExpr*>(e)) {
            expr(r->lo.get()); expr(r->hi.get()); expr(r->step.get());
            return; }
        if (auto* n = dynamic_cast<const ast::NewExpr*>(e)) {
            for (auto& a : n->args) expr(a.value.get());
            return; }
        if (auto* w = dynamic_cast<const ast::WithExpr*>(e)) {
            expr(w->source.get());
            for (auto& a : w->assigns) expr(a.value.get());
            return; }
        if (auto* cl = dynamic_cast<const ast::CollectionLiteralExpr*>(e)) {
            for (auto& el : cl->elements) expr(el.get());
            for (auto& k : cl->keys) expr(k.get());
            return; }
        if (auto* is = dynamic_cast<const ast::InterpolatedStringExpr*>(e)) {
            for (auto& part : is->parts) expr(part.expr.get());
            return; }
        // The statements inside an expression are part of it.
        llvm::SaveAndRestore inside(insideExpr, true);
        if (auto* ce = dynamic_cast<const ast::CaseExpr*>(e)) {
            expr(ce->scrutinee.get());
            for (auto& arm : ce->arms) {
                expr(arm.guard.get());
                expr(arm.exprBody.get());
                for (auto& s : arm.stmts) stmt(s.get());
            }
            return; }
        // Literals and other leaf expressions: nothing to do.
    }

    void stmt(const ast::Stmt* s) {
        if (!s || (own && s != own && !insideExpr)) return;
        if (auto* ld = dynamic_cast<const ast::LocalDecl*>(s)) {
            expr(ld->initializer.get()); return; }
        if (auto* lc = dynamic_cast<const ast::LocalConstDecl*>(s)) {
            expr(lc->value.get()); return; }
        if (auto* r = dynamic_cast<const ast::ReturnStmt*>(s)) {
            expr(r->value.get()); return; }
        if (auto* es = dynamic_cast<const ast::ExpressionStmt*>(s)) {
            expr(es->expr.get()); return; }
        if (auto* ts = dynamic_cast<const ast::ThrowStmt*>(s)) {
            expr(ts->value.get()); return; }
        if (auto* as = dynamic_cast<const ast::AssignmentStmt*>(s)) {
            expr(as->target.get()); expr(as->value.get()); return; }
        if (auto* inc = dynamic_cast<const ast::IncrementStmt*>(s)) {
            expr(inc->target.get()); return; }
        if (auto* ds = dynamic_cast<const ast::DiscardStmt*>(s)) {
            expr(ds->value.get()); return; }
        if (auto* ys = dynamic_cast<const ast::YieldStmt*>(s)) {
            expr(ys->value.get()); return; }
        if (auto* is = dynamic_cast<const ast::IfStmt*>(s)) {
            expr(is->ifBranch.condition.get());
            for (auto& b : is->ifBranch.body) stmt(b.get());
            for (auto& br : is->elifBranches) {
                expr(br.condition.get());
                for (auto& b : br.body) stmt(b.get());
            }
            for (auto& b : is->elseBody) stmt(b.get());
            return; }
        if (auto* ws = dynamic_cast<const ast::WhileStmt*>(s)) {
            expr(ws->condition.get());
            for (auto& b : ws->body) stmt(b.get());
            return; }
        if (auto* fs = dynamic_cast<const ast::ForStmt*>(s)) {
            expr(fs->iterable.get()); expr(fs->withExpr.get());
            for (auto& b : fs->body) stmt(b.get());
            return; }
        if (auto* d = dynamic_cast<const ast::DoEndBlock*>(s)) {
            for (auto& b : d->body) stmt(b.get());
            return; }
        if (auto* ts = dynamic_cast<const ast::TryStmt*>(s)) {
            for (auto& b : ts->body) stmt(b.get());
            for (auto& c : ts->catches) {
                expr(c.guard.get());
                stmt(c.body.get());
            }
            for (auto& b : ts->finallyBody) stmt(b.get());
            return; }
        if (auto* cs = dynamic_cast<const ast::CaseStmt*>(s)) {
            expr(cs->scrutinee.get());
            for (auto& arm : cs->arms) {
                expr(arm.guard.get());
                expr(arm.exprBody.get());
                for (auto& a : arm.stmts) stmt(a.get());
            }
            return; }
        // BreakStmt / ContinueStmt: no sub-expressions.
    }
};
}  // namespace


void Emitter::collectCapturedSyms(
        const ast::LambdaExpr& lam,
        std::unordered_set<const sema::Symbol*>& out) {
    CaptureWalker w{ctx_, out};
    if (lam.exprBody) w.expr(lam.exprBody.get());
    for (auto& s : lam.stmts) w.stmt(s.get());
}


std::vector<std::pair<const ast::LambdaExpr*,
                      std::unordered_set<const sema::Symbol*>>>
capturesNamedBeside(const sema::SemaContext& ctx, const ast::Stmt& s) {
    std::vector<std::pair<const ast::LambdaExpr*,
                          std::unordered_set<const sema::Symbol*>>> out;
    std::vector<const ast::LambdaExpr*> lambdas;
    LambdaCollector{lambdas, /*descend=*/false, &s}.stmt(&s);
    if (lambdas.empty()) return out;
    std::unordered_set<const sema::Symbol*> used;
    CaptureWalker{ctx, used, &s}.stmt(&s);
    for (const ast::LambdaExpr* lam : lambdas) {
        std::unordered_set<const sema::Symbol*> captured;
        CaptureWalker w{ctx, captured};
        if (lam->exprBody) w.expr(lam->exprBody.get());
        for (auto& inner : lam->stmts) w.stmt(inner.get());
        std::erase_if(captured, [&](auto* sym) { return !used.count(sym); });
        if (!captured.empty()) out.emplace_back(lam, std::move(captured));
    }
    return out;
}


// §27.5, §22.3 (v0.376): a captured variable is ONE storage: its slot until
// its cell is made, the cell from then on, and the holder says which (null: the
// slot). A statement that uses the variable AND holds the lambda that captures
// it can take the variable's address before the lambda is lowered and use it
// after (`F(ref x, lambda(): int => x)`, `x.A := G(lambda(): int => x.A)`), so
// the cell must exist before the statement, on every path that reaches it.
//
// If no capture of the variable has been lowered yet, the first capture's work
// is done here, and the lambda then takes the cell over with everything that
// belongs to a first capture. If one has, it need not have RUN on this path:
// the holder is asked at run time, never cellVars_.
//
// A variable that only the lambda names keeps the cell that its capture makes:
// nothing else in the statement can hold its address.
void Emitter::makeCellsAhead(const ast::Stmt& s) {
    if (!builder_.GetInsertBlock() ||
        terminatorOrNull(builder_.GetInsertBlock()))
        return;
    // §27.5, §37.8 (v0.376): a parameter whose cell is made ahead has no birth
    // site of its own (mapSuspendLocalSlot). The first statement that is
    // lowered after its binding stands for it: from here on every exit of the
    // scope that owns the parameter's cell asks about the cell
    // (Disposal::cellExitsPending).
    if (auto ahead = cellAheadVars_.find(currentFn_);
        ahead != cellAheadVars_.end() && !disposeStack_.empty())
        for (const auto& [sym, slot] : paramSlots_) {
            if (!ahead->second.count(sym) || cellVars_.count(slot) ||
                localBirths_.count(slot))
                continue;
            LocalBirth born;
            born.parameter = true;
            localBirths_[slot] = std::move(born);
            const std::size_t depth = capturedParamDeclScopeDepthHere();
            Disposal pending{nullptr, nullptr};
            pending.cellExitsPending = slot;
            disposeStack_[depth >= 1 && depth <= disposeStack_.size()
                              ? depth - 1
                              : 0]
                .push_back(pending);
        }
    auto keep = [&](const CapturedCell& cell) {
        cellsMadeAhead_[cell.holder] = cell;
    };
    // The test that a second capture runs (boxLocalSlot): holder null, then
    // make the cell from the slot. A holder with no slot behind it has its cell
    // already: a variable of an enclosing body that came in through the
    // environment, a `for` variable.
    std::unordered_set<llvm::AllocaInst*> ensured;
    auto ensure = [&](llvm::AllocaInst* holder) {
        if (cellsMadeAhead_.count(holder) || !ensured.insert(holder).second)
            return;
        auto own = cellVarSyncSlot_.find(holder);
        if (own == cellVarSyncSlot_.end() || !own->second) return;
        llvm::AllocaInst* same = holder;
        (void)boxLocalSlot(holder, same);
    };
    for (const auto& [lam, captured] : capturesNamedBeside(ctx_, s)) {
        // Neither call adds a key to the map it is called from.
        for (const auto& [sym, slot] : paramSlots_) {
            if (!captured.count(sym)) continue;
            if (cellVars_.count(slot))
                ensure(slot);
            else
                keep(captureParam(sym));
        }
        for (const auto& [decl, slot] : locals_)
            for (const sema::Symbol* sym : captured) {
                auto* local = dynamic_cast<const sema::LocalSymbol*>(sym);
                if (!local || local->decl != decl) continue;
                if (cellVars_.count(slot))
                    ensure(slot);
                else
                    keep(captureLocal(decl, local, *lam));
                break;
            }
    }
}


// §27.5 / #672: collect EVERY LambdaExpr in the body (full descent into nested
// lambda bodies). Each distinct node is one closure env.
void collectAllLambdas(
        const std::vector<std::unique_ptr<ast::Stmt>>& body,
        std::vector<const ast::LambdaExpr*>& out, const ast::Expr* exprBody) {
    LambdaCollector lc{out, /*descend=*/true};
    for (auto& s : body) lc.stmt(s.get());
    lc.expr(exprBody);
}


// §27.5 / #754: does any closure in `fs.body` capture the for-loop variable?
bool Emitter::forVarCapturedInBody(const ast::ForStmt& fs) {
    std::vector<const ast::LambdaExpr*> lambdas;
    LambdaCollector lc{lambdas};
    for (auto& s : fs.body) lc.stmt(s.get());
    for (const ast::LambdaExpr* lam : lambdas) {
        std::unordered_set<const sema::Symbol*> caps;
        collectCapturedSyms(*lam, caps);
        for (const sema::Symbol* s : caps) {
            if (auto* loc = dynamic_cast<const sema::LocalSymbol*>(s)) {
                if (loc->decl == &fs) return true;
            }
        }
    }
    return false;
}


// fix #5208 (§27.6 / §5.1, v0.313): classify one slot of a method-reference
// formation. §27.6: formation "may bridge representation-changing conversions
// by synthesizing an adapter at the reference site". A pair that lowers to the
// same LLVM type (identity, reference upcasts, char<->int, ...) is
// representation-preserving and needs none (§5.1 "Reference conversions").
Emitter::MrSlotAdapt Emitter::classifyMethodRefSlot(const sema::TypeRef* from,
                                                    const sema::TypeRef* to) {
    using K = sema::TypeRef::Kind;
    using P = sema::PrimitiveType;
    if (!from || !to) return MrSlotAdapt::None;
    if (isBareTypeParamRef(from) || isBareTypeParamRef(to))
        return MrSlotAdapt::None;
    llvm::Type* fl = lowerTypeRef(from);
    llvm::Type* tl = lowerTypeRef(to);
    if (!fl || !tl || fl == tl || fl->isVoidTy() || tl->isVoidTy())
        return MrSlotAdapt::None;
    auto valuePrim = [](const sema::TypeRef* t) {
        return t->kind == K::Primitive && t->primitive != P::String &&
               t->primitive != P::Object;
    };
    auto concrete = [](const sema::TypeRef* t) {
        return t->kind == K::Primitive ||
               (t->kind == K::Named && t->declaration);
    };
    auto valueNamed = [](const sema::TypeRef* t) {
        return t->kind == K::Named && t->declaration &&
               (t->declaration->kind == ast::TypeDeclKind::Record ||
                t->declaration->kind == ast::TypeDeclKind::Enum);
    };
    if (valuePrim(from) && valuePrim(to)) {
        if (!from->nullable && !to->nullable) return MrSlotAdapt::Numeric;
        if (!from->nullable && to->nullable) return MrSlotAdapt::Wrap;
        if (from->nullable && to->nullable) return MrSlotAdapt::Lift;
        return MrSlotAdapt::Unsupported;
    }
    if (isObjectOrInterfaceTarget(to) && (valuePrim(from) || valueNamed(from)))
        return MrSlotAdapt::Box;
    if (valueNamed(from) && !from->nullable && valueNamed(to) && to->nullable &&
        from->declaration == to->declaration)
        return MrSlotAdapt::Wrap;
    // fix #10719 (§5.1 / §27.6, v0.361): a stdlib VALUE BUILTIN is spelled two
    // ways — the DECLARATION-LESS Named an annotation resolves to (#1463) and
    // the Named carrying the built-in's synthetic `builtinClassSym` symbol a
    // built-in member read forms (#10712 — `DateTime.Parse` forms
    // `(string) -> DateTime`) — and BOTH name ONE type, so §5.1's
    // nullable-conversion row ("for any type `T`, `T` implicitly converts to
    // `T?`") lifts that one type: the callee's bare value becomes the
    // target's tagged `{i8 hasValue; T}` carrier — a WRAP.
    //
    // The `valueNamed` arm above cannot see that pair: a built-in value head's
    // synthetic symbol carries kind=Class (not Record/Enum — see
    // `builtinClassSym`), and the two spellings have no common declaration
    // pointer to compare. Classified as `None` (no adapter), the thunk would
    // return the callee's BARE value against the target's carrier type — the
    // value read back as a wrong representation.
    //
    // The gate is the carrier itself (`isNullableValueTy`): the target must
    // lower to the tagged `{i8 hasValue; T}` struct, and a value builtin whose
    // nullable form is a plain REFERENCE (no carrier) lowers to the same
    // pointer as its bare form — so the `fl == tl` early return above already
    // left it alone, and nothing here bridges it.
    if (!from->nullable && to->nullable && isNullableValueTy(to)) {
        const std::string_view fh = sema::stdlibValueBuiltinHeadName(from);
        if (!fh.empty() && fh == sema::stdlibValueBuiltinHeadName(to))
            return MrSlotAdapt::Wrap;
    }
    if (concrete(from) && concrete(to)) return MrSlotAdapt::Unsupported;
    return MrSlotAdapt::None;
}

llvm::Value* Emitter::applyMethodRefSlotAdapt(MrSlotAdapt k, llvm::Value* v,
                                              const sema::TypeRef* from,
                                              const sema::TypeRef* to) {
    using K = sema::TypeRef::Kind;
    const bool uns = from->kind == K::Primitive && isUnsignedPrim(from->primitive);
    llvm::Type* tl = lowerTypeRef(to);
    switch (k) {
        case MrSlotAdapt::None:
        case MrSlotAdapt::Unsupported:
            return v;
        case MrSlotAdapt::Numeric:
            return coerceNumericToType(v, tl, uns);
        case MrSlotAdapt::Wrap: {
            llvm::Value* payload = v;
            if (from->kind == K::Primitive) {
                auto* st = llvm::dyn_cast<llvm::StructType>(tl);
                if (st && st->getNumElements() == 2)
                    payload = coerceNumericToType(v, st->getElementType(1), uns);
            }
            return coerceReturnToNullableValue(payload, to, uns);
        }
        case MrSlotAdapt::Lift: {
            auto* st = llvm::dyn_cast<llvm::StructType>(tl);
            if (!st || st->getNumElements() != 2) return v;
            llvm::Value* has = builder_.CreateExtractValue(v, 0);
            llvm::Value* pay = builder_.CreateExtractValue(v, 1);
            pay = coerceNumericToType(pay, st->getElementType(1), uns);
            llvm::Value* r = llvm::Constant::getNullValue(tl);
            r = builder_.CreateInsertValue(r, has, 0);
            return builder_.CreateInsertValue(r, pay, 1);
        }
        case MrSlotAdapt::Box:
            return boxValue(v, from);
    }
    return v;
}

// fix #8121 (§27.6 / §26.4, v0.355): the free-type-variable binding a
// reference over a member of a GENERIC EXTENSION BLOCK recorded at its
// formation, or null when the member is not such a member (or declares type
// parameters of its own, which keep their own path). §27.6: "A reference over
// a member of a generic extension block binds the block's parameters by its
// qualifier ...; the qualifier's arguments instantiate the block member the
// same way (§26.4)". Sema records the binding on the reference's
// MemberAccessExpr exactly as on a call's callee (`setExprExtBinding`, #714).
static const std::vector<std::pair<std::string, sema::TypeRef*>>*
genericExtBlockBinding(const sema::SemaContext& ctx,
                       const sema::MethodSymbol* ms, const ast::Expr* refExpr) {
    if (!ms || ms->parent || !ms->extensionDecl || !refExpr ||
        !ms->genericParams.empty())
        return nullptr;
    const auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(refExpr);
    if (!ma || !ma->typeArgs.empty()) return nullptr;
    const auto* bnd = ctx.exprExtBinding(*ma);
    if (!bnd || bnd->empty()) return nullptr;
    for (const auto& [nm, ty] : *bnd)
        if (nm.empty() || !ty) return nullptr;
    return bnd;
}

// fix-forward #8121 (§28.9, v0.355): the +1 a closure call's CALLER releases
// on its result, classified by the result's type. §28.9's runtime-managed
// tier — `string` ("pervasive") and "Function-typed values" — is what a
// closure call hands back at +1 (#429 / #2688), and `string?` is in it too
// (#2196: isPlusOneStringProducer's closure-call arm admits "nullable OR
// non-nullable"). A class, interface, record or collection result is not in
// the tier ("no reference counts ... for user-defined classes") and is a
// borrow the caller never releases, so it is `None` by construction. One
// predicate serves both the DECLARED return type (did the body's own
// `return` mint?) and the SUBSTITUTED one (must the thunk mint?).
enum class ClosureResultMint { None, String, Closure };
static ClosureResultMint closureResultMint(const sema::TypeRef* t) {
    if (!t) return ClosureResultMint::None;
    if (t->kind == sema::TypeRef::Kind::Primitive &&
        t->primitive == sema::PrimitiveType::String)
        return ClosureResultMint::String;
    if (t->kind == sema::TypeRef::Kind::Function)
        return ClosureResultMint::Closure;
    return ClosureResultMint::None;
}

llvm::Value* Emitter::makeGenericMethodThunk(sema::MethodSymbol* ms,
                                             llvm::Value* receiverVal,
                                             const ast::Expr* refExpr) {
                                                 LegacyOwnership legacyStr(*this, RcKind::String);  // #9543 P0.4
    // per §27.6 (v0.338; #5814). Sema admitted this reference only with its
    // full type-argument list on the member name (applyMethodRefTypeArgs).
    const std::vector<std::unique_ptr<ast::Type>>* typeArgs = nullptr;
    if (auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(refExpr))
        typeArgs = &ma->typeArgs;
    const sema::TypeRef* fnTy = refExpr ? ctx_.exprType(*refExpr) : nullptr;
    // fix #8121 (§27.6 / §26.4, v0.355): a reference over a member of a
    // GENERIC EXTENSION BLOCK (`b.Head` / `Array<long>.Head` over `extension
    // Array<T>`'s `Head(): T`). The block member's compiled function is the
    // erased template, lowered with the i32 placeholder for `T` (§14.1), so a
    // thunk over it advertised and returned a 32-bit `T`: measured, `() ->
    // long` over `[5000000000L]` answered 705032704, `() -> double` answered 0,
    // and a heap-string / class `T` was a truncated pointer (ASan SEGV). The
    // reference instantiates the member "the same way" a call does (§27.6), so
    // the thunk inlines the body under the block's binding, exactly the path
    // the call `b.Head()` takes (lowerCall's #714 / #4293 substitution).
    const auto* extBnd = genericExtBlockBinding(ctx_, ms, refExpr);
    const bool extBlock = extBnd != nullptr;
    // The UNBOUND (type-qualified) spelling captures no receiver: the
    // receiver is the formed function's FIRST parameter (§27.6). The caller
    // (CG60) lowers no value for a type-name qualifier.
    const bool extUnbound = extBlock && !receiverVal;
    auto unsupported = [&](const char* why) -> llvm::Value* {
        ctx_.diagnostics().report(
            Severity::Error, refExpr ? refExpr->span.begin : SourceLocation{},
            std::string("the reference to the generic method `") +
                std::string(ms->name) + "` cannot be formed: " + why +
                " (\xC2\xA7""27.6, v0.338; #5814 \xE2\x80\x94 write a lambda "
                "that calls the method)");
        return nullptr;
    };
    if (!extBlock &&
        (!typeArgs || typeArgs->size() != ms->genericParams.size() || !fnTy ||
         fnTy->kind != sema::TypeRef::Kind::Function))
        return unsupported("it names no type-argument list");
    if (!extBlock && (isExtensionMethod(ms) || ms->extensionDecl))
        return unsupported("a generic extension member reference has no "
                           "generic thunk yet");
    if (ms->parent && !ms->parent->genericParams.empty())
        return unsupported("a member of a generic type has no generic thunk "
                           "yet");
    if (ifaceMethodIndex_.count(ms) || vtableSlot_.count(ms))
        return unsupported("a virtual or interface generic method has no "
                           "generic thunk yet");
    CallableInfo ci;
    if (!callableInfo(ms, ci) ||
        (ci.bodyKind != ast::MethodBodyKind::Expression &&
         ci.bodyKind != ast::MethodBodyKind::Block))
        return unsupported("its body is not available to specialize");
    if (!extBlock && ms->genericParams.size() != typeArgs->size())
        return unsupported("its declaration is not available to specialize");

    // The substitution the reference names, resolved in the caller's scope.
    std::unordered_map<std::string_view, llvm::Type*> newSubst;
    std::unordered_map<std::string_view, const sema::TypeRef*> newSema;
    std::vector<std::string> idKeys;
    if (extBlock) {
        // fix #8121: the block's binding (§26.4), as lowerCall installs it for
        // the call `b.Head()` (#714).
        for (const auto& [nm, ty] : *extBnd) {
            const sema::TypeRef* inCaller =
                types_->substitute(ty, subst_.semaTypes());
            newSubst[nm] = lowerTypeRef(ty);
            newSema[nm] = inCaller;
            idKeys.push_back(nm + "=" + type_identity::typeRefIdentityKey(inCaller));
        }
        // ... plus the receiver CLASS's own free variables, which the body
        // reads through `this` (lowerCall's #4293 composition): names the
        // block binding already set keep the block's value.
        const sema::TypeRef* recvTy = nullptr;
        if (const auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(refExpr)) {
            if (!extUnbound && ma->target)
                recvTy = ctx_.exprType(*ma->target);
        }
        if (extUnbound && ms->extensionDecl->targetType)
            if (const sema::TypeRef* tt =
                    ctx_.resolvedType(*ms->extensionDecl->targetType))
                recvTy = types_->substitute(tt, newSema);
        if (recvTy && recvTy->kind == sema::TypeRef::Kind::Named &&
            recvTy->declaration && !recvTy->genericArgs.empty()) {
            const std::vector<std::string_view> clsParams =
                sema::genericParamNames(recvTy->declaration);
            if (clsParams.size() == recvTy->genericArgs.size())
                for (std::size_t gi = 0; gi < clsParams.size(); ++gi) {
                    const std::string_view pn = clsParams[gi];
                    const sema::TypeRef* arg = recvTy->genericArgs[gi];
                    if (pn.empty() || !arg || newSubst.count(pn)) continue;
                    newSubst[pn] = lowerTypeRef(arg);
                    newSema[pn] = types_->substitute(arg, subst_.semaTypes());
                }
        }
        // The bound and the unbound spelling form different signatures.
        idKeys.push_back(extUnbound ? "#unbound" : "#bound");
    } else {
        for (std::size_t i = 0; i < typeArgs->size(); ++i) {
            sema::TypeRef* arg = (*typeArgs)[i]
                                     ? ctx_.resolvedType(*(*typeArgs)[i])
                                     : nullptr;
            if (!arg) return unsupported("a type argument did not resolve");
            const sema::TypeRef* inCaller =
                types_->substitute(arg, subst_.semaTypes());
            const std::string_view gpName = ms->genericParams[i]->name;
            newSubst[gpName] = lowerTypeRef(arg);
            newSema[gpName] = inCaller;
            idKeys.push_back(type_identity::typeRefIdentityKey(inCaller));
        }
    }

    const bool instMethod = !symbol_queries::isStaticMethod(ms) && !extUnbound;
    // per §27.6 (v0.338): the instance is captured by reference for a class
    // receiver and BY COPY for a value-shaped one. A record receiver's env
    // holds the struct bytes (as makeMethodThunk's #5237 path); an enum,
    // choice or other value-shaped receiver has no generic thunk yet.
    //
    // fix #8121: an extension block's receiver is the extension's target (its
    // `this`, §26.1). A class, interface or built-in collection receiver is a
    // pointer; a RECORD receiver is passed to the body as a pointer to a
    // spilled copy (§26.1 / #433), so the env holds its struct bytes.
    const sema::TypeSymbol* recordDecl = nullptr;
    llvm::Type* recordSt = nullptr;
    if (extBlock) {
        const sema::TypeRef* tt =
            ms->extensionDecl->targetType
                ? ctx_.resolvedType(*ms->extensionDecl->targetType)
                : nullptr;
        const sema::TypeRef* recvSema = tt ? types_->substitute(tt, newSema)
                                           : nullptr;
        if (recvSema && recvSema->kind == sema::TypeRef::Kind::Named &&
            recvSema->declaration &&
            recvSema->declaration->kind == ast::TypeDeclKind::Record)
            recordDecl = recvSema->declaration;
        llvm::Type* recvLl = recvSema ? lowerTypeRef(recvSema) : nullptr;
        if (!recvLl || (!recordDecl && !recvLl->isPointerTy()))
            return unsupported("a value-shaped receiver other than a record has "
                               "no generic thunk yet");
        // The INSTANTIATED record's layout (a generic record's fields are
        // laid out at the block's binding), not the declaration's template.
        if (recordDecl) recordSt = recvLl;
    } else if (instMethod && ms->parent &&
               ms->parent->kind == ast::TypeDeclKind::Record) {
        recordDecl = ms->parent;
        recordSt = recordStruct(ms->parent);
    }
    const bool recordRecv = instMethod && recordDecl != nullptr;
    if (!extBlock && instMethod && ms->parent &&
        ms->parent->kind != ast::TypeDeclKind::Class &&
        ms->parent->kind != ast::TypeDeclKind::Record)
        return unsupported("a value-shaped receiver other than a record has "
                           "no generic thunk yet");
    if (recordRecv && receiverVal && receiverVal->getType()->isPointerTy())
        receiverVal = builder_.CreateLoad(recordSt, receiverVal);
    // The formed function type's slots, lowered in the caller's scope. An
    // extension block member's slots are its OWN declared parameters (and, in
    // the unbound spelling, the receiver first) under the block's binding:
    // the reference's recorded type may be another overload's (the §27.6
    // selection picked `ms`).
    struct Slot {
        std::string_view modifier;
        const sema::TypeRef* type = nullptr;
    };
    std::vector<Slot> slots;
    const sema::TypeRef* retSema = nullptr;
    if (extBlock) {
        if (extUnbound) {
            const sema::TypeRef* tt =
                ctx_.resolvedType(*ms->extensionDecl->targetType);
            slots.push_back({{}, types_->substitute(tt, newSema)});
        }
        for (auto* psym : ms->params) {
            auto* par = dynamic_cast<sema::ParameterSymbol*>(psym);
            if (!par) continue;
            const sema::TypeRef* pt =
                par->declType ? ctx_.resolvedType(*par->declType) : nullptr;
            if (!pt) pt = par->resolvedDeclType;
            if (!pt) return unsupported("a parameter type did not resolve");
            slots.push_back({par->modifier, types_->substitute(pt, newSema)});
        }
        if (const sema::TypeRef* rt = sema::methodReturnResolvedType(*ms, ctx_))
            retSema = types_->substitute(rt, newSema);
    } else {
        for (const auto& fp : fnTy->funcParams)
            slots.push_back({fp.modifier, fp.type});
        retSema = fnTy->funcReturn;
    }
    std::vector<llvm::Type*> thunkParamTys{ptrTy()};  // env
    for (const Slot& sl : slots) {
        if (!sl.modifier.empty()) thunkParamTys.push_back(ptrTy());
        else thunkParamTys.push_back(lowerTypeRef(sl.type));
    }
    llvm::Type* retTy = (!retSema ||
                         retSema->kind == sema::TypeRef::Kind::Unit)
                            ? llvm::Type::getVoidTy(llvm_)
                            : lowerTypeRef(retSema);
    // A formation that converts representation at the target has no adapter on
    // this path (#5208's adapters are keyed on the callee's own ABI).
    if (const auto* mf = ctx_.methodRefFormation(*refExpr)) {
        const sema::TypeRef* tgt = mf->target;
        if (tgt && tgt->kind == sema::TypeRef::Kind::Function &&
            tgt->funcParams.size() == slots.size()) {
            for (std::size_t i = 0; i < slots.size(); ++i)
                if (slots[i].modifier.empty() &&
                    lowerTypeRef(tgt->funcParams[i].type) !=
                        thunkParamTys[i + 1])
                    return unsupported("the target function type changes a "
                                       "parameter's representation");
            if (tgt->funcReturn && retTy->isVoidTy() == false &&
                lowerTypeRef(tgt->funcReturn) != retTy)
                return unsupported("the target function type changes the "
                                   "return representation");
        }
    }
    const FnValKind kind = closureKindForMethod(ms, extUnbound);

    auto cit = genericMethodThunks_.find({ms, idKeys});
    if (cit != genericMethodThunks_.end())
        return buildMethodClosureCell(cit->second, instMethod, receiverVal,
                                      kind);

    auto* thunkFnTy = llvm::FunctionType::get(retTy, thunkParamTys, false);
    auto* thunk = llvm::Function::Create(
        thunkFnTy, llvm::Function::InternalLinkage,
        "gthunk$" + std::to_string(synthSeq_.genericThunk++), module_.get());

    llvm::Function* savedFn = currentFn_;
    llvm::Value* savedThis = currentThis_;
    llvm::BasicBlock* savedBB = builder_.GetInsertBlock();
    auto savedLocals = locals_;
    auto savedParams = paramSlots_;
    auto savedRefParams = refParams_;
    auto savedDisposeStack = disposeStack_;
    PendingLambdaCellsScope pendingLambdaCells(*this);  // fix #8827 (§27.5 / §28.3, v0.359)
    auto savedLoopStack = loopStack_;
    auto savedFinallyStack = finallyStack_;
    auto savedFinallyBodies = finallyBodyStack_;
    llvm::BasicBlock* savedUnwind = unwindTarget_;
    llvm::BasicBlock* savedProp = propagateBB_;
    llvm::Value* savedCaught = currentCaughtExc_;
    std::size_t savedUnwindDepth = unwindScopeDepth_;
    bool savedDiverged = diverged_;
    auto savedSubst = subst_.llvmTypes();
    auto savedSema = subst_.semaTypes();

    currentFn_ = thunk;
    currentThis_ = nullptr;
    locals_.clear(); paramSlots_.clear(); refParams_.clear();
    disposeStack_.clear(); loopStack_.clear(); finallyStack_.clear();
    finallyBodyStack_.clear();
    unwindTarget_ = nullptr; propagateBB_ = nullptr;
    currentCaughtExc_ = nullptr; unwindScopeDepth_ = 0; diverged_ = false;
    builder_.SetInsertPoint(llvm::BasicBlock::Create(llvm_, "entry", thunk));

    auto argIt = thunk->args().begin();
    llvm::Value* envPtrArg = &*argIt++;
    std::vector<llvm::Value*> callArgs;
    if (recordRecv) {
        llvm::Type* st = recordSt;
        llvm::AllocaInst* tmp = entryAlloca(st);
        builder_.CreateStore(builder_.CreateLoad(st, envPtrArg), tmp);
        callArgs.push_back(tmp);
    } else if (instMethod) {
        callArgs.push_back(builder_.CreateLoad(ptrTy(), envPtrArg));
    } else if (extUnbound && argIt != thunk->args().end()) {
        // fix #8121: the unbound spelling's receiver is the thunk's first
        // user parameter; a record receiver reaches the body as a pointer to
        // a spilled copy (§26.1 / #433), as makeMethodThunk's #1306 path does.
        llvm::Value* recvArg = &*argIt++;
        if (recordDecl && !recvArg->getType()->isPointerTy()) {
            llvm::AllocaInst* tmp = entryAlloca(recvArg->getType());
            builder_.CreateStore(recvArg, tmp);
            callArgs.push_back(tmp);
        } else {
            callArgs.push_back(recvArg);
        }
    }
    for (; argIt != thunk->args().end(); ++argIt) callArgs.push_back(&*argIt);

    // The body lowers under the reference's substitution only.
    subst_.unscopedWrite().llvmTypes = std::move(newSubst);
    subst_.unscopedWrite().semaTypes = std::move(newSema);
    bool emitted = false;
    llvm::Value* result = emitInlineGenericMethod(ms, callArgs, &emitted);
    // fix #8121 (§27.6 / §28.9, v0.355): a closure CALL returns +1 for a
    // RUNTIME-MANAGED result (`closureResultMint`: a `string` of either
    // nullability, or a function-typed value) — the contract a lambda body
    // keeps (LlvmBackend_Exprs2.cpp, #429/#2688) and that the non-generic
    // method thunk inherits from the callee's own #429 / #2196 return mint.
    // The inlined generic member does not mint: an EXPRESSION body yields
    // its raw value, and a BLOCK body's `return` keys its mint on the
    // declared return type node, which for `T` (or `T?`) does not resolve to
    // `string`. So the thunk mints here, under the reference's SUBSTITUTED
    // result type, with the lambda body's transfer exclusions; a block body
    // whose declared return is itself a minted kind already minted in its
    // own `return`. The declared and the substituted type are classified by
    // the SAME predicate, so the two cannot drift apart.
    //
    // fix-forward #8121 (review r39-rev-8121b, D1): the string arm was
    // gated `!retSema->nullable`, so `Head(): T` at `Array<string?>` and
    // `HeadN(): T?` at `Array<string>` handed the caller a +0 the caller
    // released (isPlusOneStringProducer's closure-call arm admits a
    // nullable string result, #2196): measured, a heap-use-after-free under
    // ASan and "refcount over-release (string)" natively, in both spellings.
    // A class, interface or collection result is not in this tier at all
    // (§28.9: "no reference counts" for classes — the caller borrows it, as
    // from the direct call), so `T` at `OwningArray<Item>`, `T?` over a
    // class and `T` at `Array<Array<long>>` mint nothing here, by
    // construction of the predicate rather than by a list of exclusions.
    if (extBlock && result && retSema && result->getType()->isPointerTy() &&
        emitted && !diverged_) {
        CallableInfo rci;
        const bool haveCi = callableInfo(ms, rci);
        const ast::Expr* body =
            haveCi && rci.bodyKind == ast::MethodBodyKind::Expression
                ? rci.exprBody : nullptr;
        bool declMints = false;
        if (haveCi && rci.bodyKind == ast::MethodBodyKind::Block &&
            rci.returnType)
            declMints = closureResultMint(ctx_.resolvedType(*rci.returnType)) !=
                        ClosureResultMint::None;
        const ClosureResultMint mint =
            haveCi && !declMints ? closureResultMint(retSema)
                                 : ClosureResultMint::None;
        // fix #9874 (§22.2 / §28.9, v0.360): an EXPRESSION body whose
        // DECLARED result is `string` / `string?` (not a bare type parameter)
        // is now minted inside emitInlineGenericMethod, as the arrow's
        // `return` operand — under the same producer / owned-local
        // exclusions as this arm — so a second mint here would leak the
        // copy (measured: `var f: (string) -> string := a.Echo;` over
        // `extension Array<T>` / `Echo(s: string): string => s` leaked once
        // per call). Only the bare-`T` result is left for this arm.
        const sema::TypeRef* bodyDeclRet =
            body && rci.returnType ? ctx_.resolvedType(*rci.returnType)
                                   : nullptr;
        const bool inlineMintedString =
            bodyDeclRet &&
            bodyDeclRet->kind == sema::TypeRef::Kind::Primitive &&
            bodyDeclRet->primitive == sema::PrimitiveType::String &&
            !methodReturnsBareTypeParam(ctx_, ms);
        // fix #10459 (§28.3 *Bare-type-parameter returns*
        // clauses 1-3, v0.361): a member whose DECLARED result is a bare type
        // parameter now takes its clause-1 copy in the CALLEE (the inlined
        // arrow face and the specialized body's ReturnStmt arm), read through
        // the ONE predicate `bareTypeParamResultIsCopiedString` under the
        // substitution this thunk installed above — so a mint here as well
        // would leak the copy.
        //
        // fix #10775 (§28.3 *Bare-type-parameter returns* row 5 / clause 1 /
        // §28.9, v0.362): the CLOSURE twin of that guard. The callee now also
        // takes its clause-1 copy at a FUNCTION-TYPE substitution (the closure
        // twin of #10494's string copy), so the same question decides
        // whether the thunk must NOT mint again: the callee minted it, and a
        // second mint would leak the copy. The predicate is the SAME one the
        // callee's return sites read (`mintedBareTypeParamResult`), under the
        // substitution this thunk installed above.
        const sema::TypeRef* bareTDecl = sema::methodReturnResolvedType(*ms, ctx_);
        const sema::TypeRef* mintedBareT = mintedBareTypeParamResult(bareTDecl);
        const bool calleeMintedBareT =
            bareTypeParamResultIsCopiedString(ms, bareTDecl) ||
            (mintedBareT && mintedBareT->kind == sema::TypeRef::Kind::Function &&
             !methodReturnsBareTypeParam(ctx_, ms));
        if (mint == ClosureResultMint::String && !inlineMintedString &&
            !calleeMintedBareT &&
            !(body && (isPlusOneStringProducer(body) ||
                       returnedStringLocalOwnsPlusOne(body))))
            refs_->emitStringRetain(result);
        // fix-forward #10775 (§28.3 *Bare-type-parameter returns* row 5 /
        // clause 1 / §28.9, v0.363): the CLOSURE arm reads the same
        // `calleeMintedBareT` guard the string arm reads. At a FUNCTION-type
        // substitution the callee already took its clause-1 copy at its
        // return site, so a second mint here left every call through the
        // function value one reference over (a 64 B closure leak per object).
        else if (mint == ClosureResultMint::Closure && !calleeMintedBareT)
            refs_->emitClosureRetain(result);
    }
    // fix #9721 (§27.6 / §14.1 / §28.9, v0.360) minted HERE the copy a
    // reference to a method that DECLARES a bare type-parameter result
    // (`Id<T>(p: T): T`, `Id<T>(p: T?): T?`) takes at a `string` binding,
    // because the inlined body did not mint it (the DIRECT call minted at its
    // own call site, #5301) and the function value's caller releases the
    // result as a +1 (isPlusOneStringProducer's closure-call arm, #2196).
    // MEASURED then: `var f: (string?) -> string? := Program.Id<string>;
    // f(s)` aborted "refcount over-release (string)".
    //
    // fix #10459 (§28.3 *Bare-type-parameter returns* clauses
    // 1-3, v0.361): the callee mints that copy itself now — the inlined
    // arrow face (`emitInlineGenericMethod`) and the specialized body's
    // ReturnStmt arm, both under the substitution this thunk installed
    // above — so the thunk hands back the callee's +1 unchanged, exactly as
    // the non-generic thunk hands back its callee's (#2196). A mint here as
    // well would leak one string per call through the function value.
    subst_.unscopedWrite().llvmTypes = std::move(savedSubst);
    subst_.unscopedWrite().semaTypes = std::move(savedSema);

    if (retTy->isVoidTy()) {
        builder_.CreateRetVoid();
    } else if (result && result->getType() == retTy) {
        builder_.CreateRet(result);
    } else {
        builder_.CreateUnreachable();
        emitted = false;
    }

    currentFn_ = savedFn;
    currentThis_ = savedThis;
    locals_ = std::move(savedLocals); paramSlots_ = std::move(savedParams);
    refParams_ = std::move(savedRefParams);
    disposeStack_ = std::move(savedDisposeStack);
    pendingLambdaCells.restore();  // fix #8827
    loopStack_ = std::move(savedLoopStack);
    finallyStack_ = std::move(savedFinallyStack);
    finallyBodyStack_ = std::move(savedFinallyBodies);
    unwindTarget_ = savedUnwind; propagateBB_ = savedProp;
    currentCaughtExc_ = savedCaught; unwindScopeDepth_ = savedUnwindDepth;
    diverged_ = savedDiverged;
    if (savedBB) builder_.SetInsertPoint(savedBB);

    if (!emitted && !retTy->isVoidTy())
        return unsupported("its body did not lower at the named arguments");
    genericMethodThunks_[{ms, idKeys}] = thunk;
    return buildMethodClosureCell(thunk, instMethod, receiverVal, kind);
}

// fix #9505 (§27.6 / §14.1, v0.360): the §27.6 method reference over a
// receiver whose type is a GENERIC INSTANTIATION.
//
// THE DEFECT (MEASURED on r30-c1 @ 59e15c44f, the issue's own repro).
// `record Box<T>(V: T, K: int)` with `Key(): int`; the reference `o.Key` over
// a `Box<string>` receiver, formed in a callee that takes the receiver BY
// VALUE and returns the reference. The capture's env block held the
// INSTANTIATION's value (`%"record.Box$spec0"` = {ptr, i32} — the `string`
// field is a pointer-sized slot, so `K`'s offset differs from the erased
// template's), but the thunk LOADED it with the ERASED template's layout
// (`%record.Box` = {i32, i32}) and CALLED the ERASED template body
// (`bz$M.Box$Key`, whose `this.K` GEPs the erased layout too). `K` was read at
// offset 4 — the HIGH half of the string pointer: 0 for a literal (a static
// address) and garbage for a heap string. The `Box<int>` twin was right only
// because the erased `{i32, i32}` and the instantiated layout COINCIDE there.
//
// THE RULE. §14.1 (v0.360): a generic type's members are formed at the type
// arguments the use site names. The DIRECT call already does that — the call
// site's `parentIsGeneric` arm monomorphizes the body under the receiver's
// instantiation (LlvmBackend_Calls2.cpp's emitMethodCall) — and §27.6
// (v0.360) forms a reference "the same way" a call does. So the thunk must
// carry the instantiation's LAYOUT and call the instantiation's BODY.
//
// WHAT THIS BUILDS. The same shape as `makeGenericMethodThunk` (the #5814
// generic-method thunk): the substitution is the RECEIVER's own type
// arguments (§14.1), the thunk's slots are the MEMBER's own parameters and
// return type resolved through that substitution, and the body is emitted
// under it by `emitInlineGenericMethod` — the very path the direct call takes.
//
// THE CACHE. One thunk per (member, instantiation), in `genericMethodThunks_`
// — the same map the generic-method thunk uses, keyed the same way (the
// method symbol plus the identity keys of the substitution) and disjoint from
// it by construction: a member with its OWN type parameters takes the
// generic-method path, a member of a generic TYPE takes this one. §27.7.1
// wants a STABLE fn pointer for a named reference (`event += OnTick` /
// `event -= OnTick` match by value), and two instantiations of one member are
// two different bodies, so the instantiation is part of the key.
llvm::Value* Emitter::makeGenericReceiverMRefThunk(
        sema::MethodSymbol* ms, llvm::Value* receiverVal,
        const sema::TypeRef* recvStaticTy) {
    // fix #3524 (§27.6 / §14.1, v0.376): inside a generic body the receiver's
    // type names the body's own type parameter (`SrcI<T>`). The cache key
    // below must name the instantiation, or every instantiation of the body
    // takes the thunk that the erased template made first.
    if (!subst_.semaTypes().empty())
        recvStaticTy = types_->substitute(recvStaticTy, subst_.semaTypes());
    // §14.1: the receiver's own type arguments bind the declaring type's
    // parameters. The guard installs them for the WHOLE construction below,
    // so the record's / choice's / class's layout (`recordStruct` /
    // `choiceStruct` / `classStruct`) and every type lowered here are the
    // INSTANTIATION's, not the erased template's.
    //
    // A record / choice receiver takes `recordBindings`; a class receiver
    // takes its kind-agnostic twin (`recordBindings` is gated on those two
    // kinds — a class receiver would get NO substitution and the erased class
    // layout, which is the same defect one kind over).
    TypeSubstitution::Scope recvSubst(
        subst_, ms->parent->kind == ast::TypeDeclKind::Class
                    ? receiverBindings(recvStaticTy)
                    : recordBindings(recvStaticTy));

    // The instantiation's identity — the cache key's second element.
    std::vector<std::string> idKeys;
    idKeys.push_back("recv:" + type_identity::typeRefIdentityKey(recvStaticTy));

    const FnValKind kind = closureKindForMethod(ms, /*extRef=*/false);

    auto cit = genericMethodThunks_.find({ms, idKeys});
    if (cit != genericMethodThunks_.end())
        return buildMethodClosureCell(cit->second, /*instMethod=*/true,
                                      receiverVal, kind);

    // The captured receiver: the receiver's VALUE, BY COPY (§27.6: "by copy
    // for value-shaped receivers — a record, an enum, a copyable choice, …").
    // A record / choice receiver's env holds the struct bytes — the
    // INSTANTIATION's bytes, so the layout is the specialized one. A class
    // receiver's env holds the object pointer (§27.6: "by reference for
    // class- or interface-typed receivers").
    const bool isRecord = ms->parent->kind == ast::TypeDeclKind::Record;
    const bool isChoice = ms->parent->kind == ast::TypeDeclKind::Choice;
    const bool valueRecv = isRecord || isChoice;
    llvm::StructType* recvSt = isRecord  ? recordStruct(ms->parent)
                             : isChoice ? choiceStruct(ms->parent)
                                        : nullptr;
    if (valueRecv && receiverVal && receiverVal->getType()->isPointerTy())
        receiverVal = builder_.CreateLoad(recvSt, receiverVal);

    // The thunk's slots: the MEMBER's own parameters and return type,
    // resolved through the receiver's substitution (§14.1). The member's own
    // ABI is the callee's — §27.6's formation-site adapter (#5208) is not
    // needed here, because the thunk IS the callee's own calling convention.
    struct Slot {
        std::string_view modifier;
        const sema::TypeRef* type = nullptr;
    };
    std::vector<Slot> slots;
    for (auto* psym : ms->params) {
        auto* par = dynamic_cast<const sema::ParameterSymbol*>(psym);
        if (!par) continue;
        const sema::TypeRef* pt =
            par->declType ? ctx_.resolvedType(*par->declType) : nullptr;
        if (!pt) pt = par->resolvedDeclType;
        if (!pt) return nullptr;
        slots.push_back({par->modifier, pt});
    }
    const sema::TypeRef* retSema = nullptr;
    if (const sema::TypeRef* rt = sema::methodReturnResolvedType(*ms, ctx_))
        retSema = rt;
    std::vector<llvm::Type*> thunkParamTys{ptrTy()};  // env
    for (const Slot& sl : slots)
        thunkParamTys.push_back(
            sl.modifier.empty() ? lowerTypeRef(sl.type) : ptrTy());
    llvm::Type* retTy = (!retSema ||
                         retSema->kind == sema::TypeRef::Kind::Unit)
                            ? llvm::Type::getVoidTy(llvm_)
                            : lowerTypeRef(retSema);

    auto* thunkFnTy = llvm::FunctionType::get(retTy, thunkParamTys, false);
    auto* thunk = llvm::Function::Create(
        thunkFnTy, llvm::Function::InternalLinkage,
        "grthunk$" + std::to_string(synthSeq_.genericThunk++), module_.get());

    // Save emitter state — the thunk is a separate function (the #2281 /
    // §31.2 discipline `makeMethodThunk` follows).
    llvm::Function* savedFn = currentFn_;
    llvm::Value* savedThis = currentThis_;
    llvm::BasicBlock* savedBB = builder_.GetInsertBlock();
    auto savedLocals = locals_;
    auto savedParams = paramSlots_;
    auto savedRefParams = refParams_;
    auto savedDisposeStack = disposeStack_;
    PendingLambdaCellsScope pendingLambdaCells(*this);  // fix #8827 (§27.5 / §28.3, v0.359)
    auto savedLoopStack = loopStack_;
    auto savedFinallyStack = finallyStack_;
    auto savedFinallyBodies = finallyBodyStack_;
    llvm::BasicBlock* savedUnwind = unwindTarget_;
    llvm::BasicBlock* savedProp = propagateBB_;
    llvm::Value* savedCaught = currentCaughtExc_;
    std::size_t savedUnwindDepth = unwindScopeDepth_;
    bool savedDiverged = diverged_;

    currentFn_ = thunk;
    currentThis_ = nullptr;
    locals_.clear(); paramSlots_.clear(); refParams_.clear();
    disposeStack_.clear(); loopStack_.clear(); finallyStack_.clear();
    finallyBodyStack_.clear();
    unwindTarget_ = nullptr; propagateBB_ = nullptr;
    currentCaughtExc_ = nullptr; unwindScopeDepth_ = 0; diverged_ = false;
    builder_.SetInsertPoint(llvm::BasicBlock::Create(llvm_, "entry", thunk));

    auto argIt = thunk->args().begin();
    llvm::Value* envPtrArg = &*argIt++;
    std::vector<llvm::Value*> callArgs;
    if (valueRecv) {
        // The env holds the receiver's VALUE: load it and hand the body a
        // pointer to a fresh spill (§26.1 / #433 — a record's `this` is a
        // pointer to a spilled copy; a choice's is the same shape, §35.2 /
        // #2047).
        llvm::AllocaInst* tmp = entryAlloca(recvSt);
        builder_.CreateStore(builder_.CreateLoad(recvSt, envPtrArg), tmp);
        callArgs.push_back(tmp);
    } else {
        // A class receiver's env holds the object pointer.
        callArgs.push_back(builder_.CreateLoad(ptrTy(), envPtrArg));
    }
    for (; argIt != thunk->args().end(); ++argIt) callArgs.push_back(&*argIt);

    // §14.1: the body is emitted under the receiver's instantiation — the
    // same path the DIRECT call takes (emitMethodCall's `parentIsGeneric`
    // arm), so the member's field offsets are the instantiation's.
    // A virtual member is called through the receiver's dynamic type (§12.1).
    bool emitted = false;
    llvm::Value* result = nullptr;
    if (vtableSlot_.count(ms)) {
        result = emitMethodCall(ms, callArgs, /*baseQualified=*/false);
        emitted = result != nullptr;
    } else {
        result = emitInlineGenericMethod(ms, callArgs, &emitted);
    }

    if (retTy->isVoidTy()) {
        builder_.CreateRetVoid();
    } else if (result && result->getType() == retTy) {
        builder_.CreateRet(result);
    } else {
        // The body did not lower to the member's declared result at this
        // instantiation: a located error beats a silent wrong answer (the
        // #5009 discipline).
        builder_.CreateUnreachable();
        emitted = false;
    }

    // Restore emitter state.
    currentFn_ = savedFn;
    currentThis_ = savedThis;
    locals_ = std::move(savedLocals); paramSlots_ = std::move(savedParams);
    refParams_ = std::move(savedRefParams);
    disposeStack_ = std::move(savedDisposeStack);
    pendingLambdaCells.restore();  // fix #8827
    loopStack_ = std::move(savedLoopStack);
    finallyStack_ = std::move(savedFinallyStack);        // #2281 / §31.2
    finallyBodyStack_ = std::move(savedFinallyBodies);   // #2281 / §29.7
    unwindTarget_ = savedUnwind; propagateBB_ = savedProp;
    currentCaughtExc_ = savedCaught; unwindScopeDepth_ = savedUnwindDepth;
    diverged_ = savedDiverged;
    if (savedBB) builder_.SetInsertPoint(savedBB);

    if (!emitted && !retTy->isVoidTy()) {
        ctx_.diagnostics().report(
            Severity::Error, SourceLocation{},
            "the reference to `" + std::string(ms->name) +
                "` over a generic receiver could not be formed at the "
                "receiver's instantiation, so calling it would read the "
                "wrong field (\xC2\xA7""27.6 / \xC2\xA7""14.1, v0.360; "
                "fix #9505)");
        return nullptr;
    }
    genericMethodThunks_[{ms, idKeys}] = thunk;
    return buildMethodClosureCell(thunk, /*instMethod=*/true, receiverVal,
                                  kind);
}


llvm::Value* Emitter::makeMethodThunk(sema::MethodSymbol* ms,
                             llvm::Value* receiverVal,
                             const sema::TypeRef* recvStaticTy,
                             const ast::Expr* refExpr) {
    // #4602 (§28.2, v0.338): a bound method reference retains its receiver
    // in the closure env past this frame.
    if (receiverVal) emitCdMarkEscaped(receiverVal);
    // fix #7025 (follow-up, §27.6 / §28.2, v0.340): an ordinary §27.6 method
    // reference CAPTURES its receiver ("the instance is captured at formation
    // — by reference for class- or interface-typed receivers"), so the
    // receiver's block must stay live across the receiver's logical disposal
    // — §28.2: an explicit `Dispose()` "does not reclaim its receiver: the
    // receiver's block stays live until the holder's release point". The
    // stamp is the same one the compiler-generated `Dispose` group records,
    // so the explicit-`Dispose()` call site treats every method group alike.
    if (refExpr)
        if (const auto* ma =
                dynamic_cast<const ast::MemberAccessExpr*>(refExpr))
            noteMethodGroupBorrow(ma->target.get());
    // fix #9505 (§27.6 / §14.1, v0.360): a §27.6 method reference over a
    // receiver whose type is a GENERIC INSTANTIATION forms the member at THAT
    // instantiation (§14.1) — never at the erased template.
    //
    // MEASURED on r30-c1 @ 59e15c44f (the issue's own repro): `record Box<T>(V:
    // T, K: int)` with `Key(): int`; a reference `o.Key` over a `Box<string>`
    // receiver, formed in a callee that takes the receiver BY VALUE and
    // returns the reference. The capture's env block held the INSTANTIATION's
    // value (`%"record.Box$spec0"` = {ptr, i32} — the `string` field is a
    // pointer-sized slot, so `K`'s offset differs from the erased template's),
    // but the THUNK loaded it with the ERASED template's layout (`%record.Box`
    // = {i32, i32}) and called the ERASED template body (`bz$M.Box$Key`,
    // whose `this.K` GEPs the erased layout too). So `K` was read at offset 4
    // — the HIGH half of the string pointer: 0 for a literal (a static
    // address) and garbage for a heap string. The `Box<int>` twin was right
    // only because the erased `{i32, i32}` and the instantiated layout
    // COINCIDE there.
    //
    // §14.1 (v0.360): a generic type's members are formed at the type
    // arguments the use site names. The DIRECT call already does that (the
    // call site's `parentIsGeneric` arm monomorphizes the body under the
    // receiver's instantiation, LlvmBackend_Calls2.cpp's emitMethodCall), and
    // §27.6 (v0.360) forms a reference "the same way" a call does — so the
    // thunk must carry the instantiation's LAYOUT and call the
    // instantiation's BODY, not the erased template's.
    //
    // The shape: an INSTANCE member of a generic RECORD / CHOICE / CLASS
    // whose receiver's static type names type arguments. A member of a
    // generic EXTENSION BLOCK is the #8121 path below; a member with its own
    // method-level type parameters is the #5814 path below; a virtual or
    // interface member dispatches dynamically and keeps its own body.
    if (!ms->builtinAdapter && recvStaticTy &&
        recvStaticTy->kind == sema::TypeRef::Kind::Named &&
        recvStaticTy->declaration && ms->parent &&
        recvStaticTy->declaration == ms->parent &&
        !recvStaticTy->genericArgs.empty() &&
        sema::genericParamCount(ms->parent) != 0 &&
        ms->genericParams.empty() && !isExtensionMethod(ms) &&
        !ms->extensionDecl &&
        ifaceMethodIndex_.find(ms) == ifaceMethodIndex_.end() &&
        vtableSlot_.find(ms) == vtableSlot_.end())
        return makeGenericReceiverMRefThunk(ms, receiverVal, recvStaticTy);
    // per §27.6 (v0.338; #5814): a reference over a generic method forms the
    // method at the type arguments it names, never the erased template.
    if (!ms->genericParams.empty() && refExpr)
        return makeGenericMethodThunk(ms, receiverVal, refExpr);
    // fix #8121 (§27.6 / §26.4, v0.355): a reference over a member of a
    // GENERIC EXTENSION BLOCK instantiates the member at the block's binding
    // too ("the qualifier's arguments instantiate the block member the same
    // way"), so it takes the same inline-under-substitution thunk. The
    // block's compiled member is the i32-placeholder template (§14.1), which
    // a thunk over `origFn` below would call at the wrong width. A member
    // whose body is not available (an import without a re-parsed body) keeps
    // the template thunk, as before.
    if (genericExtBlockBinding(ctx_, ms, refExpr)) {
        CallableInfo ci;
        if (callableInfo(ms, ci) &&
            (ci.bodyKind == ast::MethodBodyKind::Expression ||
             ci.bodyKind == ast::MethodBodyKind::Block))
            return makeGenericMethodThunk(ms, receiverVal, refExpr);
    }
    llvm::Function* origFn = nullptr;
    auto it = methodFns_.find(ms);
    if (it != methodFns_.end()) origFn = it->second;
    // §27.6 (#10910): a built-in type's method has no function of its own; the
    // runtime calls are written where a call is lowered. Its function is made
    // here, once for each constructed receiver, from the call sema formed,
    // `lambda(r, p...) => r.M(p...)`.
    std::string builtinKey;
    if (!origFn && ms->builtinAdapter) {
        // A reference without a value is an error where it is formed.
        auto unformed = [&]() -> llvm::Value* {
            ctx_.diagnostics().report(
                Severity::Error,
                refExpr ? refExpr->span.begin : SourceLocation{},
                "the reference to the built-in method `" +
                    std::string(ms->name) +
                    "` cannot be formed (\xC2\xA7""27.6); write a lambda that "
                    "calls the method");
            return nullptr;
        };
        const sema::TypeRef* adapterTy = ctx_.exprType(*ms->builtinAdapter);
        if (!adapterTy || adapterTy->kind != sema::TypeRef::Kind::Function)
            return unformed();
        // The receiver (first) carries the type arguments.
        builtinKey = std::string(ms->name);
        for (const auto& p : adapterTy->funcParams)
            builtinKey += "|" + type_identity::typeRefIdentityKey(
                                    subst_.semaTypes().empty()
                                        ? p.type
                                        : types_->substitute(
                                              p.type, subst_.semaTypes()));
        const std::string fnName = escapedSymbol("bz$bmref$", builtinKey);
        origFn = module_->getFunction(fnName);
        if (!origFn) {
            llvm::Function* const outerFn = currentFn_;
            llvm::Value* const outerThis = currentThis_;
            llvm::BasicBlock* const outerBB = builder_.GetInsertBlock();
            auto outerLocals = locals_;
            auto outerParams = paramSlots_;
            auto outerRefParams = refParams_;
            auto outerLoops = loopStack_;
            auto outerFinally = finallyStack_;
            auto outerFinallyBodies = finallyBodyStack_;
            const sema::TypeRef* const outerExpected = expectedFunctionType_;
            llvm::Function* adapter = nullptr;
            {
                ThunkUnwindIsolation unwind{*this};
                PendingLambdaCellsScope pendingCells(*this);
                // The lambda is lowered in a function nothing calls: only its
                // code is wanted, not a closure in the caller.
                currentFn_ = llvm::Function::Create(
                    llvm::FunctionType::get(llvm::Type::getVoidTy(llvm_), false),
                    llvm::Function::InternalLinkage, fnName + "$form",
                    module_.get());
                currentThis_ = nullptr;
                locals_.clear(); paramSlots_.clear(); refParams_.clear();
                loopStack_.clear(); finallyStack_.clear();
                finallyBodyStack_.clear();
                builder_.SetInsertPoint(
                    llvm::BasicBlock::Create(llvm_, "entry", currentFn_));
                expectedFunctionType_ = adapterTy;
                llvm::Value* cell = lowerLambda(*ms->builtinAdapter);
                if (cell)
                    for (llvm::User* u : cell->users())
                        if (auto* st = llvm::dyn_cast<llvm::StoreInst>(u))
                            if (st->getPointerOperand() == cell && !adapter)
                                adapter = llvm::dyn_cast<llvm::Function>(
                                    st->getValueOperand());
                builder_.CreateRetVoid();
                pendingCells.restore();
            }
            expectedFunctionType_ = outerExpected;
            currentFn_ = outerFn;
            currentThis_ = outerThis;
            locals_ = std::move(outerLocals);
            paramSlots_ = std::move(outerParams);
            refParams_ = std::move(outerRefParams);
            loopStack_ = std::move(outerLoops);
            finallyStack_ = std::move(outerFinally);
            finallyBodyStack_ = std::move(outerFinallyBodies);
            if (outerBB) builder_.SetInsertPoint(outerBB);
            if (!adapter) return unformed();
            // (receiver, p...) -> R over the lambda's (env, receiver, p...).
            auto paramTys = adapter->getFunctionType()->params().drop_front();
            origFn = llvm::Function::Create(
                llvm::FunctionType::get(adapter->getReturnType(), paramTys,
                                        false),
                llvm::Function::InternalLinkage, fnName, module_.get());
            llvm::IRBuilder<> b(
                llvm::BasicBlock::Create(llvm_, "entry", origFn));
            std::vector<llvm::Value*> args{
                llvm::ConstantPointerNull::get(ptrTy())};
            for (llvm::Argument& a : origFn->args()) args.push_back(&a);
            llvm::Value* r = b.CreateCall(adapter, args);
            if (r->getType()->isVoidTy()) b.CreateRetVoid();
            else b.CreateRet(r);
        }
        llvm::Type* const thisTy = origFn->getArg(0)->getType();
        if (receiverVal && receiverVal->getType()->isPointerTy() &&
            !thisTy->isPointerTy())
            receiverVal = builder_.CreateLoad(thisTy, receiverVal);
    }
    // fix #3524 (§27.6 / §14.1 / §22.12, v0.376): a VIRTUAL member of a
    // generic class whose signature moves under the instantiation
    // (`Vt(x: T)` at `T = long`). The vtable slot holds the erased template
    // there (a slot's ABI is fixed, so no table pass can replace it), and the
    // direct call does not use the slot: it selects the instantiation's body
    // by the receiver's descriptor (`emitMethodCall`). The reference makes
    // that call.
    if (origFn && refExpr && receiverVal && ms->parent &&
        ms->parent->kind == ast::TypeDeclKind::Class &&
        ms->genericParams.empty() && !isExtensionMethod(ms) &&
        vtableSlot_.count(ms)) {
        if (const std::optional<TypeSubstitution::Bindings> inst =
                memberOwnerInstantiation(*refExpr, ms->parent)) {
            bool slotAbiMoves = false;
            {
                TypeSubstitution::Scope instScope(subst_, inst);
                slotAbiMoves = methodFnType(ms) != origFn->getFunctionType();
            }
            if (slotAbiMoves) {
                auto declarer = std::make_unique<sema::TypeRef>();
                declarer->kind = sema::TypeRef::Kind::Named;
                declarer->declaration = ms->parent;
                for (const sema::Symbol* gp : ms->parent->genericParams)
                    declarer->genericArgs.push_back(
                        const_cast<sema::TypeRef*>(
                            inst->semaTypes.at(gp->name)));
                return makeGenericReceiverMRefThunk(
                    ms, receiverVal, types_->adopt(std::move(declarer)));
            }
        }
    }
    // §27.6 (#738): a method reference to a VIRTUAL or INTERFACE method dispatches
    // DYNAMICALLY through the receiver's vtable/itable when invoked (not the
    // statically-resolved origFn). An INTERFACE method has no concrete body /
    // methodFns_ entry, so derive its LLVM signature from methodFnType.
    bool instMethod = !symbol_queries::isStaticMethod(ms);
    // §27.6 (#1306): an UNBOUND extension-method reference (`Vec.Scaled`) has
    // the receiver as the function value's FIRST PARAMETER (supplied by the
    // caller at the call site), never captured in the env. A BOUND extension-
    // method reference (`x.Double`) captures the instance like any instance-
    // method ref (#457). The two are distinguished by whether the caller
    // lowered a receiver: a type-name qualifier yields a null receiverVal
    // (lowerExpr on a bare type name returns null), an instance qualifier
    // yields the value. So extRef is true ONLY for the unbound case.
    bool extRef = isExtensionMethod(ms) && !receiverVal;
    if (extRef) instMethod = false;
    // fix #5237 (§27.6, v0.313): an ordinary (non-extension) method declared on
    // a RECORD captures its receiver BY COPY — the env block holds the record's
    // VALUE (struct bytes), never a pointer; the thunk below reloads the struct
    // and spills it to hand origFn its `this` (a pointer to a spilled copy,
    // §26.1 / #433). A receiver lowered as a pointer (`this` inside a record
    // method) is loaded to its value here so the cached thunk sees ONE env shape.
    const bool recordRecvRef =
        instMethod && receiverVal && !isExtensionMethod(ms) && ms->parent &&
        ms->parent->kind == ast::TypeDeclKind::Record;
    if (recordRecvRef && receiverVal->getType()->isPointerTy())
        receiverVal = builder_.CreateLoad(recordStruct(ms->parent), receiverVal);
    // fix #9363 (§27.6, v0.359): the SAME by-copy capture holds for a CHOICE
    // — §27.6: "the instance is captured at formation — by reference for class-
    // or interface-typed receivers, by copy for value-shaped receivers — a
    // record, an enum, a copyable choice, ...". §35.2 / #2047: a choice's
    // instance method receives `this` as a pointer to a spilled copy of the
    // choice VALUE (the record convention, CG29), so the env block holds the
    // choice struct's bytes, never a pointer.
    //
    // A receiver lowered as a POINTER — the bare-name spelling inside the
    // choice's own method, where the CG60 path hands `currentThis_` (the
    // receiver's ADDRESS) here — is loaded to its value, so the capture is a
    // COPY that outlives the frame. Before this the capture was by REFERENCE
    // to the frame's storage and the reference read the dead frame (MEASURED:
    // the case match over the clobbered tag raised MatchFailureException).
    const bool choiceRecvRef =
        instMethod && receiverVal && !isExtensionMethod(ms) && ms->parent &&
        ms->parent->kind == ast::TypeDeclKind::Choice;
    if (choiceRecvRef && receiverVal->getType()->isPointerTy())
        receiverVal = builder_.CreateLoad(choiceStruct(ms->parent), receiverVal);
    // fix #10538 (§27.6, v0.361): the SAME by-copy capture holds for an
    // EXTENSION method over a RECORD — §27.6: "the instance is captured at
    // formation — by reference for class- or interface-typed receivers, by
    // copy for value-shaped receivers — a record, …". So the env block holds
    // the record's VALUE (struct bytes), never a pointer, and the thunk's own
    // extension arm (#1636's, below) reloads the struct and spills it to hand
    // origFn its `this` (a pointer to a spilled copy, §26.1 / #433).
    //
    // A receiver lowered as a POINTER — the `this`-qualified (or the bare)
    // spelling INSIDE the extension's own body, where `this` IS the pointer
    // to the spilled record copy (§26.1 / #433 — `extensionThisType` gives a
    // record extension's `this` the pointer form) — is loaded to its value
    // here, so the capture is a COPY that outlives the frame and the cached
    // thunk sees ONE env shape.
    //
    // WITHOUT this the env held the receiver's POINTER (8 bytes) while the
    // thunk loaded the record's STRUCT from it: the pointer's low half was
    // read as the record's first field. MEASURED on r30-c1 (issue #10538):
    // `Console.WriteLine(h.Run())` printed -1205993216 where 6 was
    // expected (and 10357600 / 1512208288 on later runs — the value is not
    // deterministic; one run raised System.OverflowException, exit 70), and a
    // record extension over a record with a `string` field SEGVed (139) and,
    // under ASan, reported a stack-buffer-overflow READ of size 8 in
    // `bz$ext$M.N$Shout` through `thunk$0`.
    //
    // The load is the SAME one the #5237 arm above performs for a record's
    // OWN method: the two differ only in where the record's declaration is
    // read from (the member's declaring type vs the extension block's head).
    if (instMethod && receiverVal && isExtensionMethod(ms) &&
        receiverVal->getType()->isPointerTy()) {
        if (const ast::Type* tt = ms->extensionDecl
                ? ms->extensionDecl->targetType.get() : nullptr) {
            const sema::TypeRef* rt = ctx_.resolvedType(*tt);
            if (rt && rt->kind == sema::TypeRef::Kind::Named &&
                rt->declaration &&
                rt->declaration->kind == ast::TypeDeclKind::Record)
                receiverVal = builder_.CreateLoad(
                    recordStruct(rt->declaration), receiverVal);
        }
    }
    auto ifaceIt = ifaceMethodIndex_.find(ms);
    auto vtSlotIt = vtableSlot_.find(ms);
    bool dynamicDispatch = instMethod &&
        (ifaceIt != ifaceMethodIndex_.end() || vtSlotIt != vtableSlot_.end());
    // fix #11303 (§27.6, §2.8.2, v0.377): a method of an imported interface has
    // an entry in methodFns_, but that is a declaration with `int` for the
    // interface's type parameters and no body. With it the reference passed the
    // argument on as 32 bits.
    if (ifaceIt != ifaceMethodIndex_.end() && instMethod && !extRef &&
        ctx_.isImported(ms) && ms->parent &&
        ms->parent->kind == ast::TypeDeclKind::Interface)
        origFn = nullptr;
    // fix #3524 (§27.6 / §14.1 / §22.12, v0.376): a reference to a member of a
    // GENERIC class calls that member's body at the instantiation the
    // reference names (`memberOwnerInstantiation`: the qualifier's type
    // arguments, a derived receiver's base clauses, or the class whose body
    // forms a bare reference) — §27.6 forms a reference "the same way" a
    // call does, and the call runs the instantiation's body. The erased
    // template body reads the TEMPLATE's static cells (§22.12), which no
    // instantiation's constructor writes. A body whose signature moves under
    // the instantiation keeps today's path (the thunk's slots are the erased
    // ones); a virtual or interface member dispatches through the receiver's
    // table, whose slots are the instantiation's.
    std::string calleeInstKey;
    if (origFn && !dynamicDispatch && refExpr && ms->parent &&
        ms->parent->kind == ast::TypeDeclKind::Class &&
        !ms->parent->genericParams.empty() && ms->genericParams.empty() &&
        !isExtensionMethod(ms) && !ms->extensionDecl) {
        if (const std::optional<TypeSubstitution::Bindings> inst =
                memberOwnerInstantiation(*refExpr, ms->parent)) {
            TypeSubstitution::Scope instScope(subst_, inst);
            llvm::FunctionType* instTy = methodFnType(ms);
            CallableInfo ci;
            if (instTy && instTy == origFn->getFunctionType() &&
                callableInfo(ms, ci)) {
                llvm::Function* body = buildSpecializedMethodFn(
                    ms, ci, {instTy->param_begin(), instTy->param_end()});
                if (body && body->getFunctionType() == instTy) {
                    origFn = body;
                    calleeInstKey = "class";
                    for (const sema::Symbol* gp : ms->parent->genericParams)
                        calleeInstKey +=
                            "|" + type_identity::typeRefIdentityKey(
                                      inst->semaTypes.at(gp->name));
                }
            }
        }
    }
    // fix #10800 (§27.6 / §14.2 / §11.1 / §11.2, v0.363): the interface
    // INSTANTIATION this reference's member is read at.
    //
    // §27.6 (v0.363): the receiver-qualified reference forms "the member
    // resolved on the value exactly as the call `v.Scaled()` is" (§26.5) — so
    // a reference and a call over the same receiver resolve the SAME member,
    // at the SAME instantiation. §14.2 (v0.363): a member of a type
    // parameter's surface is read at the BOUND that establishes it
    // (`where E: IA<string>` reads `IA<string>.Get`), and §11.1 / §11.2
    // (v0.363): "A generic interface may be listed at two or more
    // instantiations … §11.2's matching rule is applied once per obligation,
    // each under its own instantiation's substitution" — so each
    // instantiation has its OWN itab and its OWN witness.
    //
    // The instantiation is the receiver's own interface type where the
    // receiver is typed at one (`var b: IA<string>` — the #2766 arm's source),
    // and otherwise the receiver's type parameter's CONSTRAINT (#10457's
    // reader — the SAME reader the CALL path uses, `bindBoundReceiverIface-
    // Inst10079`).
    //
    // MEASURED on r30-c1 (issue #10800's own repro): the thunk dispatched
    // through the SHARED `td$IA` itab, whose slot holds the FIRST
    // instantiation's witness — the reference over a class receiver bound at
    // `IA<string>` printed 3 (the `IA<Item>` witness) where the CALL of the
    // same shape printed 403. And the reference over an interface-typed
    // receiver (`var b: IA<string> := new R(3); var f := b.Get;`) printed 3
    // too, while the CALL of the same shape printed 403.
    std::vector<const sema::TypeRef*> mrefIfaceArgs;
    if (!origFn && dynamicDispatch && instMethod && !extRef && ms->parent &&
        ms->parent->kind == ast::TypeDeclKind::Interface && recvStaticTy) {
        // The receiver's own type, read under the ACTIVE substitution: the
        // receiver's arguments are spelled in the CALLER's scope (`IA<U>`
        // inside `D<U>`), and the itab key names the CONCRETE instantiation
        // (`IA<string>`) — the CALL path's own reading (`emitMethodCall`'s
        // `TypeInstantiator::substitute(rt, subst_.semaTypes())`).
        const sema::TypeRef* selTy = recvStaticTy;
        if (!subst_.semaTypes().empty())
            selTy = types_->substitute(selTy, subst_.semaTypes());
        if (selTy && selTy->kind == sema::TypeRef::Kind::Named &&
            selTy->declaration == ms->parent &&
            selTy->genericArgs.size() == ms->parent->genericParams.size())
            mrefIfaceArgs.assign(selTy->genericArgs.begin(),
                                 selTy->genericArgs.end());
        else {
            // The receiver's type parameter's CONSTRAINT (#10457's reader) —
            // the SAME reader the CALL path uses. Its arguments are written
            // in the ENCLOSING declaration's scope (§14.2), so they are read
            // THERE: the bound's own type parameters bind to their concrete
            // arguments under the active substitution, exactly as
            // `bindBoundReceiverIfaceInst10079` reads them.
            for (const sema::TypeRef* a :
                 boundIfaceInstArgs10457(recvStaticTy, ms->parent))
                mrefIfaceArgs.push_back(
                    types_->substitute(a, subst_.semaTypes()));
        }
    }
    llvm::FunctionType* methTy =
        origFn ? origFn->getFunctionType() : methodFnType(ms);
    if (!methTy) return nullptr;
    // fix #2766 / fix #2780 / §27.6 / §14.1: an INTERFACE-dispatch thunk (no
    // concrete origFn) must use the INSTANTIATED parameter types AND RETURN
    // TYPE of the receiver's static interface type, not methodFnType(ms)'s
    // erased ones. methodFnType lowers the interface's DECLARED parameter
    // types; for a generic interface (`IEquatable<T>.Equals(other: T)`,
    // `IBox<T>.Get(): T`) the unbound type-parameter reference lowers to a
    // placeholder `i32` for EVERY instantiation. That is the ABI the emitted
    // thunk then advertises, while both the call site (which types the call
    // from the reference's static `(string) -> bool` / `(string) -> string`)
    // and the itable target use the real one.
    //
    // The consequence is not cosmetic — it was measured on the generated code:
    // for #2766 the thunk compiled to `mov %esi,%ebx` / `mov %ebx,%esi`, i.e.
    // it TRUNCATED the reference argument to 32 bits before forwarding it. A
    // string argument whose address happens to be below 4 GiB (a literal in a
    // small, non-PIE executable) survives the round trip, which is why this
    // went unnoticed; a HEAP string does not. For #2780 the same defect at the
    // RETURN position (a user-defined `IBox<string>.Get(): string` thunk
    // advertised `i32 (...)` while the callee returned `ptr`) manifested as a
    // plain-oracle "Both operands to ICmp instruction are not of the same
    // type" IR-verification failure — the caller compared the i32 result to a
    // string pointer.
    //
    // Generalised for #2780: rather than the prior hardcoded special case
    // (scoped to the two stdlib-stated single-parameter signatures
    // IEquatable<T>.Equals / IComparable<T>.CompareTo), the substitution keys
    // on EACH parameter AND the RETURN type whose DECLARED type is a bare
    // type-parameter reference matching `ms->parent->genericParams[i]->name`
    // — substituted with `recvStaticTy->genericArgs[i]`. Skips by-ref
    // parameters (§22.3) — methodFnType already passes those as a pointer-to-
    // slot, which is correct. A non-generic interface (`IFoo.Do(n: int): int`)
    // is bit-for-bit unaffected: every parameter and the return type has a
    // concrete declared type, so the predicate does not match.
    //
    // Detecting a generic-parameter reference uses EITHER the parameter
    // symbol's `resolvedDeclType` (set on imported methods by ModuleLoader)
    // OR the AST node's `declType->name->parts[0]` (the synthetic builtin
    // interface methods carry no `resolvedDeclType` — which is precisely why
    // `methodFnType` fell back to the `i32` placeholder — but their
    // `ps->declType` AST node carries the bare name `T`). Both feed
    // `isBareTypeParamRef`, which is the same predicate every other generic-
    // substitution site uses, so the substitution shape is uniform.
    // fix #10800 (§27.6 / §14.2, v0.363): the INSTANTIATION the substitution
    // reads is the reference's OWN — the receiver's interface type where the
    // receiver is typed at one, and otherwise the receiver's type parameter's
    // CONSTRAINT (`where E: IA<string>`). The bound case is the one the
    // #2766 arm could not serve: the receiver's static type there is the bare
    // type parameter `E`, so the thunk advertised the ERASED ABI
    // (`i32 (ptr, i32)`) and forwarded the reference's argument TRUNCATED to
    // 32 bits — the very defect #2766 fixed for the interface-typed
    // receiver.
    const std::vector<const sema::TypeRef*>* const ifaceArgs =
        (ms->parent && !mrefIfaceArgs.empty() &&
         mrefIfaceArgs.size() == ms->parent->genericParams.size())
            ? &mrefIfaceArgs
            : nullptr;
    if (!origFn && dynamicDispatch && instMethod && !extRef && recvStaticTy &&
        ms->parent && ifaceArgs) {
        // Map type-param name -> generic-args index. Linear scan over a small
        // list (stdlib interfaces: 1-2 entries; no realistic size limit for
        // user interfaces, but the position-by-name lookup is still cheap).
        auto findGenericArgIdx = [&](std::string_view pname) -> int {
            for (std::size_t i = 0; i < ms->parent->genericParams.size(); ++i) {
                if (ms->parent->genericParams[i] &&
                    ms->parent->genericParams[i]->name == pname)
                    return static_cast<int>(i);
            }
            return -1;
        };
        // The argument's own type for a `T`, its nullable type for a `T?`.
        auto argumentType = [&](int index, bool nullable) -> llvm::Type* {
            const sema::TypeRef* arg = (*ifaceArgs)[index];
            if (!arg || !nullable || arg->nullable) return lowerTypeRef(arg);
            sema::TypeRef optional = *arg;
            optional.nullable = true;
            return lowerTypeRef(&optional);
        };
        // Resolve a parameter position to the GENERIC-PARAMETER NAME its
        // declared type refers to ("" when the declared type is concrete).
        // Two evidence sources: the symbol-side `resolvedDeclType` (imported
        // methods), and the AST-side `declType->name` (synthetic builtin
        // interface methods whose resolvedDeclType is null by design).
        auto paramGenericParamName = [&](std::size_t i) -> std::string_view {
            if (i >= ms->params.size()) return {};
            auto* ps = dynamic_cast<sema::ParameterSymbol*>(ms->params[i]);
            if (!ps) return {};
            if (ps->resolvedDeclType &&
                isBareTypeParamRef(ps->resolvedDeclType))
                return ps->resolvedDeclType->headName();
            const ast::Type* dt = ps->declType;
            if (dt && dt->name && dt->name->parts.size() == 1 &&
                !isBuiltinTypeRefName(dt->name->parts[0]))
                return dt->name->parts[0];
            return {};
        };
        bool changed = false;
        std::vector<llvm::Type*> newParamTys(methTy->param_begin(),
                                             methTy->param_end());
        for (std::size_t i = 0; i < ms->params.size(); ++i) {
            // Skip by-ref parameters (§22.3): methodFnType lowers them as
            // pointer-to-slot, which is already correct for the thunk's ABI.
            auto* ps = dynamic_cast<sema::ParameterSymbol*>(ms->params[i]);
            if (ps && isByRefMod(ps->modifier)) continue;
            std::string_view pname = paramGenericParamName(i);
            if (pname.empty()) continue;
            int gi = findGenericArgIdx(pname);
            if (gi < 0 ||
                gi >= static_cast<int>(ifaceArgs->size()))
                continue;
            if (!(*ifaceArgs)[gi]) continue;
            llvm::Type* nt = argumentType(
                gi, (ps && ps->resolvedDeclType)
                        ? ps->resolvedDeclType->nullable
                        : (ps && ps->declType && ps->declType->nullable));
            if (!nt || nt == newParamTys[i + 1]) continue;
            newParamTys[i + 1] = nt;  // +1: param 0 is the `this` ptr
            changed = true;
        }
        // Return type — substitute when the declared return is a bare
        // type-parameter reference (e.g. `IBox<T>.Get(): T` with T = string).
        llvm::Type* newRetTy = methTy->getReturnType();
        // SEAM-ACCESSOR: MethodSymbol has no resolved-return-type field
        // (Symbol.hpp: genericParams/params/isOperator/operatorToken/
        // extensionDecl — no returnType), so `ms->decl->returnType` is the
        // ONLY source of the declared return; #2780's generalised thunk
        // substitution MUST read the AST MethodDecl here.
        if (const ast::MethodDecl* md = dynamic_cast<const ast::MethodDecl*>(ms->decl)) {
            if (md->returnType) {
                const sema::TypeRef* retRt = ctx_.resolvedType(*md->returnType);
                if (isBareTypeParamRef(retRt)) {
                    int gi = findGenericArgIdx(retRt->headName());
                    if (gi >= 0 &&
                        gi < static_cast<int>(ifaceArgs->size())) {
                        if ((*ifaceArgs)[gi]) {
                            if (llvm::Type* nt =
                                    argumentType(gi, retRt->nullable)) {
                                if (nt != newRetTy) newRetTy = nt;
                            }
                        }
                    }
                }
            }
        }
        // An imported method has its return type in the metadata only.
        if (const sema::TypeRef* ret =
                ctx_.isImported(ms) ? ctx_.importedReturnType(ms) : nullptr;
            isBareTypeParamRef(ret)) {
            const int gi = findGenericArgIdx(ret->headName());
            if (gi >= 0 && gi < static_cast<int>(ifaceArgs->size()))
                if (llvm::Type* lowered = argumentType(gi, ret->nullable))
                    newRetTy = lowered;
        }
        if (newRetTy != methTy->getReturnType()) changed = true;
        if (changed) {
            methTy = llvm::FunctionType::get(newRetTy, newParamTys,
                                             /*isVarArg=*/false);
        }
    }
    // A non-virtual, non-interface method ref must have a concrete origFn.
    if (!origFn && !dynamicDispatch) return nullptr;

    // §27.7.1 (#1544): classify the function-value equality kind from the
    // method symbol + whether a receiver is captured. Computed once here and
    // threaded into buildMethodClosureCell on both the cache-hit and cache-miss
    // paths so the kind tag is consistent across every reference to this method.
    FnValKind kind = closureKindForMethod(ms, extRef);

    // fix #5208 (§27.6, v0.313): the formation-site adapter plan. Sema recorded
    // the callee's own function type and the target it was checked against;
    // each slot whose §5.1 conversion changes representation is bridged in the
    // thunk (parameters: target type -> callee type; return: callee -> target).
    // `thunkSig` is the thunk's user-visible signature (the callee's own `methTy`
    // when nothing is bridged) and is part of the cache key, so a bridged
    // reference never shares a thunk with an unbridged one.
    struct MrSlotPlan {
        MrSlotAdapt kind = MrSlotAdapt::None;
        const sema::TypeRef* from = nullptr;
        const sema::TypeRef* to = nullptr;
    };
    std::vector<MrSlotPlan> mrParamPlan;
    MrSlotPlan mrRetPlan;
    llvm::FunctionType* thunkSig = methTy;
    if (refExpr && !extRef) {
        if (const auto* mf = ctx_.methodRefFormation(*refExpr)) {
            const sema::TypeRef* src = mf->source;
            const sema::TypeRef* tgt = mf->target;
            const std::size_t thisSlots = instMethod ? 1 : 0;
            if (src && tgt && src->kind == sema::TypeRef::Kind::Function &&
                tgt->kind == sema::TypeRef::Kind::Function &&
                src->funcParams.size() == tgt->funcParams.size() &&
                src->funcParams.size() + thisSlots == methTy->getNumParams()) {
                bool any = false, bad = false;
                std::vector<llvm::Type*> sigParams(methTy->param_begin(),
                                                   methTy->param_end());
                mrParamPlan.resize(src->funcParams.size());
                for (std::size_t i = 0; i < src->funcParams.size(); ++i) {
                    if (!src->funcParams[i].modifier.empty() ||
                        !tgt->funcParams[i].modifier.empty()) continue;
                    // Trust the recorded callee type only where it agrees with
                    // the ABI the callee was actually emitted at.
                    if (lowerTypeRef(src->funcParams[i].type) !=
                        methTy->getParamType(i + thisSlots)) continue;
                    MrSlotPlan sp;
                    sp.from = tgt->funcParams[i].type;
                    sp.to = src->funcParams[i].type;
                    sp.kind = classifyMethodRefSlot(sp.from, sp.to);
                    if (sp.kind == MrSlotAdapt::None) continue;
                    if (sp.kind == MrSlotAdapt::Unsupported) { bad = true; break; }
                    mrParamPlan[i] = sp;
                    sigParams[i + thisSlots] = lowerTypeRef(sp.from);
                    any = true;
                }
                llvm::Type* sigRet = methTy->getReturnType();
                if (!bad && src->funcReturn && tgt->funcReturn &&
                    lowerTypeRef(src->funcReturn) == methTy->getReturnType()) {
                    mrRetPlan.from = src->funcReturn;
                    mrRetPlan.to = tgt->funcReturn;
                    mrRetPlan.kind =
                        classifyMethodRefSlot(mrRetPlan.from, mrRetPlan.to);
                    if (mrRetPlan.kind == MrSlotAdapt::Box ||
                        mrRetPlan.kind == MrSlotAdapt::Unsupported) {
                        bad = true;
                    } else if (mrRetPlan.kind != MrSlotAdapt::None) {
                        sigRet = lowerTypeRef(mrRetPlan.to);
                        any = true;
                    }
                }
                if (bad) {
                    ctx_.diagnostics().report(
                        Severity::Error, refExpr->span.begin,
                        "the method reference `" + std::string(ms->name) +
                        "` needs a conversion between its parameter/return "
                        "types and the target function type that this "
                        "compiler cannot yet bridge with a formation-site "
                        "adapter (\xC2\xA7""27.6 v0.313, \xC2\xA7""5.1; "
                        "fix #5208): it would pass a value of the wrong "
                        "representation; write a lambda that converts "
                        "explicitly");
                    return nullptr;
                }
                if (any)
                    thunkSig = llvm::FunctionType::get(sigRet, sigParams, false);
            }
        }
    }

    // fix #10477 (§27.6 / §14.2 / §8.6 / §13, v0.361): a §27.6 method
    // reference whose receiver's CONCRETE type at THIS instantiation is a
    // PRIMITIVE.
    //
    // THE DEFECT (MEASURED on r30-c1, the issue's own repro): the thunk
    // was built for the INTERFACE member's DISPATCH shape — it loaded the
    // captured primitive out of the env as a POINTER and dispatched
    // through it as an object, so it read the receiver's own value (5) as
    // a vtable pointer and SEGVed at 0x5 ("SEGV on unknown address
    // 0x000000000005 … in thunk$0 <- Prog$D$spec <- main").
    //
    // THE RULE. §27.6 (v0.361): "the instance is captured at formation —
    // by reference for class- or interface-typed receivers, by copy for
    // value-shaped receivers — a record, an enum, a copyable choice, a
    // non-owning inline array, a primitive, …" — so the capture holds the
    // primitive's VALUE (it does: `buildMethodClosureCell` stores the
    // receiver verbatim), and the reference's own parameter is the
    // instantiated argument type (the #2766/#2780 substitution, which the
    // specialised body already gets right: the thunk is `(ptr, i64) -> i32`
    // at `D<long>`).
    //
    // What §13's itable dispatch needs is an OBJECT — the receiver's
    // vtable word 0 and its itmap word 1. §8.6 (v0.361): "When a value
    // type is used where `Object` (or an interface implemented by the value
    // type) is expected, the value is boxed: a heap-allocated wrapper
    // holds the value." — and a primitive's conformance to
    // `IComparable<T>` / `IEquatable<T>` IS that box (stdlib §2.8: the
    // stdlib's primitives conform at their own type only; the compiler
    // realises the conformance as the boxed primitive's itable
    // `itmap$prim$<T>`, whose slot is `bz$primcmp$<T>`).
    //
    // ⇒ THE FIX: the thunk loads the captured value with ITS OWN type and
    // materialises the §8.6 BOXED view of it, then dispatches through the
    // box's itable — the same dispatch every other interface call uses.
    // The capture stays a by-COPY capture of the primitive's value
    // (§27.6); only the dispatch shape changes.
    //
    // SCOPE. The arm is admitted only where the primitive really
    // conforms to the member's interface — the builtin `IComparable<T>`
    // (except `bool`, spec §3.5) and `IEquatable<T>` — checked by IDENTITY
    // against the compiler's own builtin interface symbols (the same test
    // `isSynthesizedIEquatableEquals` uses), so §13's itable lookup can
    // never miss ("returning NULL here is unreachable for a typed
    // program"). A reference over a RECORD / CHOICE / ENUM receiver is
    // untouched: the §27.6 formation devirtualises it to the value type's
    // own witness (`valueReceiverWitness`), which has a real body.
    //
    // The receiver's type is read at the INSTANTIATION (§14.1: the
    // active substitution) or, in the ERASED TEMPLATE (§11.8), as the
    // placeholder primitive the template's bare type parameter stands for
    // (`templatePlaceholderIntFor`) — the exported `bz$M.Program$D` body
    // is LIVE for the binding that crosses a module boundary, so its
    // reference must dispatch as the `T = int` specialization does.
    //
    // EVERY primitive is admitted, `decimal` (§4.4 — a `{i32×4}` struct)
    // included: the box's payload is the primitive's own lowered type, and
    // the boxed decimal's own ordering is `bz_decimal_cmp` (§4.4), which is
    // the slot its itmap carries. What is NOT reached here is the DIRECT
    // `e.CompareTo(o)` over a `decimal` type argument — that call does not
    // lower at all ("return-value expression failed to lower to a value
    // (#2491)"), which is its own defect, filed separately.
    const sema::TypeRef* primRecvTy = nullptr;
    if (instMethod && !extRef && !origFn && dynamicDispatch && receiverVal &&
        !receiverVal->getType()->isPointerTy()) {
        // The receiver's CONCRETE type at this instantiation: the active
        // substitution's type argument (§14.1) …
        const sema::TypeRef* concrete = concreteReceiverType(recvStaticTy);
        if (concrete && concrete->kind == sema::TypeRef::Kind::Primitive) {
            primRecvTy = concrete;
        } else if (sema::TypeRef* placeholder =
                       templatePlaceholderIntFor(recvStaticTy)) {
            // … or, in the ERASED TEMPLATE (§11.8), the placeholder
            // primitive the template's bare type parameter stands for —
            // `templatePlaceholderIntFor`, the ONE authority for that
            // reading (the same one the direct call's primitive path
            // reads, so the template's reference and its direct call
            // agree on the type they compare at).
            primRecvTy = placeholder;
        }
        if (primRecvTy) {
            // The primitive must REALLY conform to the member's interface
            // — the builtin `IComparable<T>` (except `bool`, spec §3.5) and
            // `IEquatable<T>` — checked by IDENTITY against the
            // compiler's own builtin interface symbols (the test
            // `isSynthesizedIEquatableEquals` uses). Those are exactly
            // the two interfaces the boxed primitive's itmap carries
            // (`buildPrimBoxItmap` mints `itmap$prim$<T>` with the
            // `IComparable` / `IEquatable` pairs), so §13's itable
            // lookup can never miss ("returning NULL here is unreachable
            // for a typed program").
            const sema::TypeSymbol* cmpIface =
                ctx_.builtinInterfaceSymIfCached("IComparable");
            const sema::TypeSymbol* eqIface =
                ctx_.builtinInterfaceSymIfCached("IEquatable");
            bool conforms = false;
            if (cmpIface && ms->parent == cmpIface)
                conforms = primRecvTy->primitive !=
                           sema::PrimitiveType::Bool;  // spec §3.5
            else if (eqIface && ms->parent == eqIface)
                conforms = true;
            // … and §8.6 must have a BOX for it (`isBoxableValueType` /
            // `boxVtableFor` — the pair `boxValue` itself asks).
            if (!conforms || !isBoxableValueType(primRecvTy) ||
                !boxVtableFor(primRecvTy))
                primRecvTy = nullptr;
            // The CAPTURED BYTES and the BOX PAYLOAD must be the same
            // type: the capture holds the receiver VERBATIM
            // (`buildMethodClosureCell`), so the load type is the
            // receiver's own lowered type — and the box's payload is the
            // primitive's own lowered type. If the two ever disagreed,
            // the box would carry the wrong bytes; the arm is then not
            // taken.
            else if (receiverVal->getType() !=
                     lowerPrimitive(primRecvTy->primitive))
                primRecvTy = nullptr;
        }
    }
    // fix #10644 (§27.6 / §14.2 / §8.6 / §13, v0.361): a §27.6 method
    // reference whose receiver's CONCRETE type at THIS instantiation is a
    // stdlib VALUE-BUILTIN — `Guid` / `DateTime` / `TimeSpan` / `DateOnly` /
    // `TimeOnly` (stdlib §2.5–§2.6 declare them as `public record`s, so
    // they are VALUE types, not primitives).
    //
    // THE DEFECT (MEASURED on r30-c1, the issue's own repro `D<Guid>`): the
    // thunk was built for the INTERFACE member's DISPATCH shape — it loaded
    // the captured value out of the env as a POINTER and dispatched through
    // it as an object, so it read the receiver's own bytes (the Guid's 16)
    // as a vtable pointer and SEGVed ("SEGV on unknown address
    // 0x000000000000 … in thunk$1 <- Prog$D$spec <- main"):
    //
    //     define internal i32 @"thunk$1"(ptr %0, %bz.guid %1) {
    //       %2 = load ptr, ptr %0      ; the captured Guid, AS A POINTER
    //       %3 = load ptr, ptr %2      ; …and read as the vtable word
    //       … bz_itable_lookup …
    //
    // THE RULE. §27.6 (v0.361): the instance is captured at formation "by
    // reference for class- or interface-typed receivers, by copy for
    // value-shaped receivers — a record, an enum, a copyable choice, a
    // non-owning inline array, a primitive, …" — so the capture holds the
    // value's BYTES (it does: `buildMethodClosureCell` stores the receiver
    // verbatim), and the reference's own parameter is the instantiated
    // argument type (the #2766/#2780 substitution, which the specialised
    // body already gets right: the thunk is `(ptr, %bz.guid) -> i32` at
    // `D<Guid>`). Only the thunk's `this` load was wrong.
    //
    // What §13's itable dispatch needs is an OBJECT — the receiver's vtable
    // word 0 and its itmap word 1. §8.6 (v0.361): "When a value type is
    // used where `Object` (or an interface implemented by the value type) is
    // expected, the value is boxed: a heap-allocated wrapper holds the
    // value." — and a VALUE-BUILTIN's conformance to `IComparable<T>` /
    // `IEquatable<T>` IS that box (stdlib §2.5–§2.6: `Guid: IComparable<Guid>,
    // IEquatable<Guid>`; the compiler realises it as the box vtable
    // `pvtvb$<nm>`, whose itmap carries the `IComparable` / `IEquatable`
    // pairs — `bz$vbcmpT$<nm>` / `bz$vbeqT$<nm>`, #8288).
    //
    // ⇒ THE FIX: the same shape as the PRIMITIVE arm above (#10477) — the
    // thunk loads the captured value with ITS OWN type, materialises §8.6's
    // BOXED view of it (`boxValue` — the ONE box minter), and dispatches
    // through the box's itmap: the same `bz_itable_lookup` →
    // `bz$vbcmpT$<nm>` path every other boxed value-builtin interface call
    // uses. The capture stays a by-COPY capture of the value (§27.6); only
    // the dispatch shape changes. The box is released when the call returns
    // (§28.3 / §28.9), so the per-call box does not leak.
    //
    // SCOPE. Admitted only where the value-builtin REALLY conforms to the
    // member's interface — the builtin `IComparable<T>` / `IEquatable<T>`,
    // checked by IDENTITY against the compiler's own builtin interface
    // symbols (the test `isSynthesizedIEquatableEquals` uses), which are
    // exactly the two interfaces the boxed value-builtin's itmap carries
    // (`valueBuiltinBoxVtableFor` mints `itmap$vb$<nm>` with the
    // `IComparable` / `IEquatable` pairs), so §13's itable lookup can never
    // miss. … and only where §8.6 has a BOX for it (`isBoxableValueType` /
    // `boxVtableFor` — the pair `boxValue` itself asks). A reference over a
    // USER RECORD / CHOICE / ENUM receiver is untouched: the §27.6
    // formation devirtualises it to the value type's own witness
    // (`valueReceiverWitness`), which has a real body.
    const sema::TypeRef* vbRecvTy = nullptr;
    if (instMethod && !extRef && !origFn && dynamicDispatch && receiverVal &&
        !receiverVal->getType()->isPointerTy()) {
        // The receiver's CONCRETE type at this instantiation: the active
        // substitution's type argument (§14.1).
        const sema::TypeRef* concrete = concreteReceiverType(recvStaticTy);
        if (concrete && valueBuiltinBoxName(concrete)) {
            const sema::TypeSymbol* cmpIface =
                ctx_.builtinInterfaceSymIfCached("IComparable");
            const sema::TypeSymbol* eqIface =
                ctx_.builtinInterfaceSymIfCached("IEquatable");
            bool conforms =
                (cmpIface && ms->parent == cmpIface) ||
                (eqIface && ms->parent == eqIface);
            // … and §8.6 must have a BOX for it.
            if (!conforms || !isBoxableValueType(concrete) ||
                !boxVtableFor(concrete))
                concrete = nullptr;
            // The CAPTURED BYTES and the BOX PAYLOAD must be the same
            // type: the capture holds the receiver VERBATIM
            // (`buildMethodClosureCell`), so the load type is the
            // receiver's own lowered type — and the box's payload is the
            // value-builtin's own lowered type (`lowerTypeRef` of the
            // built-in's shape — the type `valueBuiltinBoxVtableFor` builds
            // the box's itmap thunks over). If the two ever disagreed, the
            // box would carry the wrong bytes; the arm is then not taken.
            else if (receiverVal->getType() != lowerTypeRef(concrete))
                concrete = nullptr;
            vbRecvTy = concrete;
        }
    }
    // The receiver's BOXED view (§8.6) — the PRIMITIVE arm (#10477) or the
    // VALUE-BUILTIN arm (#10644). Exactly one of the two holds: a receiver
    // is a primitive or a value-builtin, never both.
    const sema::TypeRef* boxedRecvTy = primRecvTy ? primRecvTy : vbRecvTy;
    // #1170 / §24: reuse a cached thunk for this method so a named method
    // reference resolves to a STABLE fn pointer (the cell's fn at offset 0).
    // This lets `event -= OnTick` match the `event += OnTick` handler by value
    // (fn + receiver) — see bz_event_remove_closure. The thunk body is
    // receiver-independent (it loads `this` from env), so one thunk per method
    // is correct. On a cache hit skip re-emitting the body and go straight to
    // building a fresh closure cell with the current receiver.
    // fix #2766: the LLVM signature is part of the key — see methodThunks_'s
    // declaration. Same method + same instantiated signature still yields ONE
    // thunk, so #1170's `+=`/`-=` identity is unaffected.
    // fix #10477: the receiver's PRIMITIVE is part of the thunk's identity
    // (methodThunks_'s key) — `bz$primcmp$int` orders SIGNED and
    // `bz$primcmp$uint` orders UNSIGNED, and the LLVM signature alone does
    // not separate them (`int`, `uint` and `char` are all `i32`).
    // fix #10644: the receiver's VALUE-BUILTIN is part of it too — the
    // boxed value-builtin's own conformance is the value's OWN
    // (`bz$vbcmpT$DateTime` orders by TICK, `bz$vbcmpT$TimeSpan` by its raw
    // signed span), and the LLVM signature alone does not separate them
    // (`DateTime` / `TimeSpan` are both `i64`, `DateOnly` / `TimeOnly` are
    // both `i32`) — nor does it separate a value-builtin from the ERASED
    // template's placeholder `int` (`DateOnly` is `i32`).
    const sema::PrimitiveType thunkRecvPrim =
        primRecvTy ? primRecvTy->primitive : sema::PrimitiveType::None;
    const std::string thunkRecvVb =
        vbRecvTy ? std::string(valueBuiltinName(vbRecvTy)) : std::string();
    // fix #10800 (§27.6 / §11.1 / §11.2, v0.363): the interface
    // INSTANTIATION the reference's member is read at is part of the thunk's
    // identity — the thunk's BODY selects that instantiation's itab (each
    // instantiation has its own witness, §11.1 / §11.2), so two references to
    // the SAME interface member at TWO instantiations must not share one
    // thunk. The LLVM signature alone does not separate them (`IA<int>.Get`
    // and `IA<char>.Get` are both `i32` at the ABI). The discriminator is the
    // itab key's name — the SAME name the class's itmap is keyed by
    // (`ifaceInstItabKeyName`).
    // fix #3524: likewise the CLASS instantiation whose body the thunk calls
    // (`calleeInstKey`, above): `G<int>.M` and `G<long>.M` are two bodies
    // with one LLVM signature. A reference is at an interface instantiation
    // or at a class instantiation, never both.
    const std::string thunkIfaceInst =
        (!mrefIfaceArgs.empty() && type_identity::ifaceInstArgsConcrete(mrefIfaceArgs))
            ? type_identity::ifaceInstItabKeyName(ms->parent, mrefIfaceArgs)
            : !builtinKey.empty() ? builtinKey
                                  : calleeInstKey;
    if (auto cit = methodThunks_.find(
            {ms, extRef, thunkSig, thunkRecvPrim, thunkRecvVb, thunkIfaceInst});
        cit != methodThunks_.end())
        return buildMethodClosureCell(cit->second, instMethod, receiverVal, kind);

    // Build the thunk's parameter types: (ptr env, user_params...).
    std::vector<llvm::Type*> thunkParamTys;
    thunkParamTys.push_back(ptrTy());  // env_ptr
    if (extRef) {
        // §27.6 (#1306): the receiver is the thunk's first USER parameter.
        // Use the receiver's VALUE representation (lowerType of the extension's
        // target type) so it matches what the caller passes — for a record that
        // is the first-class struct value, for a class the object pointer, for a
        // primitive/enum the value. origFn expects a (possibly differently)
        // shaped `this` (record → spilled pointer); that shaping happens in the
        // body below. Then append origFn's explicit params (skip its `this`
        // arg 0), which already match what the caller passes.
        if (const ast::Type* tt = ms->extensionDecl
                ? ms->extensionDecl->targetType.get() : nullptr)
            thunkParamTys.push_back(lowerType(tt));
        else
            thunkParamTys.push_back(ptrTy());
        for (std::size_t i = 1; i < methTy->getNumParams(); ++i)
            thunkParamTys.push_back(methTy->getParamType(i));
    } else {
        // Skip the leading `this` arg for instance methods
        // (it comes from env instead).
        for (std::size_t i = (instMethod ? 1 : 0);
             i < methTy->getNumParams(); ++i)
            thunkParamTys.push_back(thunkSig->getParamType(i));
    }
    llvm::Type* retTy = methTy->getReturnType();
    auto* thunkFnTy = llvm::FunctionType::get(thunkSig->getReturnType(),
                                              thunkParamTys, false);

    // Create thunk function.
    std::string thunkName = "thunk$" + std::to_string(synthSeq_.methodThunk++);
    // fix #9883 / #10165 / #10166 (§27.7.1, v0.361): "a method reference
    // equals another method reference iff both denote the same method and,
    // for instance references, are bound to the same receiver"; "a reference
    // that captures no receiver — a static method reference to `M`, or the
    // extension-method reference to `M` that §27.6 forms type-qualified ... —
    // equals every other such reference to `M`". The runtime matches a
    // reference by the cell's fn word (bz_closure_same: same fn, then the
    // receiver for a class-receiver reference), and the fn word is THIS
    // thunk. An INTERNAL thunk is one per LLVM module, so a reference formed
    // in an importer and the same reference formed in the declaring module
    // held two fn pointers and compared UNEQUAL (and hashed apart).
    //
    // The thunk of a plain reference is a pure function of the method it
    // forwards to, so it is emitted LinkOnceODR under a symbol that names the
    // method (`bz$mref$<key>`): every module that references the method
    // defines the same symbol, the linker folds the definitions to ONE address
    // (the `bz$…$sfinit` / `btd$builtin$` precedent), and the fn word agrees
    // across the module boundary. Kept INTERNAL (per-module, as before):
    //   * a §27.6 formation-site ADAPTER (a bridged slot) — its own function
    //     value (#9885), and its body depends on the formation's target type;
    //   * a member of a GENERIC type, a generic method or a member of a
    //     GENERIC extension block — the link symbol names the erased template,
    //     not the instantiation the reference is formed at (§14.1);
    //   * a value-shaped receiver (FVK_REF_IDENTITY: equal only to itself);
    //   * a callee that is not itself shared across modules (an INTERNAL
    //     origFn, e.g. a synthesized-prelude method, #2047).
    llvm::GlobalValue::LinkageTypes thunkLinkage =
        llvm::Function::InternalLinkage;
    {
        bool bridged = mrRetPlan.kind != MrSlotAdapt::None;
        for (const auto& sp : mrParamPlan)
            if (sp.kind != MrSlotAdapt::None) bridged = true;
        const bool genericOwner =
            builtinKey.empty() &&
            (!ms->genericParams.empty() ||
             (ms->parent && sema::genericParamCount(ms->parent) != 0) ||
             genericExtBlockBinding(ctx_, ms, refExpr));
        const bool sharedCallee =
            dynamicDispatch || (origFn && !origFn->hasLocalLinkage()) ||
            !builtinKey.empty();  // the same call in every module
        if (kind != FVK_REF_IDENTITY && !bridged && !genericOwner &&
            sharedCallee && thunkSig == methTy) {
            std::string key = builtinKey.empty() ? methodRefIdentityKey(ms)
                                                 : builtinKey;
            key += extRef ? "|unbound" : (instMethod ? "|bound" : "|static");
            std::string shared = escapedSymbol("bz$mref$", key);
            if (!module_->getFunction(shared)) {
                thunkName = std::move(shared);
                thunkLinkage = llvm::GlobalValue::LinkOnceODRLinkage;
            }
        }
    }
    auto* thunk = llvm::Function::Create(
        thunkFnTy, thunkLinkage, thunkName, module_.get());

    // Save emitter state.
    llvm::Function* savedFn = currentFn_;
    llvm::Value* savedThis = currentThis_;
    llvm::BasicBlock* savedBB = builder_.GetInsertBlock();
    auto savedLocals = locals_;
    auto savedParams = paramSlots_;
    auto savedRefParams = refParams_;
    auto savedDisposeStack = disposeStack_;
    PendingLambdaCellsScope pendingLambdaCells(*this);  // fix #8827 (§27.5 / §28.3, v0.359)
    auto savedLoopStack = loopStack_;
    // #2281 / §31.2: the method thunk is a separate function. Preserve the
    // caller's active try/finally frames across this nested emission; keep the
    // parallel finally-body stack depth-aligned per §29.7.
    auto savedFinallyStack = finallyStack_;
    auto savedFinallyBodies = finallyBodyStack_;
    llvm::BasicBlock* savedUnwind = unwindTarget_;
    llvm::BasicBlock* savedProp = propagateBB_;
    llvm::Value* savedCaught = currentCaughtExc_;
    std::size_t savedUnwindDepth = unwindScopeDepth_;
    bool savedDiverged = diverged_;

    currentFn_ = thunk;
    currentThis_ = nullptr;
    locals_.clear(); paramSlots_.clear(); refParams_.clear();
    disposeStack_.clear(); loopStack_.clear(); finallyStack_.clear();
    finallyBodyStack_.clear();
    unwindTarget_ = nullptr; propagateBB_ = nullptr;
    currentCaughtExc_ = nullptr; unwindScopeDepth_ = 0; diverged_ = false;
    builder_.SetInsertPoint(
        llvm::BasicBlock::Create(llvm_, "entry", thunk));

    // Build call args to the original function.
    std::vector<llvm::Value*> callArgs;
    // fix #10477 / #10644 (§27.6 / §8.6, v0.361): the §8.6 BOX the thunk
    // minted for a PRIMITIVE or VALUE-BUILTIN receiver — released after the
    // call (it never outlives the thunk: the dispatch reads it and returns).
    llvm::Value* recvBoxToRelease = nullptr;
    auto argIt = thunk->args().begin();
    llvm::Value* envPtrArg = &*argIt++;  // env_ptr (arg 0)
    if (extRef) {
        // §27.6 (#1306): the receiver is the thunk's first user param. Shape it
        // to origFn's `this` ABI: a RECORD receiver is passed to origFn as a
        // pointer to a spilled copy (so the body's `this.field` reuses record
        // field access — §26.1 / #433); the thunk receives the value, so spill
        // it. Class receivers are already ptr; primitive/enum receivers are by
        // value and need no shaping. origFn's `this` type is methTy param 0.
        llvm::Value* recvArg = &*argIt++;
        llvm::Type* origThisTy = methTy->getParamType(0);
        if (origThisTy->isPointerTy() && !recvArg->getType()->isPointerTy()) {
            llvm::AllocaInst* tmp = entryAlloca(recvArg->getType());
            builder_.CreateStore(recvArg, tmp);
            callArgs.push_back(tmp);
        } else {
            callArgs.push_back(recvArg);
        }
    } else if (instMethod) {
        // §26.1 / #457 / #1636: Load receiver from env with the CORRECT `this`
        // representation. For a CLASS/INTERFACE extension (or a regular
        // instance method) `this` is a ptr and the env block already holds
        // that same ptr directly (buildMethodClosureCell stores receiverVal
        // verbatim) — load ptr. For a PRIMITIVE or ENUM extension method
        // `this` is passed BY VALUE (e.g. i32 for `int`); the env block holds
        // the raw value bytes and we must load that type. For a RECORD
        // extension method `this` is a POINTER TO A SPILLED COPY (§26.1 /
        // #433 — so the body's `this.field` reuses record field access), but
        // the env block holds the record's VALUE itself (receiverVal is the
        // struct value the lowered receiver expression produced, sized by
        // buildMethodClosureCell via getTypeStoreSize) — never a pointer.
        // Loading `ptr` there (the pre-#1636 code) reads the struct's leading
        // bytes as a garbage pointer and SIGSEGVs when origFn dereferences it.
        // Load the record's actual struct type from env, then spill it to a
        // fresh alloca and pass that address — mirroring the record-receiver
        // shaping applied at direct (non-thunk) extension-method call sites
        // (LlvmBackend_Calls2.cpp's `isExtensionMethod(ms)` receiver-shaping
        // block). A CHOICE receiver is the same shape (§35.2 / #2047) and
        // gets the same treatment (#9363).
        llvm::Type* thisLoadTy = ptrTy();  // default: pointer (class/record)
        // `valueEnv`: the env holds the receiver's VALUE, so it must be
        // spilled to a fresh alloca whose ADDRESS is the callee's `this`.
        bool valueEnv = false;
        if (boxedRecvTy) {
            // The captured PRIMITIVE (#10477) or VALUE-BUILTIN (#10644): load
            // it with its OWN type (the value §27.6 captured), and box it —
            // §8.6's view of the value as the interface member's receiver.
            thisLoadTy = receiverVal->getType();
        } else if (isExtensionMethod(ms)) {
            // The actual `this` type is origFn->getArg(0)->getType().
            llvm::Type* extThisTy = origFn->getArg(0)->getType();
            if (!extThisTy->isPointerTy()) {
                thisLoadTy = extThisTy;
            } else if (const ast::Type* tt =
                           ms->extensionDecl ? ms->extensionDecl->targetType.get()
                                              : nullptr) {
                const sema::TypeRef* rt = ctx_.resolvedType(*tt);
                if (rt && rt->kind == sema::TypeRef::Kind::Named &&
                    rt->declaration &&
                    rt->declaration->kind == ast::TypeDeclKind::Record) {
                    thisLoadTy = recordStruct(rt->declaration);
                    valueEnv = true;
                }
            }
        }
        if (!builtinKey.empty()) {
            thisLoadTy = origFn->getArg(0)->getType();
        } else if (!isExtensionMethod(ms) && ms->parent &&
            ms->parent->kind == ast::TypeDeclKind::Record) {
            // fix #5237 (§27.6, v0.313): record-declared method, by-copy env.
            thisLoadTy = recordStruct(ms->parent);
            valueEnv = true;
        } else if (!isExtensionMethod(ms) && ms->parent &&
                   ms->parent->kind == ast::TypeDeclKind::Choice) {
            // fix #9363 (§27.6, v0.359): a CHOICE-declared method's `this` is a
            // POINTER to a spilled copy of the choice value (§35.2 / #2047 —
            // the record convention), and the env holds that value BY COPY
            // (§27.6: "by copy for value-shaped receivers — a record, an enum,
            // a copyable choice, ..."). Load the choice struct out of the env
            // and hand origFn the ADDRESS of a fresh spill — the same shape
            // as the record arm above.
            //
            // Before this arm the thunk fell through to the DEFAULT
            // `thisLoadTy = ptrTy()` (the class/interface shape) and read the
            // struct's leading bytes — the TAG — as a POINTER, then
            // dereferenced it: MEASURED, a SEGV inside the choice method at
            // the first call after the formation (the bogus `this` was
            // 0x0000000200000001, the tag word).
            thisLoadTy = choiceStruct(ms->parent);
            // A callee that wants `this` BY VALUE (no such choice method
            // exists today — §35.2 gives every choice method the pointer
            // form) takes the struct itself; the pointer form takes the
            // spill's address.
            valueEnv = origFn && origFn->getArg(0)->getType()->isPointerTy();
        } else if (!isExtensionMethod(ms) && ms->parent &&
                   ms->parent->kind == ast::TypeDeclKind::Enum && origFn &&
                   !origFn->getArg(0)->getType()->isPointerTy()) {
            // fix #6836 (§9.4, §27.6, v0.340): an ENUM-declared method's `this`
            // is the bare scalar of the underlying type (CG30), and the env
            // holds that value by copy (buildMethodClosureCell stores
            // receiverVal verbatim) — load the scalar, not a pointer.
            thisLoadTy = origFn->getArg(0)->getType();
        }
        llvm::Value* loadedThis = builder_.CreateLoad(thisLoadTy, envPtrArg);
        if (boxedRecvTy) {
            // fix #10477 / #10644 (§27.6 / §8.6, v0.361): the captured
            // PRIMITIVE or VALUE-BUILTIN, and the §8.6 BOXED view of it that
            // the interface dispatch runs on.
            //
            // `boxValue` is the ONE box minter (§8.6: the box layout is
            // `{ vtable*, i64 rc, payload }`, the payload two words in) and it
            // publishes its mint in `lastBoxMint_` for #2865's reader; this
            // call happens inside a THUNK, so the mint is saved and restored
            // around it (the same discipline the other `boxValue` callers
            // use). The box carries the receiver's OWN itable — the
            // primitive's `itmap$prim$<T>` (whose slot is `bz$primcmp$<T>`,
            // #10477) or the value-builtin's `itmap$vb$<nm>` (whose slot is
            // `bz$vbcmpT$<nm>` / `bz$vbeqT$<nm>`, #10644) — the value's
            // §14.2 conformance to `IComparable<T>` / `IEquatable<T>`
            // (stdlib §2.8 / §2.5–§2.6), so the dispatch below reaches the
            // same implementation the compiler's own boxed-value interface
            // calls reach.
            llvm::Value* savedBoxMint = lastBoxMint_;
            lastBoxMint_ = nullptr;
            llvm::Value* box = boxValue(loadedThis, boxedRecvTy);
            lastBoxMint_ = savedBoxMint;
            // The gate above admitted only a receiver with a box vtable
            // (`boxVtableFor`), so `boxValue` minted a box here — a pointer,
            // the object the §13 dispatch runs on.
            callArgs.push_back(box);
            recvBoxToRelease = box;
        } else if (valueEnv) {
            llvm::AllocaInst* tmp = entryAlloca(thisLoadTy);
            builder_.CreateStore(loadedThis, tmp);
            callArgs.push_back(tmp);
        } else {
            callArgs.push_back(loadedThis);
        }
    }
    // fix #5208 (§27.6): bridge each parameter from the target's type to the
    // callee's. A box minted for an Object/interface parameter is a §28.3
    // unbound owned temporary; release it after the call exactly when the
    // callee provably does not retain the parameter (the same rule as an
    // ordinary call's argument, #2952) — otherwise leave it (never a double
    // free).
    std::vector<llvm::Value*> mrBoxesToRelease;
    for (std::size_t ui = 0; argIt != thunk->args().end(); ++argIt, ++ui) {
        llvm::Value* av = &*argIt;
        if (ui < mrParamPlan.size() &&
            mrParamPlan[ui].kind != MrSlotAdapt::None) {
            const MrSlotPlan& sp = mrParamPlan[ui];
            av = applyMethodRefSlotAdapt(sp.kind, av, sp.from, sp.to);
            if (sp.kind == MrSlotAdapt::Box && av && !dynamicDispatch) {
                if (const auto* callee =
                        dynamic_cast<const ast::Member*>(ms->decl))
                    if (isCalleeParamNonEscaping(callee, ui))
                        mrBoxesToRelease.push_back(av);
            }
        }
        callArgs.push_back(av);
    }

    // §27.6 (#738): dispatch through the receiver's vtable/itable for a virtual
    // or interface method (mirrors emitMethodCall's dynamic path); otherwise call
    // the concrete origFn directly. callArgs[0] is the receiver.
    llvm::Value* dynFnPtr = nullptr;
    // fix #2766 (§4.6 / stdlib §9.6): state for the string-receiver arm below.
    bool strRecvPossible = false;
    llvm::BasicBlock* dispEndBB = nullptr;
    llvm::BasicBlock* strDispEnd = nullptr;
    llvm::BasicBlock* strNeBB = nullptr;
    llvm::Value* strDispVal = nullptr;
    if (dynamicDispatch && !callArgs.empty() &&
        callArgs[0]->getType()->isPointerTy()) {
        llvm::Value* recv = callArgs[0];
        // fix #2766 / §4.6 / stdlib §9.6: the SAME defect #2752 fixed in
        // emitMethodCall's interface arm, at the METHOD-GROUP site. stdlib §9.6
        // declares
        //   `public class String: IEnumerable<char>, IComparable<string>,
        //    IEquatable<string>`
        // so `var eq: IEquatable<string> := s;` is a legal conversion — but a
        // §4.6 string is a runtime-managed REFERENCE, and the slot holds a bare
        // `bz_string*` whose word 0 is `char* data`, NOT a vtable (see
        // bezel_runtime.h's bz_obj_is_string contract, §8.6/§12.7 #417). The
        // itmap load at vptr[1] below therefore reads `data + 8` — 8 bytes past
        // the payload — and SIGSEGVs (exit 139 on the plain oracle; ASan reports
        // a global-/heap-buffer-overflow "in thunk$0").
        //
        // ⚠ THE FIX BELONGS HERE, IN THE THUNK BODY, NOT AT THE MINT SITE.
        // Thunks are cached in methodThunks_ keyed {ms, extRef} and the body is
        // receiver-independent, so a decision taken where the thunk is minted
        // would be wrong for every other receiver reusing the cached thunk.
        // Measured, not assumed: a program forming `IEquatable<string>` method
        // groups over a user class AND over a string AND an `IEquatable<Object>`
        // group emits exactly ONE `thunk$0`; likewise one thunk serves both
        // `IComparable<int>` (boxed primitive) and `IComparable<string>`. The
        // discrimination must therefore be a RUN-TIME test, which is what this is.
        //
        // ⚠ REACHABILITY ARGUMENT, RE-ESTABLISHED FOR THIS SITE (#2766 requires
        // this rather than copying #2752's diamond on faith). bz_obj_is_string is
        // a whitelist NEGATION (bezel_runtime_refcounting.cpp): it answers
        // "string" for ANY pointer whose word 0 is absent from bz$vtable$table,
        // and that table omits several vtable kinds — bz_array_t (no vtable word
        // at all), bz_lazy_vtable (every lazy LINQ pipeline), the iterator /
        // async-frame / collection-adapter vtables. So the question is NOT "does
        // the receiver's type declare the interface?" (`Object` admits anything,
        // so that question has no force) but: can a value with an unregistered
        // word 0 reach THIS site, and did it previously dispatch CORRECTLY here?
        //   * It CAN reach here, only through the IEquatable<Object> /
        //     IComparable<Object> acceptance (#2765).
        //   * It does NOT dispatch correctly today: both shapes were probed on
        //     this exact method-group path and both already crash INSIDE thunk$0
        //     before this change — `Array<int>` through `IEquatable<Object>` is a
        //     heap-buffer-overflow, and a `.Where(...)` lazy pipeline is a null
        //     deref (bz_lazy_vtable's word 1 is not an itmap).
        // So no previously correct program becomes incorrect. The shapes that DO
        // dispatch correctly today — a user/imported class declaring the
        // interface, and a boxed primitive/value-builtin — all have REGISTERED
        // vtables, so bz_obj_is_string answers "not a string" for them and they
        // keep taking the itable path unchanged (probed: both still return their
        // pre-change values).
        //
        // The static gate below only decides whether to EMIT the tests; it is
        // deliberately as narrow as #2752's (the interface arm of exactly
        // IEquatable.Equals / IComparable.CompareTo). It never fires on the
        // VTABLE arm and never on a wider interface such as IEnumerable, where an
        // unregistered-vtable receiver genuinely does dispatch correctly today
        // and a false positive would be a real regression.
        strRecvPossible =
            ifaceIt != ifaceMethodIndex_.end() && ms->parent &&
            callArgs.size() == 2 && callArgs[1] &&
            callArgs[1]->getType()->isPointerTy() && !retTy->isVoidTy() &&
            ((ms->parent->name == "IEquatable"  && ms->name == "Equals") ||
             (ms->parent->name == "IComparable" && ms->name == "CompareTo")) &&
            descArray_.count(ms->parent) != 0;
        if (strRecvPossible) {
            bool isEqualsMethod = ms->name == "Equals";
            auto* strDispBB =
                llvm::BasicBlock::Create(llvm_, "thunk.str", thunk);
            auto* objDispBB =
                llvm::BasicBlock::Create(llvm_, "thunk.obj", thunk);
            auto* mixedBB =
                llvm::BasicBlock::Create(llvm_, "thunk.mixed", thunk);
            dispEndBB = llvm::BasicBlock::Create(llvm_, "thunk.dend", thunk);
            strNeBB = llvm::BasicBlock::Create(
                llvm_, isEqualsMethod ? "thunk.strne" : "thunk.strtrap", thunk);
            auto* isStrFn =
                runtime_.declare("bz_obj_is_string", i32(), {ptrTy(), ptrTy()});
            // BOTH operands are tested, not just the receiver — the lesson
            // #2752 needed two rounds to learn. emitStringEq / emitStringOrdCmp
            // dereference `l` AND `r` as bz_string (loadStringLen reads offset
            // 8, loadStringData offset 0), so a receiver-only guard would read a
            // non-string ARGUMENT's vtable pointer as `char* data` and answer
            // from whatever bytes follow it — a silent wrong answer, no crash.
            // That argument is reachable here: one cached thunk serves
            // IEquatable<Object> too, where the argument is statically `Object`
            // and need not be a string. For IEquatable<string> /
            // IComparable<string> the argument is statically `string`, so the
            // extra test always passes and behaviour is unchanged.
            llvm::Value* rIsStr = builder_.CreateICmpNE(
                builder_.CreateCall(isStrFn, {recv, vtableTablePtr()},
                                    "thunk.risstr"),
                builder_.getInt32(0));
            llvm::Value* aIsStr = builder_.CreateICmpNE(
                builder_.CreateCall(isStrFn, {callArgs[1], vtableTablePtr()},
                                    "thunk.aisstr"),
                builder_.getInt32(0));
            builder_.CreateCondBr(
                builder_.CreateAnd(rIsStr, aIsStr, "thunk.bothstr"),
                strDispBB, mixedBB);
            builder_.SetInsertPoint(mixedBB);
            builder_.CreateCondBr(rIsStr, strNeBB, objDispBB);
            builder_.SetInsertPoint(strNeBB);
            if (isEqualsMethod) {
                // §9.6 answers a string-vs-non-string comparison directly:
                //   public pure override method Equals(other: Object?): bool;
                //     // content-based, not reference-based
                // so the answer is FALSE. Neither operand is dereferenced, and
                // the PHI below supplies the `false`.
            } else {
                // CompareTo: §9.6 declares only
                //   public pure method CompareTo(other: string): int  // ordinal
                // and spec §4.6 confines ordinal comparison to string operands,
                // so there is NO ordering to return and inventing one would be a
                // silent fabrication. Falling through to the itable path is not
                // a "loud failure" either — bz_itable_lookup would scan the
                // string payload as an itmap and then call through itab[k], an
                // indirect call through arbitrary memory. Trap instead: one
                // block, invents no ordering, strictly defined. Reachable only
                // through the IComparable<Object> acceptance (#2765); for
                // IComparable<string> the argument is statically a string, so
                // this arm is dead there.
                builder_.CreateCall(
                    runtime_.declare("abort", llvm::Type::getVoidTy(llvm_), {}), {});
            }
            builder_.CreateBr(dispEndBB);
            // Both operands are strings: §9.6 content equality / ordinal
            // comparison. emitStringEq is null-safe on both operands;
            // emitStringOrdCmp requires non-null, which §4.6 guarantees for an
            // ordering operand ("Ordering requires non-nullable operands").
            builder_.SetInsertPoint(strDispBB);
            if (isEqualsMethod) {
                strDispVal = emitStringEq(recv, callArgs[1]);
            } else if (llvm::Value* c = emitStringOrdCmp(recv, callArgs[1])) {
                strDispVal = c->getType()->isIntegerTy(32)
                    ? c
                    : builder_.CreateTrunc(c, i32(), "thunk.str.cmp");
            }
            // Match the dispatched slot's return type so the merge PHI is
            // well-typed (Equals → i1, CompareTo → i32).
            if (strDispVal && strDispVal->getType() != retTy &&
                strDispVal->getType()->isIntegerTy() && retTy->isIntegerTy())
                strDispVal = builder_.CreateZExtOrTrunc(strDispVal, retTy,
                                                        "thunk.str.ret");
            // The intrinsics can emit their own blocks, so the PHI's incoming
            // block is wherever the builder ended up, not strDispBB.
            strDispEnd = builder_.GetInsertBlock();
            builder_.CreateBr(dispEndBB);
            builder_.SetInsertPoint(objDispBB);
        }
        llvm::Value* vptr = builder_.CreateLoad(ptrTy(), recv);
        if (ifaceIt != ifaceMethodIndex_.end()) {
            // §13 itable: vptr[1] = itmap; bz_itable_lookup(itmap, td$I)[k].
            auto descIt = descArray_.find(ms->parent);
            if (descIt != descArray_.end()) {
                llvm::Value* itmapPtr = builder_.CreateLoad(
                    ptrTy(),
                    builder_.CreateGEP(ptrTy(), vptr, {builder_.getInt32(1)}));
                // fix #10800 (§27.6 / §14.2 / §11.1 / §11.2, v0.363): the
                // INSTANTIATION's itab, not the shared one. §11.1: "A generic
                // interface may be listed at two or more instantiations …
                // §11.2's matching rule is applied once per obligation, each
                // under its own instantiation's substitution" — so each
                // instantiation has its OWN witness, in its OWN itab, and the
                // SHARED `td$I` entry holds only the FIRST one's. The CALL
                // selects the instantiation's itab (the #5115 / #10112 /
                // #10457 arm in `emitMethodCall`), and §27.6 requires the
                // REFERENCE to resolve "the member resolved on the value
                // exactly as the call `v.Scaled()` is" — so the reference
                // selects the same one.
                //
                // `bz_itable_lookup_inst` falls back to the shared entry when
                // the runtime type does not list the interface at that
                // instantiation, so a receiver that does not is unaffected.
                llvm::GlobalVariable* instTd = nullptr;
                if (!mrefIfaceArgs.empty() &&
                    type_identity::ifaceInstArgsConcrete(mrefIfaceArgs))
                    instTd = ifaceInstItabKey(ms->parent, mrefIfaceArgs);
                llvm::Value* itab = nullptr;
                if (instTd) {
                    itab = variance_->emitItabLookup(itmapPtr, instTd,
                                                     descIt->second, ms->parent,
                                                     mrefIfaceArgs);
                } else {
                    auto* lookupFn = runtime_.declare("bz_itable_lookup", ptrTy(),
                                                      {ptrTy(), ptrTy()});
                    itab = builder_.CreateCall(
                        lookupFn, {itmapPtr, descIt->second}, "thunk.itab");
                }
                dynFnPtr = builder_.CreateLoad(
                    ptrTy(),
                    builder_.CreateGEP(
                        ptrTy(), itab,
                        {builder_.getInt32(ifaceIt->second)}),
                    "thunk.ifn");
            }
        } else {
            // §8.6/§9.6 vtable: virtuals base at slot 6 (kVirtualMethodsBase;
            // [3]=ToString [4]=Equals [5]=GetHashCode). vtableSlot_ is absolute.
            dynFnPtr = builder_.CreateLoad(
                ptrTy(),
                builder_.CreateGEP(ptrTy(), vptr,
                                   {builder_.getInt32(vtSlotIt->second)}),
                "thunk.vfn");
        }
    }
    llvm::Value* result =
        dynFnPtr ? builder_.CreateCall(methTy, dynFnPtr, callArgs)
                 : builder_.CreateCall(origFn, callArgs);
    // fix #2766: merge the string-receiver arm back in. Only reached when the
    // diamond above was emitted.
    if (strRecvPossible && strDispVal && strDispEnd && strNeBB && dispEndBB &&
        strDispVal->getType() == result->getType()) {
        llvm::BasicBlock* objDispEnd = builder_.GetInsertBlock();
        builder_.CreateBr(dispEndBB);
        builder_.SetInsertPoint(dispEndBB);
        auto* phi = builder_.CreatePHI(result->getType(), 3, "thunk.res");
        phi->addIncoming(strDispVal, strDispEnd);
        // §9.6 mixed-operand arm. For Equals this IS the answer — string vs
        // non-string is false, and getNullValue is `false` for the i1 return
        // type. For CompareTo the arm aborts before reaching here, so the
        // incoming value is unreachable and exists only to keep the PHI
        // well-formed.
        phi->addIncoming(llvm::Constant::getNullValue(result->getType()),
                         strNeBB);
        phi->addIncoming(result, objDispEnd);
        result = phi;
    } else if (strRecvPossible && dispEndBB) {
        // Defensive: an intrinsic returned null, or the arms disagreed on type
        // (neither should happen for the two gated signatures). Keep the CFG
        // well-formed by joining every arm and taking the dispatched result —
        // never leave a block without a terminator.
        llvm::BasicBlock* objDispEnd = builder_.GetInsertBlock();
        builder_.CreateBr(dispEndBB);
        if (strDispEnd && !terminatorOrNull(strDispEnd)) {
            builder_.SetInsertPoint(strDispEnd);
            builder_.CreateBr(dispEndBB);
        }
        builder_.SetInsertPoint(dispEndBB);
        auto* phi = builder_.CreatePHI(result->getType(), 3, "thunk.res");
        if (strDispEnd)
            phi->addIncoming(llvm::UndefValue::get(result->getType()),
                             strDispEnd);
        if (strNeBB)
            phi->addIncoming(llvm::Constant::getNullValue(result->getType()),
                             strNeBB);
        phi->addIncoming(result, objDispEnd);
        result = phi;
    }
    for (llvm::Value* b : mrBoxesToRelease) refs_->emitBoxRelease(b);  // #5208
    // fix #10477 / #10644 (§27.6 / §8.6 / §28.9, v0.361): the §8.6 box the
    // thunk minted for a PRIMITIVE or VALUE-BUILTIN receiver — an unbound
    // owned temporary, released when the call returns (the box never outlives
    // the thunk: the dispatch reads it and returns, and the boxed value's own
    // itable slot does not retain it).
    if (recvBoxToRelease) refs_->emitBoxRelease(recvBoxToRelease);
    if (retTy->isVoidTy()) builder_.CreateRetVoid();
    else {
        if (mrRetPlan.kind != MrSlotAdapt::None)  // fix #5208 (§27.6)
            result = applyMethodRefSlotAdapt(mrRetPlan.kind, result,
                                             mrRetPlan.from, mrRetPlan.to);
        builder_.CreateRet(result);
    }

    // Restore emitter state.
    currentFn_ = savedFn;
    currentThis_ = savedThis;
    locals_ = std::move(savedLocals); paramSlots_ = std::move(savedParams);
    refParams_ = std::move(savedRefParams);
    disposeStack_ = std::move(savedDisposeStack);
    pendingLambdaCells.restore();  // fix #8827
    loopStack_ = std::move(savedLoopStack);
    finallyStack_ = std::move(savedFinallyStack);          // #2281 / §31.2
    finallyBodyStack_ = std::move(savedFinallyBodies);     // #2281 / §29.7
    unwindTarget_ = savedUnwind; propagateBB_ = savedProp;
    currentCaughtExc_ = savedCaught; unwindScopeDepth_ = savedUnwindDepth;
    diverged_ = savedDiverged;
    if (savedBB) builder_.SetInsertPoint(savedBB);

    // #1170 / §24: cache the thunk so subsequent references to this method
    // (e.g. the `-=` matching an earlier `+=`) reuse the SAME fn pointer.
    methodThunks_[{ms, extRef, thunkSig, thunkRecvPrim, thunkRecvVb,
                    thunkIfaceInst}] = thunk;

    return buildMethodClosureCell(thunk, instMethod, receiverVal, kind);
}


// fix #2781 / §8.1 / §14.2: a method-group reference on an Object-typed
// receiver to one of Object's three universal instance members —
// `o.ToString`, `o.Equals`, `o.GetHashCode` — has no MethodSymbol bound
// (Object is a primitive; its virtuals are runtime intrinsics, the receiver's
// static interface admits anything, and sema deliberately leaves the
// MemberAccessExpr symbol null rather than synthesising one). The prior
// CG60 path returned nullptr for this shape, so the method-group reference
// degraded to the §27.5 #2434 zero-init: `var f := o.GetHashCode;` made
// `f` a null closure whose `f()` returned 0, and `var f := o.ToString;`
// inside an interpolation ICEd on a mistyped ICmp. Fix: mint a thunk
// closure here that mirrors lowerObjectToString / lowerObjectEquals /
// lowerObjectGetHashCode's diamond — null receiver → §8.3/§8.4/§8.5
// default; a bz_string* receiver (no vtable at word 0, §4.6) → the string
// intrinsic (+ retain for ToString per #2846, since lowerObjectToString's
// contract is +1); a class/box receiver → vtable[fixed slot] dispatch to
// the user override (if any) or the per-class default thunk minted by
// classToStringThunk / classEqualsThunk / classHashCodeThunk. The thunk's
// signature is `T(ptr env [, ptr other])` matching the §27.6 closure ABI;
// the env stores the BORROW of the receiver (cell does not own it, §28.3).
// `ma` is the MemberAccessExpr; the function does its own lowerExpr on
// `ma->target` to obtain the receiver value at the use site, then stores
// it in a fresh env block.
llvm::Value* Emitter::makeObjectMemberThunk(const ast::MemberAccessExpr& ma,
                                             std::string_view memberName) {
    if (!ma.target) return nullptr;
    // Identify the slot from the member name. The arity check is implicit
    // in the name (ToString/GetHashCode are nullary, Equals takes one arg)
    // and the only call site that lands here is the Object-receiver arm
    // of the CG60 path in LlvmBackend_Exprs.cpp — already gated on
    // memberName being one of the three and arity matching.
    unsigned fixedSlot = 0;
    llvm::Type* retTy = nullptr;
    bool takesOther = false;
    if (memberName == "ToString") {
        fixedSlot = kToStringSlot;
        retTy = ptrTy();     // §4.6 string pointer
    } else if (memberName == "Equals") {
        fixedSlot = kEqualsSlot;
        retTy = builder_.getInt1Ty();
        takesOther = true;
    } else if (memberName == "GetHashCode") {
        fixedSlot = kGetHashCodeSlot;
        retTy = i32();
    } else {
        return nullptr;
    }
    // Lower the receiver value at the use site (a fresh lowerExpr, just
    // like makeMethodThunk's caller does). The thunk captures the result
    // in its env so the call site does NOT need to pass it.
    llvm::Value* recvVal = lowerExpr(*ma.target);
    if (!recvVal || !recvVal->getType()->isPointerTy()) return nullptr;
    // Build the thunk's signature: retTy (ptr env [, ptr other]).
    std::vector<llvm::Type*> paramTys;
    paramTys.push_back(ptrTy());  // env
    if (takesOther) paramTys.push_back(ptrTy());  // other
    auto* thunkFnTy = llvm::FunctionType::get(retTy, paramTys, false);
    std::string thunkName = "objthunk$" +
        std::string(memberName) + "$" +
        std::to_string(synthSeq_.objThunk++);
    auto* thunk = llvm::Function::Create(
        thunkFnTy, llvm::Function::InternalLinkage, thunkName, module_.get());
    // Save emitter state (mirrors makeMethodThunk's preamble).
    llvm::Function* savedFn = currentFn_;
    llvm::Value* savedThis = currentThis_;
    llvm::BasicBlock* savedBB = builder_.GetInsertBlock();
    auto savedLocals = locals_;
    auto savedParams = paramSlots_;
    auto savedRefParams = refParams_;
    auto savedDisposeStack = disposeStack_;
    PendingLambdaCellsScope pendingLambdaCells(*this);  // fix #8827 (§27.5 / §28.3, v0.359)
    auto savedLoopStack = loopStack_;
    auto savedFinallyStack = finallyStack_;
    auto savedFinallyBodies = finallyBodyStack_;
    llvm::BasicBlock* savedUnwind = unwindTarget_;
    llvm::BasicBlock* savedProp = propagateBB_;
    llvm::Value* savedCaught = currentCaughtExc_;
    std::size_t savedUnwindDepth = unwindScopeDepth_;
    bool savedDiverged = diverged_;
    currentFn_ = thunk;
    currentThis_ = nullptr;
    locals_.clear(); paramSlots_.clear(); refParams_.clear();
    disposeStack_.clear(); loopStack_.clear();
    finallyStack_.clear(); finallyBodyStack_.clear();
    unwindTarget_ = nullptr; propagateBB_ = nullptr;
    currentCaughtExc_ = nullptr; unwindScopeDepth_ = 0; diverged_ = false;
    builder_.SetInsertPoint(
        llvm::BasicBlock::Create(llvm_, "entry", thunk));
    // Arg 0 is env — points to a heap block holding the receiver
    // (captured via buildMethodClosureCell below). Load it inside the
    // thunk since SSA values from the outer function are not in scope
    // here.
    auto argIt = thunk->args().begin();
    llvm::Value* envPtr = &*argIt++;
    llvm::Value* recvInThunk = builder_.CreateLoad(ptrTy(), envPtr,
                                                  "objthunk.recv");
    llvm::Value* otherArg = takesOther ? &*argIt++ : nullptr;
    // Build the diamond. Each arm produces a value of retTy. The three
    // arms must produce the same type for the PHI to be well-formed.
    auto* nullBB = llvm::BasicBlock::Create(
        llvm_, "objthunk.null", thunk);
    auto* liveBB = llvm::BasicBlock::Create(
        llvm_, "objthunk.live", thunk);
    auto* endBB = llvm::BasicBlock::Create(
        llvm_, "objthunk.end", thunk);
    llvm::Value* isNull = builder_.CreateICmpEQ(
        recvInThunk, llvm::ConstantPointerNull::get(ptrTy()),
        "objthunk.isnull");
    builder_.CreateCondBr(isNull, nullBB, liveBB);
    // null receiver → §8.3/§8.4/§8.5 default.
    builder_.SetInsertPoint(nullBB);
    llvm::Value* nullRes = nullptr;
    if (fixedSlot == kToStringSlot) {
        nullRes = lowerStringLiteral("\"null\"", false);
    } else if (fixedSlot == kEqualsSlot) {
        nullRes = builder_.CreateICmpEQ(
            recvInThunk, otherArg ? otherArg : recvInThunk,
            "objthunk.nulleq");
    } else {
        nullRes = builder_.getInt32(0);
    }
    llvm::BasicBlock* nullEnd = builder_.GetInsertBlock();
    builder_.CreateBr(endBB);
    // live: discriminate string vs vtable-bearing.
    builder_.SetInsertPoint(liveBB);
    auto* isStrFn = runtime_.declare("bz_obj_is_string",
                                     i32(), {ptrTy(), ptrTy()});
    llvm::Value* isStr = builder_.CreateCall(
        isStrFn, {recvInThunk, vtableTablePtr()}, "objthunk.isstr");
    auto* strBB = llvm::BasicBlock::Create(
        llvm_, "objthunk.str", thunk);
    auto* vtBB = llvm::BasicBlock::Create(
        llvm_, "objthunk.vt", thunk);
    builder_.CreateCondBr(
        builder_.CreateICmpNE(isStr, builder_.getInt32(0)),
        strBB, vtBB);
    // string receiver → content semantics (+ retain for ToString).
    builder_.SetInsertPoint(strBB);
    llvm::Value* strRes = nullptr;
    llvm::BasicBlock* strEnd = nullptr;
    if (fixedSlot == kToStringSlot) {
        strRes = recvInThunk;
        refs_->emitStringRetain(strRes);
        builder_.CreateBr(endBB);
        strEnd = builder_.GetInsertBlock();
    } else if (fixedSlot == kEqualsSlot) {
        // §9.6: a string receiver equals another iff other is also a string
        // of equal content (the #9.6 `string.Equals(Object?)` overload).
        // The string arm splits into TWO sub-arms so the outer PHI receives
        // a distinct predecessor for each — content-equality vs always-false.
        // Both sub-arms unconditionally branch to endBB, and the outer PHI
        // (built below) receives four incoming entries (null, strEq, strNe,
        // vt) instead of the three the ToString / GetHashCode arms use.
        auto* strEqBB = llvm::BasicBlock::Create(
            llvm_, "objthunk.streq", thunk);
        auto* strNeBB = llvm::BasicBlock::Create(
            llvm_, "objthunk.strne", thunk);
        llvm::Value* otherIsStr = builder_.CreateCall(
            isStrFn, {otherArg, vtableTablePtr()}, "objthunk.oisstr");
        builder_.CreateCondBr(
            builder_.CreateICmpNE(otherIsStr, builder_.getInt32(0)),
            strEqBB, strNeBB);
        builder_.SetInsertPoint(strEqBB);
        llvm::Value* strEqRes = emitStringEq(recvInThunk, otherArg);
        // emitStringEq may emit its own basic blocks; capture the block the
        // intrinsic left the builder in as the predecessor of endBB.
        llvm::BasicBlock* strEqEnd = builder_.GetInsertBlock();
        builder_.CreateBr(endBB);
        builder_.SetInsertPoint(strNeBB);
        llvm::Value* strNeRes = builder_.getFalse();
        builder_.CreateBr(endBB);
        // Park the two string-arm PHI predecessors in a side vector; the
        // outer PHI below (built unconditionally for all three methods)
        // splices them in instead of the ToString/GetHashCode's single
        // strEnd when fixedSlot == kEqualsSlot.
        builder_.SetInsertPoint(endBB);
        auto* phi = builder_.CreatePHI(retTy, 4, "objthunk.res");
        phi->addIncoming(nullRes, nullEnd);
        phi->addIncoming(strEqRes, strEqEnd);
        phi->addIncoming(strNeRes, strNeBB);
        // vtEnd is filled in below by the vtable arm.
        llvm::PHINode* eqPhi = phi;
        // class/box receiver → dispatch vtable[fixed slot].
        builder_.SetInsertPoint(vtBB);
        llvm::Value* vptr = builder_.CreateLoad(ptrTy(), recvInThunk);
        llvm::Value* vtFn = builder_.CreateLoad(
            ptrTy(),
            builder_.CreateGEP(ptrTy(), vptr,
                               {builder_.getInt32(fixedSlot)}),
            "objthunk.vfn");
        std::vector<llvm::Type*> vtParamTys{ptrTy()};
        if (takesOther) vtParamTys.push_back(ptrTy());
        auto* vtFnTy = llvm::FunctionType::get(retTy, vtParamTys, false);
        std::vector<llvm::Value*> vtCallArgs{recvInThunk};
        if (takesOther) vtCallArgs.push_back(otherArg);
        llvm::Value* vtRes = builder_.CreateCall(
            vtFnTy, vtFn, vtCallArgs, "objthunk.r");
        if (vtRes->getType() != retTy) {
            if (vtRes->getType()->isIntegerTy() && retTy->isIntegerTy())
                vtRes = builder_.CreateZExtOrTrunc(vtRes, retTy, "objthunk.z");
        }
        llvm::BasicBlock* vtEnd = builder_.GetInsertBlock();
        builder_.CreateBr(endBB);
        // Now the vtable arm has its terminator; the endBB block was created
        // earlier as a forward declaration but has no terminator yet — we are
        // currently in vtBB after the CreateBr above, and need to install a
        // terminator for endBB. The unified PHI was already built above; its
        // predecessor list is correct. Create a Ret directly from endBB to
        // close the function body.
        builder_.SetInsertPoint(endBB);
        eqPhi->addIncoming(vtRes, vtEnd);
        if (retTy->isVoidTy()) builder_.CreateRetVoid();
        else builder_.CreateRet(eqPhi);
        // Restore emitter state and return (the ToString/GetHashCode arms
        // fall through below with their own PHI + return).
        currentFn_ = savedFn;
        currentThis_ = savedThis;
        locals_ = std::move(savedLocals); paramSlots_ = std::move(savedParams);
        refParams_ = std::move(savedRefParams);
        disposeStack_ = std::move(savedDisposeStack);
        pendingLambdaCells.restore();  // fix #8827
        loopStack_ = std::move(savedLoopStack);
        finallyStack_ = std::move(savedFinallyStack);
        finallyBodyStack_ = std::move(savedFinallyBodies);
        unwindTarget_ = savedUnwind; propagateBB_ = savedProp;
        currentCaughtExc_ = savedCaught;
        unwindScopeDepth_ = savedUnwindDepth;
        diverged_ = savedDiverged;
        if (savedBB) builder_.SetInsertPoint(savedBB);
        return buildMethodClosureCell(thunk, /*instMethod=*/true,
                                      /*receiverVal=*/recvVal, FVK_FN_PLUS_RECV);
    } else {
        sema::TypeRef strTy;
        strTy.kind = sema::TypeRef::Kind::Primitive;
        strTy.primitive = sema::PrimitiveType::String;
        strRes = emitValueHashCode(recvInThunk, &strTy);
        if (strRes->getType()->isIntegerTy() &&
            !strRes->getType()->isIntegerTy(32))
            strRes = builder_.CreateZExtOrTrunc(
                strRes, i32(), "objthunk.hash");
        builder_.CreateBr(endBB);
        strEnd = builder_.GetInsertBlock();
    }
    // class/box receiver → dispatch vtable[fixed slot].
    builder_.SetInsertPoint(vtBB);
    llvm::Value* vptr = builder_.CreateLoad(ptrTy(), recvInThunk);
    llvm::Value* vtFn = builder_.CreateLoad(
        ptrTy(),
        builder_.CreateGEP(ptrTy(), vptr,
                           {builder_.getInt32(fixedSlot)}),
        "objthunk.vfn");
    // Build the vtable call type. The slot's callee signature is
    // `T(ptr this [, ptr other])` for classHashCodeThunk /
    // classEqualsThunk / classToStringThunk.
    std::vector<llvm::Type*> vtParamTys{ptrTy()};
    if (takesOther) vtParamTys.push_back(ptrTy());
    auto* vtFnTy = llvm::FunctionType::get(retTy, vtParamTys, false);
    std::vector<llvm::Value*> vtCallArgs{recvInThunk};
    if (takesOther) vtCallArgs.push_back(otherArg);
    llvm::Value* vtRes = builder_.CreateCall(
        vtFnTy, vtFn, vtCallArgs, "objthunk.r");
    if (vtRes->getType() != retTy) {
        if (vtRes->getType()->isIntegerTy() && retTy->isIntegerTy())
            vtRes = builder_.CreateZExtOrTrunc(vtRes, retTy, "objthunk.z");
    }
    llvm::BasicBlock* vtEnd = builder_.GetInsertBlock();
    builder_.CreateBr(endBB);
    // Merge the three arms with a retTy-keyed PHI.
    builder_.SetInsertPoint(endBB);
    auto* phi = builder_.CreatePHI(retTy, 3, "objthunk.res");
    phi->addIncoming(nullRes, nullEnd);
    phi->addIncoming(strRes, strEnd);
    phi->addIncoming(vtRes, vtEnd);
    if (retTy->isVoidTy()) builder_.CreateRetVoid();
    else builder_.CreateRet(phi);
    // Restore emitter state (mirrors makeMethodThunk's tail).
    currentFn_ = savedFn;
    currentThis_ = savedThis;
    locals_ = std::move(savedLocals); paramSlots_ = std::move(savedParams);
    refParams_ = std::move(savedRefParams);
    disposeStack_ = std::move(savedDisposeStack);
    pendingLambdaCells.restore();  // fix #8827
    loopStack_ = std::move(savedLoopStack);
    finallyStack_ = std::move(savedFinallyStack);
    finallyBodyStack_ = std::move(savedFinallyBodies);
    unwindTarget_ = savedUnwind; propagateBB_ = savedProp;
    currentCaughtExc_ = savedCaught;
    unwindScopeDepth_ = savedUnwindDepth;
    diverged_ = savedDiverged;
    if (savedBB) builder_.SetInsertPoint(savedBB);
    // Build the closure cell: { thunk, env, rc, envdtor, kind }. The env
    // holds the captured receiver (§28.3 borrow). instMethod=true so the
    // cell gets an env block; receiverVal is the SSA value of the
    // receiver at the use site, which buildMethodClosureCell copies into
    // the heap env block.
    return buildMethodClosureCell(thunk, /*instMethod=*/true,
                                  /*receiverVal=*/recvVal, FVK_FN_PLUS_RECV);
}

// §27.6 (v0.184, #1758): back a bare reference to a primitive-intrinsic static
// method (`int.Parse`, `char.IsDigit`, `double.IsNaN`, …) with a thunk closure.
// See the header declaration for the full contract. A primitive intrinsic has no
// MethodSymbol (it is name-recognized in sema/codegen), so makeMethodThunk cannot
// back it; the SIGSEGV of #1758 was the CG60 method-ref path returning nullptr
// for such a reference — a null fn pointer the lazy pipeline then invoked.
llvm::Value* Emitter::makePrimIntrinsicThunk(const ast::MemberAccessExpr& ma,
                                             const sema::TypeRef* fnTy) {
    if (!fnTy || fnTy->kind != sema::TypeRef::Kind::Function) return nullptr;
    auto* id = ma.target
        ? dynamic_cast<const ast::IdentifierExpr*>(ma.target.get()) : nullptr;
    if (!id) return nullptr;
    sema::PrimitiveType pt = sema::primitiveFromName(id->name);
    // §27.6 (v0.338, #5814): the built-in `Math` selectors reference through
    // tryLowerBuiltinClassCall; one thunk per type argument (identity key).
    const bool isMath = id->name == "Math";
    // fix #10693 (§27.6 / stdlib §2.5 / §2.6, v0.361): the CLASS-TYPED
    // `*ParseOrNull` family — `DateTime.ParseOrNull` / `Guid.ParseOrNull` /
    // `DateOnly.ParseOrNull` / `TimeOnly.ParseOrNull` — as a bare method
    // reference. Each forms `(string) -> T?` (§27.6: "A reference's formed
    // type is the callee's own signature read as a function type") and lowers
    // through tryLowerBuiltinClassCall — the SAME path the built-in class's
    // own CALL uses, so the reference and the call cannot disagree about
    // what the member computes.
    //
    // fix #10712 (§27.6 / stdlib §2.5 / §2.6, v0.361): the OTHER static
    // members of the same heads — `DateTime.Parse` / `Guid.Parse` /
    // `DateOnly.Parse` / `TimeOnly.Parse` (`(string) -> T`) and
    // `Guid.NewGuid` (`() -> Guid`) — form their formed types the same way
    // and lower through the SAME path. `NewGuid` is `Guid`'s alone (stdlib
    // §2.6); `Parse` is declared by all four heads (§2.5 / §2.6).
    const bool isClassValueStaticRef =
        (ma.member == "ParseOrNull" || ma.member == "Parse" ||
         (ma.member == "NewGuid" && id->name == "Guid")) &&
        (id->name == "DateTime" || id->name == "Guid" ||
         id->name == "DateOnly" || id->name == "TimeOnly");
    // fix #9028 (§8.1 / §8.4 / §11.7 / §22.12 / §27.6, v0.359): the INHERITED
    // static `Object.ReferenceEquals` named through a CLASS type name — `var f
    // := K.ReferenceEquals;`. §11.7: "`Object`'s static `ReferenceEquals`
    // (§8.1) is inherited by a static class as by every class", and §22.12
    // lets a derived type NAME it — so this is the ROOT's static, and the
    // comparison is the ROOT's: the receiver's type does not enter it
    // (§8.4: "compares object identity"). The ONE identity compare below
    // therefore serves both spellings — there is no second compare to keep in
    // step.
    const bool viaClassTypeName =
        pt == sema::PrimitiveType::None && !isMath &&
        isClassTypeNameRefEqualsRef(ma);
    if (viaClassTypeName) pt = sema::PrimitiveType::Object;
    if (pt == sema::PrimitiveType::None && !isMath && !isClassValueStaticRef)
        return nullptr;

    // fix #6295 item 1 (§14.2, §27.6, stdlib §2.2, v0.355): a `Math.Max<T>`
    // reference formed in a GENERIC BODY names the ENCLOSING type parameter,
    // and the thunk must be built at the CONCRETE substitution of that
    // parameter.
    //
    // WHAT THE DEFECT WAS. The thunk read the parameter's type UNRESOLVED:
    // `lowerTypeRef(V)` in the ERASED template body is the i32 placeholder,
    // and the synthetic call's arguments carried the placeholder type too, so
    // the comparison was emitted at the placeholder's width and SIGNEDNESS.
    // The thunk is CACHED under the type argument's identity key, and the
    // erased body and every specialization share that key — so the erased
    // thunk (built for `V`) was the one every instantiation called. MEASURED
    // with a sema-only admission (R37 lane C2-07; recorded in #7519): on that
    // tip, `F<uint>()`'s reference ordered `4000000000u` BELOW `3u` (a signed
    // i32 compare) and `F<decimal>()`'s reference compared the decimal
    // payload as a word (garbage).
    //
    // `resolveTypeParamRef` is THE ONE resolver of a bare type-parameter
    // reference through the active monomorphization binding (#567); it is
    // what the `Math` lowering's own unsigned/decimal predicates already
    // read. In the erased template body the binding is empty, so the
    // placeholder is kept there — and the CACHE KEY below is computed from
    // the SAME resolved type, so the erased thunk and a specialization's
    // thunk are DISTINCT entries and neither is handed to the other.
    auto resolvedParamTy = [&](std::size_t i) -> const sema::TypeRef* {
        if (i >= fnTy->funcParams.size()) return nullptr;
        return resolveTypeParamRef(fnTy->funcParams[i].type);
    };

    // fix #10607 (§27.6 / §5.1, v0.361): the FORMATION-SITE ADAPTER plan.
    // A built-in member reference formed at a slot that bridges a §5.1
    // conversion gets the same adapter the user-method path records (#5208):
    // the thunk's user-visible signature is the TARGET's, each parameter is
    // converted from the target's type to the callee's, and the result is
    // converted back. Without it the thunk keeps the CALLEE's own signature
    // and the caller hands the target's representation straight to it — the
    // #10607 reproducer: `double.IsNaN` at a `(float) -> bool` slot answered
    // `False` for `NaN`, because the float's bits were read as a double.
    //
    // The plan is read from the formation sema recorded for THIS reference
    // (`SemaContext::setMethodRefFormation`, the #5208 record). A reference
    // with no formation keeps the callee's own signature — the ordinary case.
    struct PrimSlotPlan {
        MrSlotAdapt kind = MrSlotAdapt::None;
        const sema::TypeRef* from = nullptr;  // the TARGET's type
        const sema::TypeRef* to = nullptr;    // the CALLEE's type
    };
    std::vector<PrimSlotPlan> primParamPlan;
    PrimSlotPlan primRetPlan;
    const sema::TypeRef* formationSrc = nullptr;
    const sema::TypeRef* formationTgt = nullptr;
    if (const auto* mf = ctx_.methodRefFormation(ma)) {
        formationSrc = mf->source;
        formationTgt = mf->target;
    }
    if (formationSrc && formationTgt &&
        formationSrc->kind == sema::TypeRef::Kind::Function &&
        formationTgt->kind == sema::TypeRef::Kind::Function &&
        formationSrc->funcParams.size() == formationTgt->funcParams.size() &&
        formationSrc->funcParams.size() == fnTy->funcParams.size()) {
        primParamPlan.resize(formationSrc->funcParams.size());
        for (std::size_t i = 0; i < formationSrc->funcParams.size(); ++i) {
            // A modifier slot is part of a function signature's identity
            // (§27.1) and is never bridged — sema refuses such a formation
            // before this point, so nothing to plan.
            if (!formationSrc->funcParams[i].modifier.empty() ||
                !formationTgt->funcParams[i].modifier.empty())
                continue;
            PrimSlotPlan sp;
            // The RESOLVED types (the active monomorphization's) — the same
            // reading the thunk's own signature takes (resolvedParamTy below),
            // so the value handed to the conversion and the value the thunk
            // declares have ONE type.
            sp.from = resolveTypeParamRef(formationTgt->funcParams[i].type);
            sp.to = resolveTypeParamRef(formationSrc->funcParams[i].type);
            sp.kind = classifyMethodRefSlot(sp.from, sp.to);
            if (sp.kind == MrSlotAdapt::None) continue;
            if (sp.kind == MrSlotAdapt::Unsupported ||
                sp.kind == MrSlotAdapt::Box) {
                ctx_.diagnostics().report(
                    Severity::Error, ma.span.begin,
                    "the built-in member reference `" +
                        std::string(ma.member) +
                        "` needs a conversion between its parameter/return "
                        "types and the target function type that this "
                        "compiler cannot yet bridge with a formation-site "
                        "adapter (\xC2\xA7""27.6 v0.361, \xC2\xA7""5.1; "
                        "fix #10607): it would pass a value of the wrong "
                        "representation; write a lambda that converts "
                        "explicitly");
                return nullptr;
            }
            primParamPlan[i] = sp;
        }
        // The RETURN slot: the callee's result becomes the target's result.
        primRetPlan.from = resolveTypeParamRef(formationSrc->funcReturn);
        primRetPlan.to = resolveTypeParamRef(formationTgt->funcReturn);
        primRetPlan.kind =
            classifyMethodRefSlot(primRetPlan.from, primRetPlan.to);
        if (primRetPlan.kind == MrSlotAdapt::Box ||
            primRetPlan.kind == MrSlotAdapt::Unsupported) {
            ctx_.diagnostics().report(
                Severity::Error, ma.span.begin,
                "the built-in member reference `" + std::string(ma.member) +
                    "` needs a conversion between its parameter/return types "
                    "and the target function type that this compiler cannot "
                    "yet bridge with a formation-site adapter (\xC2\xA7""27.6 "
                    "v0.361, \xC2\xA7""5.1; fix #10607): it would return a "
                    "value of the wrong representation; write a lambda that "
                    "converts explicitly");
            return nullptr;
        }
    }

    // Thunk signature: ret (ptr env, params…) — the closure ABI the LINQ
    // trampolines and the general function-value call site expect (fn(env, args)).
    // env is null for this static reference (no captures); the thunk ignores it.
    //
    // fix #10607: with a formation, the signature is the TARGET's (the
    // adapter is the function value — §27.6: "the adapter is the function
    // value: its formed type is the target's"), and each parameter is
    // converted to the callee's type inside the thunk.
    const sema::TypeRef* sigRetTy = formationTgt && formationTgt->funcReturn
        ? formationTgt->funcReturn
        : fnTy->funcReturn;
    llvm::Type* retTy = sigRetTy
        ? lowerTypeRef(resolveTypeParamRef(sigRetTy))
        : llvm::Type::getVoidTy(llvm_);
    std::vector<llvm::Type*> thunkParamTys;
    thunkParamTys.push_back(ptrTy());  // env (ignored)
    for (std::size_t i = 0; i < fnTy->funcParams.size(); ++i) {
        const sema::TypeRef* paramTy =
            (i < primParamPlan.size() &&
             primParamPlan[i].kind != MrSlotAdapt::None)
                ? primParamPlan[i].from   // the TARGET's type
                : resolvedParamTy(i);      // the callee's own type
        thunkParamTys.push_back(paramTy ? lowerTypeRef(paramTy) : ptrTy());
    }
    auto* thunkFnTy = llvm::FunctionType::get(retTy, thunkParamTys, false);

    // Reuse a cached thunk per (kind, member) so repeated references share ONE fn
    // pointer — a static reference is FVK_FN_ONLY, so §27.7.1 equality is by fn
    // alone (the #1170 stability reasoning applied to primitive intrinsics).
    std::pair<int, std::string> key{static_cast<int>(pt), std::string(ma.member)};
    // fix #10693 (§27.6 / stdlib §2.5 / §2.6, v0.361): the four CLASS-TYPED
    // `*ParseOrNull` heads share ONE `PrimitiveType::None` key slot, so the
    // head's own name joins the key — otherwise `DateTime.ParseOrNull` and
    // `Guid.ParseOrNull` would share a thunk and one would parse as the other.
    // fix #10712: the same key discipline covers `Parse` and `NewGuid` — the
    // head's name AND the member's name join the key, so `DateTime.Parse` and
    // `Guid.Parse` are two thunks and `Guid.Parse` and `Guid.ParseOrNull` are
    // two thunks.
    if (isClassValueStaticRef)
        key.second = std::string(id->name) + "$" + std::string(ma.member);
    if (isMath && !fnTy->funcParams.empty())
        key.second += "|" + type_identity::typeRefIdentityKey(resolvedParamTy(0));
    // fix #10607: a BRIDGED thunk is not the unbridged one — the target's
    // signature is part of the key, exactly as the user-method path keys its
    // thunk on the bridged signature (makeMethodThunk's `thunkSig`).
    if (formationTgt) {
        key.second += "|t:";
        for (const auto& p : formationTgt->funcParams)
            key.second += type_identity::typeRefIdentityKey(p.type) + ",";
        key.second += "->" + type_identity::typeRefIdentityKey(formationTgt->funcReturn);
    }
    if (auto cit = primIntrinsicThunks_.find(key);
        cit != primIntrinsicThunks_.end())
        return buildMethodClosureCell(cit->second, /*instMethod=*/false,
                                      /*receiverVal=*/nullptr, FVK_FN_ONLY);

    std::string thunkName = "primthunk$" + std::string(id->name) + "$" +
                            std::string(ma.member) + "$" +
                            std::to_string(synthSeq_.primThunk++);
    auto* thunk = llvm::Function::Create(
        thunkFnTy, llvm::Function::InternalLinkage, thunkName, module_.get());

    // Save emitter state (mirror makeMethodThunk; also snapshot finallyStack_).
    llvm::Function* savedFn = currentFn_;
    llvm::Value* savedThis = currentThis_;
    llvm::BasicBlock* savedBB = builder_.GetInsertBlock();
    auto savedLocals = locals_;
    auto savedParams = paramSlots_;
    auto savedRefParams = refParams_;
    auto savedDisposeStack = disposeStack_;
    PendingLambdaCellsScope pendingLambdaCells(*this);  // fix #8827 (§27.5 / §28.3, v0.359)
    auto savedLoopStack = loopStack_;
    auto savedFinallyStack = finallyStack_;
    llvm::BasicBlock* savedUnwind = unwindTarget_;
    llvm::BasicBlock* savedProp = propagateBB_;
    llvm::Value* savedCaught = currentCaughtExc_;
    std::size_t savedUnwindDepth = unwindScopeDepth_;
    bool savedDiverged = diverged_;

    currentFn_ = thunk;
    currentThis_ = nullptr;
    locals_.clear(); paramSlots_.clear(); refParams_.clear();
    disposeStack_.clear(); loopStack_.clear(); finallyStack_.clear();
    unwindTarget_ = nullptr; propagateBB_ = nullptr;
    currentCaughtExc_ = nullptr; unwindScopeDepth_ = 0; diverged_ = false;
    builder_.SetInsertPoint(llvm::BasicBlock::Create(llvm_, "entry", thunk));

    // Build a synthetic `Type.Member(args…)` call whose arguments lower to the
    // thunk's incoming parameters, then lower it through the SAME intrinsic path a
    // direct call uses (tryLowerPrimitiveStaticCall). This reuses every primitive-
    // static member's existing lowering — no per-member thunk emitter. The
    // synthetic nodes reuse the original source-backed string_views (id->name,
    // ma.member); the tree is owned by primIntrinsicSynthCalls_ so the exprType
    // set on each arg node below never outlives its key.
    auto synthCall = std::make_unique<ast::CallExpr>();
    {
        auto synthTargetId = std::make_unique<ast::IdentifierExpr>();
        // fix #9028: the class-type-name spelling lowers through the ROOT's
        // identity compare, so the synthetic call spells the ROOT (`Object`) —
        // the ONE lowering, not a second identity compare to keep in step.
        synthTargetId->name = viaClassTypeName ? std::string_view("Object")
                                                : id->name;
        auto synthCallee = std::make_unique<ast::MemberAccessExpr>();
        synthCallee->target = std::move(synthTargetId);
        synthCallee->member = ma.member;
        synthCall->callee = std::move(synthCallee);
    }
    std::vector<const ast::Expr*> synthArgs;
    for (std::size_t i = 0; i < fnTy->funcParams.size(); ++i) {
        ast::CallArgument arg;
        auto argExpr = std::make_unique<ast::IdentifierExpr>();
        argExpr->name = ma.member;  // unused; the value comes from the override
        // Thunk arg 0 is env; user params start at 1.
        //
        // fix #10607: with a formation-site adapter, the thunk's incoming
        // parameter carries the TARGET's type and the callee wants its own —
        // convert here, before the intrinsic lowering consumes the value.
        llvm::Value* incoming = thunk->getArg(static_cast<unsigned>(i) + 1);
        if (i < primParamPlan.size() &&
            primParamPlan[i].kind != MrSlotAdapt::None) {
            const PrimSlotPlan& sp = primParamPlan[i];
            incoming = applyMethodRefSlotAdapt(sp.kind, incoming, sp.from,
                                               sp.to);
        }
        pinExprValue(argExpr.get(), incoming);
        // Some intrinsic handlers (numeric Parse) inspect the arg's exprType to
        // select the string-parse branch — give the synthetic arg its param type.
        //
        // fix #6295 item 1: the type is the RESOLVED one (the active
        // monomorphization's), so the `Math` lowering's own predicates — the
        // unsigned-ordering test, the decimal test, the string test and the
        // `CompareTo` lookup — read the CONCRETE type of the substitution and
        // not the erased type parameter. (An unresolved `V` reaches none of
        // them: the unsigned test reads a Primitive and finds none, so the
        // comparison was emitted SIGNED.)
        const sema::TypeRef* argTy = resolvedParamTy(i);
        if (argTy)
            ctx_.setExprType(argExpr.get(), const_cast<sema::TypeRef*>(argTy));
        synthArgs.push_back(argExpr.get());
        arg.value = std::move(argExpr);
        synthCall->args.push_back(std::move(arg));
    }
    // The call has the type a written one has: `Math.Min` orders by it.
    if (fnTy->funcReturn)
        ctx_.setExprType(synthCall.get(), const_cast<sema::TypeRef*>(
                                              resolveTypeParamRef(fnTy->funcReturn)));

    llvm::Value* result = (isMath || isClassValueStaticRef)
        ? tryLowerBuiltinClassCall(*synthCall)
        : tryLowerPrimitiveStaticCall(*synthCall);

    // Drop the per-arg value overrides now that the body is emitted; keep the
    // tree (and its exprType keys) alive by parking it in the owner vector.
    for (const ast::Expr* a : synthArgs) exprValueOverride_.erase(a);
    primIntrinsicSynthCalls_.push_back(std::move(synthCall));

    if (!result && !retTy->isVoidTy()) result = llvm::PoisonValue::get(retTy);
    // fix #10607 (§27.6): the RETURN slot of a formation-site adapter — the
    // callee's result becomes the target's result.
    if (result && primRetPlan.kind != MrSlotAdapt::None)
        result = applyMethodRefSlotAdapt(primRetPlan.kind, result,
                                         primRetPlan.from, primRetPlan.to);
    if (retTy->isVoidTy()) builder_.CreateRetVoid();
    else builder_.CreateRet(result);

    // Restore emitter state.
    currentFn_ = savedFn;
    currentThis_ = savedThis;
    locals_ = std::move(savedLocals); paramSlots_ = std::move(savedParams);
    refParams_ = std::move(savedRefParams);
    disposeStack_ = std::move(savedDisposeStack);
    pendingLambdaCells.restore();  // fix #8827
    loopStack_ = std::move(savedLoopStack);
    finallyStack_ = std::move(savedFinallyStack);
    unwindTarget_ = savedUnwind; propagateBB_ = savedProp;
    currentCaughtExc_ = savedCaught; unwindScopeDepth_ = savedUnwindDepth;
    diverged_ = savedDiverged;
    if (savedBB) builder_.SetInsertPoint(savedBB);

    primIntrinsicThunks_[key] = thunk;
    return buildMethodClosureCell(thunk, /*instMethod=*/false,
                                  /*receiverVal=*/nullptr, FVK_FN_ONLY);
}

// §27.6 (v0.184, #1758): see the header declaration. Recognizes the bare
// primitive-intrinsic method-reference VALUE shape that makePrimIntrinsicThunk
// backs with a fresh +1 closure cell — kept in one place so every producer/
// consumer site agrees on the recognized set.
bool Emitter::isPrimIntrinsicMethodRef(const ast::Expr* e) const {
    auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(e);
    if (!ma || !ma->target) return false;
    if (ctx_.exprSymbol(*e)) return false;          // a real MethodSymbol ref
    const sema::TypeRef* t = ctx_.exprType(*e);      // sema typed it as a value
    if (!t || t->kind != sema::TypeRef::Kind::Function) return false;
    auto* id = dynamic_cast<const ast::IdentifierExpr*>(ma->target.get());
    if (!id) return false;
    // §27.6 (v0.338, #5814): `Math.Max<T>` / `Min<T>` / `Clamp<T>` formed
    // with their type-argument list — typed by sema's built-in Math arm as a
    // function value — is backed by the same thunk (no MethodSymbol).
    if (id->name == "Math")
        return ma->member == "Min" || ma->member == "Max" ||
               ma->member == "Clamp" || ma->member == "Abs";
    // fix #10693 (§27.6 / stdlib §2.5 / §2.6, v0.361): the CLASS-TYPED
    // `*ParseOrNull` family as a bare method reference —
    // `DateTime.ParseOrNull` / `Guid.ParseOrNull` / `DateOnly.ParseOrNull` /
    // `TimeOnly.ParseOrNull`. Sema types each of them as the FUNCTION value
    // `(string) -> T?` (§27.6: "A reference's formed type is the callee's own
    // signature read as a function type"; stdlib §2.5 declares
    // `ParseOrNull(s: string): DateTime?`), so the reference is backed by the
    // same thunk the primitive intrinsics use — a fresh +1 closure cell over a
    // function that lowers the built-in's own call.
    //
    // fix #10712 (§27.6 / stdlib §2.5 / §2.6, v0.361): the same heads'
    // `Parse` members (`(string) -> T`) and `Guid.NewGuid` (`() -> Guid`)
    // form their formed types the same way and are backed by the same thunk.
    // `NewGuid` is `Guid`'s alone (stdlib §2.6).
    if (id->name == "DateTime" || id->name == "Guid" ||
        id->name == "DateOnly" || id->name == "TimeOnly")
        return ma->member == "ParseOrNull" || ma->member == "Parse" ||
               (ma->member == "NewGuid" && id->name == "Guid");
    if (sema::primitiveFromName(id->name) != sema::PrimitiveType::None)
        return true;
    // fix #9028 (§8.1 / §8.4 / §11.7 / §22.12 / §27.6, v0.359): the INHERITED
    // static `Object.ReferenceEquals` named through a CLASS type name —
    // `var f := K.ReferenceEquals;` — is the ROOT's static, so it lowers
    // through the SAME thunk as the root `Object.ReferenceEquals` reference
    // (makePrimIntrinsicThunk → the one identity compare). Sema already
    // types this shape as a `(Object?, Object?) -> bool` function value (the
    // callee's own signature — fix #9108, §8.1 / §8.4 / §27.6) and binds NO
    // MethodSymbol to it (the #8795 arm), so without this arm the
    // CG60 gate fell through to `ret nullptr`: the local's slot degraded to
    // zero behind #2434's warning and the call of it was a null-function
    // SEGV.
    return isClassTypeNameRefEqualsRef(*ma);
}

// fix #9028 (§8.1 / §8.4 / §11.7 / §22.12, v0.359): the SHARED discriminator
// for the class-type-name spelling of the inherited static
// `Object.ReferenceEquals` — `K.ReferenceEquals` as a method-group VALUE.
//
// §11.7: "`Object`'s static `ReferenceEquals` (§8.1) is inherited by a static
// class as by every class"; §22.12: "A static member declared on a base class
// is a member of every class derived from it ... and may be named through a
// derived type". The target must be a CLASS type name — §12: "If no base
// class is specified, the implicit base is `Object`" — and the member must be
// `ReferenceEquals`, the ONE static §8.1 declares.
//
// A record, an enum, a choice and an interface are NOT admitted: they reach
// `Object` by BOXING (§8.6) or not at all (§11.2), so §26.5 rule 2's "no
// member" answer is theirs — and fix #9021 gives them that diagnostic
// (sema), so this predicate does not widen the admission.
bool Emitter::isClassTypeNameRefEqualsRef(
        const ast::MemberAccessExpr& ma) const {
    if (ma.member != "ReferenceEquals") return false;
    auto* id = dynamic_cast<const ast::IdentifierExpr*>(ma.target.get());
    if (!id) return false;
    // The TARGET's symbol is the type it names — the same binding the #8795
    // CALL-form arm reads (LlvmBackend_Calls2.cpp's tryLowerPrimitiveStaticCall
    // #8795 arm), so the two spellings agree on WHAT is admitted.
    auto* ts = dynamic_cast<sema::TypeSymbol*>(ctx_.exprSymbol(*id));
    if (ts) return ts->kind == ast::TypeDeclKind::Class;
    // fix #9021 (§2.7 rule 1 / §27.8, v0.359): a type ALIAS names the same
    // type (§27.8: an alias "see[s] through to the aliased type for
    // identity, equality, method dispatch, and overload resolution"), so the
    // inherited static it names is the ROOT's (§11.7 / §22.12) — the READ
    // form of the alias spelling is the READ form of the class-type-name
    // spelling.
    if (auto* aliasSym =
            dynamic_cast<sema::TypeAliasSymbol*>(ctx_.exprSymbol(*id))) {
        if (sema::TypeSymbol* aliased =
                sema::resolveAliasToTypeSymbol(ctx_, aliasSym))
            return aliased->kind == ast::TypeDeclKind::Class;
    }
    return false;
}

// fix #2781 (§8.1 / §14.2 / §27.6): mirror of isPrimIntrinsicMethodRef for
// the Object-receiver path. Recognizes `var f := o.ToString;` /
// `o.Equals` / `o.GetHashCode;` (o: Object). The CG60 gate that produced
// the closure cell sets exprType to Function and exprSymbol to null (no
// MethodSymbol exists for the universal Object members — they live in the
// fixed vtable slots 3/4/5 and are dispatched structurally by codegen), so
// both conditions are necessary, but they are not jointly sufficient — the
// same shape with a different member name (e.g. `o.EqualsOrWhatever`)
// should NOT be eligible, because the CG60 producer skipped it.
bool Emitter::isObjectMemberMethodRef(const ast::Expr* e) const {
    auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(e);
    if (!ma || !ma->target) return false;
    if (ctx_.exprSymbol(*e)) return false;          // a real MethodSymbol ref
    // fix #4578 (§8.1 / §27.6 / §28.9, v0.306): do NOT require the reference's
    // own exprType to be Function. Unlike every sibling arm of
    // `isPlusOneClosureProducer`, the Function type on THIS shape is written by
    // CG60 ITSELF (LlvmBackend_Exprs.cpp — `ctx_.setExprType(&e, fnTy)`), at
    // lowering time: sema deliberately leaves the bare reference untyped so the
    // §27.7 "cannot call a value of type `string`" reject cannot fire on it
    // (ExprTypecheck_Calls.cpp, the CG27c Object carve-out). So the predicate
    // answered FALSE for the entire pre-lowering pass and TRUE afterwards — and
    // `collectClosureReleaseEligible` (LlvmBackend_Setup.cpp), which runs at
    // function ENTRY, is a pre-lowering consumer. `var f := o.GetHashCode;`
    // therefore never entered `closureReleaseEligible_`, no scope-end
    // `bz_closure_release` was armed, and the cell minted by
    // `makeObjectMemberThunk` leaked on every reference (measured: 48 B cell +
    // 8 B env per reference; the IR carried zero `bz_closure_release`). A null
    // type is now admitted; a type that is PRESENT but not Function is still
    // declined, which keeps the call-position spelling `o.ToString()` out (sema
    // types that MA `string` via the `&ma == calleeOfCallCtx_` arm). The
    // remaining three checks are exactly CG60's own gate, so eligibility still
    // tracks the producer that minted the cell.
    const sema::TypeRef* t = ctx_.exprType(*e);      // sema/CG60 typed it
    if (t && t->kind != sema::TypeRef::Kind::Function) return false;
    // CG60 patches the receiver's type checks (Object primitive); we do the
    // same check on the side that asks whether the producer ran.
    const sema::TypeRef* recvTy = ctx_.exprType(*ma->target);
    if (!recvTy || recvTy->kind != sema::TypeRef::Kind::Primitive ||
        recvTy->primitive != sema::PrimitiveType::Object) return false;
    auto m = ma->member;
    return m == "ToString" || m == "Equals" || m == "GetHashCode";
}

// §27.7.1 (#1544): classify the equality kind of a method-reference function
// value. The runtime cannot tell a class receiver (which must match by fn +
// receiver across separate evaluations) from a record receiver (which must NOT,
// having no identity), so the kind is tagged at the cell and dispatched on by
// bz_closure_value_equals / bz_closure_same.
FnValKind Emitter::closureKindForMethod(sema::MethodSymbol* ms,
                                                 bool extRef) {
    // Static, or an UNBOUND extension reference (receiver is the function's
    // first parameter, never captured in env): no receiver to match — same fn.
    if (symbol_queries::isStaticMethod(ms) || extRef) return FVK_FN_ONLY;
    // Bound extension reference: classify by the extension's TARGET type kind.
    if (isExtensionMethod(ms)) {
        if (ms->extensionDecl && ms->extensionDecl->targetType) {
            const sema::TypeRef* rt =
                ctx_.resolvedType(*ms->extensionDecl->targetType);
            // A built-in class has no declaration in a type position, and a
            // built-in value type's symbol reads `Class` (#10910).
            if (sema::isDeclarationlessBuiltinClassType(rt))
                return FVK_FN_PLUS_RECV;
            if (rt && rt->kind == sema::TypeRef::Kind::Named &&
                rt->declaration && !rt->declaration->isValueBuiltin) {
                auto k = rt->declaration->kind;
                if (k == ast::TypeDeclKind::Class ||
                    k == ast::TypeDeclKind::Interface)
                    return FVK_FN_PLUS_RECV;
            }
        }
        // record / enum / primitive extension receiver — value-shaped: no
        // identity; two separate evaluations hold distinct copies.
        return FVK_REF_IDENTITY;
    }
    // Regular instance method: classify by the declaring type's kind.
    if (ms->parent) {
        auto k = ms->parent->kind;
        if (k == ast::TypeDeclKind::Class ||
            k == ast::TypeDeclKind::Interface)
            return FVK_FN_PLUS_RECV;
    }
    // record / enum instance receiver — value-shaped: equals only itself.
    return FVK_REF_IDENTITY;
}

// fix #6057 (§27.6 / §28.9, v0.338): see `methodRefRetainsBoxReceiver`.
llvm::Function* Emitter::boxReceiverEnvdtor() {
    if (boxReceiverEnvdtorFn_) return boxReceiverEnvdtorFn_;
    auto* voidTy = llvm::Type::getVoidTy(llvm_);
    auto* fnTy = llvm::FunctionType::get(voidTy, {ptrTy()}, /*isVarArg=*/false);
    auto* fn = llvm::Function::Create(fnTy, llvm::Function::InternalLinkage,
                                      "bz$mref$boxrecv$envdtor", module_.get());
    llvm::IRBuilder<> b(llvm::BasicBlock::Create(llvm_, "entry", fn));
    llvm::Value* box = b.CreateLoad(ptrTy(), fn->getArg(0), "box");
    b.CreateCall(runtime_.declare("bz_box_release", voidTy, {ptrTy()}), {box});
    b.CreateRetVoid();
    boxReceiverEnvdtorFn_ = fn;
    return fn;
}

llvm::Value* Emitter::buildMethodClosureCell(llvm::Function* thunk,
                                             bool instMethod,
                                             llvm::Value* receiverVal,
                                             FnValKind kind) {
    // Build closure cell { thunk_ptr, env_ptr, rc, envdtor, kind }.
    // #422 / #672 / §27.6 / §28.9 / §27.7.1 (#1544): a method reference is a
    // runtime-managed function value backed by the same closure cell as a lambda
    // (40 bytes: rc at off 16, envdtor at off 24, kind at off 32). The env is
    // null for a static method, or an 8-byte block holding the receiver (a
    // BORROW of the receiver, §28.3 — the cell does not own it). bz_closure_
    // release frees the cell + env block, never the receiver. envdtor is null
    // (foundation: the env for a method thunk holds a borrow and needs no typed
    // disposal). kind tags the §27.7.1 equality rule (set below).
    // For a primitive/enum extension receiver the env block stores the raw value
    // bytes (≤ 8 bytes for all supported primitives).
    // #1170: a FRESH cell+env is built per reference (the thunk fn is shared via
    // the cache), so each reference still has its own rc/lifetime; equality is
    // by the cell's { fn, receiver-in-env } value (bz_event_remove_closure).
    uint64_t cellSz =
        module_->getDataLayout().getTypeAllocSize(runtimeTypes_.closureCellType());
    llvm::Value* closureObj = builder_.CreateCall(
        callocFn(), {builder_.getInt64(1), builder_.getInt64((int64_t)cellSz)});
    builder_.CreateStore(thunk, closureObj);
    // For instance methods: store a copy of the receiver in env.
    llvm::Value* envObj = llvm::ConstantPointerNull::get(ptrTy());
    if (instMethod && receiverVal) {
        // §26.1 / #457: size the env block to fit the actual receiver value.
        // For pointer/record receivers this is always 8 bytes (one ptr).
        // For primitive/enum receivers (e.g. i32) the data layout gives the
        // true size; allocate that many bytes so the store + load are safe.
        uint64_t envSz = module_->getDataLayout()
                             .getTypeStoreSize(receiverVal->getType())
                             .getFixedValue();
        if (envSz < 8) envSz = 8;  // minimum 8 for alignment
        envObj = builder_.CreateCall(
            callocFn(), {builder_.getInt64(1), builder_.getInt64((int64_t)envSz)});
        builder_.CreateStore(receiverVal, envObj);
    }
    builder_.CreateStore(
        envObj,
        builder_.CreateGEP(ptrTy(), closureObj, {builder_.getInt32(1)}));
    initClosureRc(closureObj);      // #422: producer's reference, rc := 1
    initClosureEnvdtor(closureObj); // #672: foundation null envdtor
    initClosureKind(closureObj, kind); // §27.7.1 (#1544): equality-rule tag
    initClosureObjectHeader(closureObj); // #5978: the Object view's header
    return closureObj;
}


// §27.6 (#756): a PROPERTY reference used in function-value position
// (`var f: () -> int := b.Count`) produces the getter as a function value —
// equivalent to `() => b.Count`. Build a closure { thunk_ptr, env } whose thunk
// loads the captured receiver from env and computes the property getter (the
// same getter the normal `b.Count` read would, dispatched virtually when the
// property is virtual/interface). Mirrors makeMethodThunk; the getter takes no
// user parameters. `recv` is a BORROW of the receiver (the cell does not own it).
llvm::Value* Emitter::makePropertyThunk(sema::PropertySymbol* ps,
                                        llvm::Value* receiverVal,
                                        const ast::MemberAccessExpr* ma) {
    if (!ps) return nullptr;
    // §27.7.1 (v0.180, #1544): reuse a cached thunk for this property so a
    // named property reference resolves to a STABLE fn pointer (the cell's fn
    // at offset 0) — the same #1170 reasoning makeMethodThunk applies below,
    // needed so two references to the SAME property on the SAME receiver
    // compare EQUAL under the general `=`/`<>` operator (bz_closure_value_
    // equals / §27.7.1 fourth bullet: "property references follow the
    // method-reference rule"). On a cache hit skip re-emitting the body (the
    // property's return type / generic substitution were already baked into
    // the compiled thunk on first emission) and go straight to building a
    // fresh closure cell with the current receiver.
    //
    // fix #5306 (§14.1 / §27.6 / §27.7.1, v0.313): "this property" means this
    // property AT THIS INSTANTIATION. The cache lookup therefore runs AFTER
    // the receiver's §14.1 substitution is installed below, and keys on it
    // (see PropertyThunkKey in LlvmBackend_impl.hpp): a thunk compiled for
    // `Holder<int>` (signature `i32 (ptr)`, body GEPs typed against
    // `class.Holder$spec0`) is never handed to a `Holder<string>` reference,
    // whose field types and offsets differ. Keyed by the symbol alone (the
    // pre-#5306 memo), the first instantiation's thunk served every later one
    // and returned a silently wrong value.
    // §27.7.1 (#1544): classify the equality kind once and thread it into
    // buildPropertyClosureCell on both paths (mirrors makeMethodThunk).
    FnValKind pkind = closureKindForProperty(ps, receiverVal);
    auto savedSubst = subst_.llvmTypes();
    auto savedSemaTy = subst_.semaTypes();

    // fix #5283 (§14.1 / §27.6, v0.313): install the receiver's generic
    // substitution BEFORE the thunk's result type is lowered — the thunk's
    // SIGNATURE (`thunkFnTy` below) and its BODY must agree, and both are
    // computed from this same `subst_`. Previously this block ran
    // ~130 lines BELOW the `retTy` computation, so at `retTy` time
    // `subst_` was still the CALLER's (empty in the reported repro's
    // non-generic `Main`) and `lowerType(pd->type)` on the property's declared
    // `T` missed the substitution lookup in `lowerTypeRef` (LlvmBackend_Layout
    // .cpp's no-declaration-Named arm), falling through to the bare-param
    // placeholder `i32()`. The body, emitted with the substitution correctly
    // installed, then loaded the real `class.Holder$spec0` field — a `ptr` at
    // `T = () -> int` (a function value is a closure-cell pointer, §27.6) —
    // and emitted `ret ptr %3` from a function declared `i32 (ptr)`:
    // "Function return type does not match operand type of return inst!"
    // (issue #5283). Any non-`i32`-shaped `T` reached this: `T = String`,
    // `T = bool`, `T = () -> int`, any class type.
    //
    // The block is hoisted verbatim (it reads only `ma` / `ps->parent` /
    // `ctx_`, never `thisVal` / `currentThis_` / the builder), and the
    // matching save moved with it so the restore at the end of this function
    // still sees the CALLER's maps. The receiver-shape block below
    // (#2501/#2281) is unaffected: it reads `receiverVal->getType()`, never
    // `subst_`.
    //
    // §14.1: for a generic class receiver, set up the generic substitution so a
    // getter body that reads a `T`-typed field uses the right struct layout.
    // (Mirror the computed-getter read path in LlvmBackend_Exprs.cpp.)
    if (ma && ma->target && ps->parent) {
        if (const sema::TypeRef* recvTy =
                memberSurfaceType(ctx_.exprType(*ma->target))) {
            if (recvTy->kind == sema::TypeRef::Kind::Named &&
                recvTy->declaration == ps->parent && !recvTy->genericArgs.empty()) {
                // fix #3143 (§14.1 / §2.5, v0.254): parameter names through the
                // one both-sources walk (and the `parent->decl` pre-guard
                // dropped with it), mirroring the read path in
                // LlvmBackend_Exprs.cpp this block is the mirror of.
                const std::vector<std::string_view> gpNames =
                    sema::genericParamNames(ps->parent);
                if (!gpNames.empty() &&
                    gpNames.size() == recvTy->genericArgs.size()) {
                    std::unordered_map<std::string_view, llvm::Type*> newSubst;
                    std::unordered_map<std::string_view, const sema::TypeRef*> newSema;
                    for (std::size_t gi = 0; gi < gpNames.size(); ++gi) {
                        newSubst[gpNames[gi]] =
                            lowerTypeRef(recvTy->genericArgs[gi]);
                        // fix-forward #5306 (§14.1, v0.313): compose the SEMA
                        // argument through the still-active OUTER map, as the
                        // method-call site does (#2192, LlvmBackend_Calls2.cpp).
                        // `resolveTypeParamRef` resolved only a BARE `U`; a
                        // nested `Holder<Box<U>>` inside `Read<U>` at `U = int`
                        // kept `Box<U>`, so the memo key below encoded the
                        // enclosing method's parameter instead of the owner's
                        // instantiation `Holder<Box<int>>`, and the reference
                        // formed there never equalled `hi.v` formed in `Main`
                        // (§27.7.1). The LLVM half already composed, since
                        // lowerTypeRef reads the outer `subst_`.
                        newSema[gpNames[gi]] = types_->substitute(
                            recvTy->genericArgs[gi], subst_.semaTypes());
                    }
                    subst_.unscopedWrite().llvmTypes = std::move(newSubst);
                    subst_.unscopedWrite().semaTypes = std::move(newSema);
                }
            }
        }
    }
    // fix #5316 (§14.1 / §27.6 / §12, v0.313): a property declared on a
    // generic BASE reached through a DERIVED receiver — `a.v` with `a: DI`
    // where `DI : Holder<int>`, or `this.v` inside such a class's own method
    // (sema gives `this` no exprType, `isThisOrBaseExpr`) — matches neither the
    // direct-receiver gate above (`recvTy->declaration == ps->parent`) nor, for
    // `this`, any receiver type at all, so NO substitution was installed and
    // the thunk's signature and body lowered against the erased `T -> i32`
    // placeholder: `DS : Holder<string>` formed `this.v` and read `""` for
    // `"z"`. Walk the base chain exactly as the inline read path does
    // (#3346/#3348, LlvmBackend_Exprs.cpp) and the implicit-`this` field path
    // does for the enclosing class (#989/#3347, implicitFieldAddr).
    if (ma && ma->target && ps->parent && !ps->parent->genericParams.empty()) {
        const sema::TypeRef* recvTy =
            memberSurfaceType(ctx_.exprType(*ma->target));
        sema::TypeRef synth;
        if (!recvTy && isThisOrBaseExpr(*ma->target)) {
            const sema::TypeSymbol* enclosingCls = nullptr;
            if (currentSpecMethodSymbol_ && currentSpecMethodSymbol_->parent)
                enclosingCls = currentSpecMethodSymbol_->parent;
            if (!enclosingCls && currentFn_) {
                for (const auto& [sym, fn] : methodFns_)
                    if (fn == currentFn_ && sym->parent) {
                        enclosingCls = sym->parent;
                        break;
                    }
                if (!enclosingCls)
                    if (auto* m = owningReturns_->methodOf(currentFn_))
                        enclosingCls = m->parent;
            }
            if (enclosingCls) {
                synth.kind = sema::TypeRef::Kind::Named;
                synth.declaration = const_cast<sema::TypeSymbol*>(enclosingCls);
                recvTy = &synth;
            }
        }
        if (recvTy && recvTy->kind == sema::TypeRef::Kind::Named &&
            recvTy->declaration && recvTy->declaration != ps->parent) {
            std::unordered_map<std::string_view, llvm::Type*> ancSubst;
            std::unordered_map<std::string_view, const sema::TypeRef*> ancSema;
            if (computeAncestorGenericSubst(recvTy, ps->parent, ancSubst,
                                            ancSema)) {
                subst_.unscopedWrite().llvmTypes = std::move(ancSubst);
                subst_.unscopedWrite().semaTypes = std::move(ancSema);
            }
        }
    }

    // fix #10907 (§14.2 / §27.6, v0.366): a property that HOLDS a function at the
    // receiver's instantiation is read, not referenced. The caller recognises
    // that only at a receiver of the declaring type itself (#5283); through a
    // class bound or a derived class it asks for a reference, whose call would
    // return the held function as the result. Refused rather than miscompiled. A
    // reference to such a property (`var g: () -> U := x.P` at a function type
    // `U`) has `() -> ` the property's type instead, and is formed.
    if (ma) {
        // SEAM-ACCESSOR: both sources of a property's declared type (#5283).
        const auto* decl = dynamic_cast<const ast::PropertyDecl*>(ps->decl);
        const sema::TypeRef* held = resolveTypeParamRef(
            decl && decl->type ? ctx_.resolvedType(*decl->type)
                               : ctx_.importedMemberType(ps));
        const sema::TypeRef* wanted =
            types_->substitute(ctx_.exprType(*ma), savedSemaTy);
        if (held && held->kind == sema::TypeRef::Kind::Function &&
            sema::typeRefEqual(wanted, held)) {
            subst_.unscopedWrite().llvmTypes = std::move(savedSubst);
            subst_.unscopedWrite().semaTypes = std::move(savedSemaTy);
            ctx_.diagnostics().report(
                Severity::Error, ma->span.begin,
                "reading the function-valued property `" +
                    std::string(ps->name) +
                    "` through a class bound or a derived class is not yet "
                    "supported (\xC2\xA7""14.2 / \xC2\xA7""23.1); read it "
                    "through a field or a method");
            return nullptr;
        }
    }

    // fix #5306: the per-instantiation memo lookup, under the substitution
    // just installed (see the note at the top of this function). The
    // receiver's LLVM type is part of the key because the body's `this`
    // reconstruction below branches on it (#2501). The substitution half is
    // the OWNER's instantiation only (fix-forward #5306, propertyThunkSubstKey):
    // when the block above did not run — `this.v` (`this` carries no
    // exprType) or a bare-name `v` (no MemberAccessExpr) inside a specialized
    // generic METHOD — the live map also binds the method's own parameters,
    // which must not split one property at one instantiation per method
    // instantiation and per site.
    PropertyThunkKey thunkKey{ps, receiverVal ? receiverVal->getType() : nullptr,
                              {}, {}};
    propertyThunkSubstKey(ps, std::get<2>(thunkKey), std::get<3>(thunkKey));
    if (auto cit = propertyThunks_.find(thunkKey);
        cit != propertyThunks_.end()) {
        subst_.unscopedWrite().llvmTypes = std::move(savedSubst);
        subst_.unscopedWrite().semaTypes = std::move(savedSemaTy);
        return buildPropertyClosureCell(cit->second, receiverVal, pkind);
    }

    auto* pd = dynamic_cast<const ast::PropertyDecl*>(ps->decl);
    // Result type = the property's value type. With the §14.1 substitution
    // installed above (#5283), a `T`-typed property resolves to its
    // CONCRETE type — `ptr` for `T = () -> int` — so the thunk signature
    // matches the body emitted further down.
    llvm::Type* retTy = nullptr;
    if (pd && pd->type) retTy = lowerType(pd->type.get());
    else if (sema::TypeRef* tr = ctx_.importedMemberType(ps)) retTy = lowerTypeRef(tr);
    if (!retTy) retTy = i32();

    // Thunk fn type: retTy thunk(ptr env). A getter takes no user params.
    auto* thunkFnTy = llvm::FunctionType::get(retTy, {ptrTy()}, false);
    std::string thunkName = "pthunk$" + std::to_string(synthSeq_.propThunk++);
    // fix #10167 (§27.7.1, v0.361): "property references follow the
    // method-reference rule (the getter is the method)", so this thunk — the
    // cell's fn word, which the runtime matches on — is shared across modules
    // exactly as makeMethodThunk shares a plain method reference's thunk: a
    // LinkOnceODR symbol naming the property, folded to one address at link
    // time. A property of a GENERIC type is formed at an instantiation
    // (§14.1) the declaring type's name does not spell, and a value-shaped
    // receiver equals only itself; both keep the per-module thunk.
    llvm::GlobalValue::LinkageTypes thunkLinkage =
        llvm::Function::InternalLinkage;
    if (pkind != FVK_REF_IDENTITY && ps->parent && !ps->isIndexer &&
        sema::genericParamCount(ps->parent) == 0) {
        std::string shared = escapedSymbol(
            "bz$pref$", type_identity::mangledTypeName(ps->parent) + "." +
                            std::string(ps->name) +
                            (receiverVal ? "|bound" : "|static"));
        if (!module_->getFunction(shared)) {
            thunkName = std::move(shared);
            thunkLinkage = llvm::GlobalValue::LinkOnceODRLinkage;
        }
    }
    auto* thunk = llvm::Function::Create(
        thunkFnTy, thunkLinkage, thunkName, module_.get());

    // fix #4151 / #2702 (§27.6 / §27.7.1, v0.290+): the per-body emitter
    // fields a NESTED body emission must not INHERIT — the
    // destructor-body pair (emittingDisposerBody_ / disposerEntryExc_),
    // the catch-arm pair, the accessor-representation pair, the choice
    // receiver-identity recovery field, the suspend/resume frame, the
    // narrow per-call channels, and the root-scope registration channels
    // (see NestedBodyScope's definition in LlvmBackend_Assign.cpp ~5114
    // for the full list and the members deliberately inherited) — are
    // saved, neutralised and restored by ONE guard. This is the same
    // #2702 shape the other six lazy emitters already adopt
    // (ensurePropertyBlockGetter / ensureIndexerGetterFn /
    // ensureIndexerSetterFn / ensurePropertyAccessorFn /
    // emitIteratorMethod / emitAsyncMethod). The hand-rolled save/restore
    // below covers the per-emit entry state (`currentFn_`, `currentThis_`,
    // `locals_`, the dispose/loop/finally stacks, the insert point,
    // `subst_`) that NestedBodyScope deliberately does NOT touch —
    // those fields are NOT redundant with this guard; this guard covers
    // the per-body set the hand-rolled block missed.
    //
    // WHY IT MATTERS HERE. `propertyThunks_` is memoized per (property,
    // receiver shape, §14.1 substitution) — fix #5306 added the last two;
    // it is still NOT per receiver VALUE or per call site (§27.7.1,
    // "property references follow the method-reference rule" / #1544), so
    // the body built here is the cached thunk's body for every later
    // reference at the same instantiation, for the LIFETIME of the module. A `new T<Res>` (or any other emitter that reaches a
    // destructor's body) anywhere in the surrounding caller's emission
    // window leaks THAT caller's `emittingDisposerBody_` into the thunk
    // body. The first caller's surrounding context is frozen module-wide
    // by the memoization — in `std::unordered_map` pointer-hash order on
    // `sema::PropertySymbol*`. A second caller with a different
    // surrounding context therefore reads the FIRST caller's
    // `currentReturnTypeNode_` / `currentLambdaReturnSemaTy_` /
    // `currentChoiceMethod_` / etc., and the property getter
    // `() => b.P` returns a wrong value (the first caller's stored
    // `Sink.Seen`, not the property's own `_n` — #4151's measured
    // divergence, two callers in two orders).
    NestedBodyScope nestedScope(*this);

    // Save emitter state (mirror makeMethodThunk).
    llvm::Function* savedFn = currentFn_;
    llvm::Value* savedThis = currentThis_;
    llvm::BasicBlock* savedBB = builder_.GetInsertBlock();
    auto savedLocals = locals_;
    auto savedParams = paramSlots_;
    auto savedRefParams = refParams_;
    auto savedDisposeStack = disposeStack_;
    auto savedLoopStack = loopStack_;
    // #2281 / §31.2: the property thunk is a separate function. Preserve the
    // caller's active try/finally frames across this nested emission; keep the
    // parallel finally-body stack depth-aligned per §29.7.
    auto savedFinallyStack = finallyStack_;
    auto savedFinallyBodies = finallyBodyStack_;
    llvm::BasicBlock* savedUnwind = unwindTarget_;
    llvm::BasicBlock* savedProp = propagateBB_;
    llvm::Value* savedCaught = currentCaughtExc_;
    std::size_t savedUnwindDepth = unwindScopeDepth_;
    bool savedDiverged = diverged_;
    // savedSubst / savedSemaTy captured at the top of this function (#5283
    // moved the §14.1 substitution install — and its save — above the `retTy`
    // computation so the thunk's signature is lowered under the substitution
    // its body is emitted under).

    currentFn_ = thunk;
    currentThis_ = nullptr;
    locals_.clear(); paramSlots_.clear(); refParams_.clear();
    disposeStack_.clear(); loopStack_.clear(); finallyStack_.clear();
    finallyBodyStack_.clear();
    unwindTarget_ = nullptr; propagateBB_ = nullptr;
    currentCaughtExc_ = nullptr; unwindScopeDepth_ = 0; diverged_ = false;
    builder_.SetInsertPoint(llvm::BasicBlock::Create(llvm_, "entry", thunk));

    // fix #2501 (§27.6, v0.236): "the instance is captured at formation — by
    // reference for class-typed receivers, by copy for value-shaped (record)
    // receivers". buildPropertyClosureCell (below) now copies ANY receiver
    // shape into env, sized by getTypeStoreSize (mirroring
    // buildMethodClosureCell) — so the reload here must match that shape, not
    // assume a pointer. The shape is read off `receiverVal`'s OWN LLVM type
    // (produced by the caller's `lowerExpr` on the receiver expression, so it
    // is already correctly specialized for a generic receiver — no dependency
    // on the §14.1 subst_ block below) rather than re-derived from
    // `ps->parent`, so this also covers an EXTENSION property (whose
    // PropertySymbol carries no `parent` — SymbolCollection.cpp "patched by
    // slice 2" never patches it for properties, only `MethodSymbol::
    // extensionDecl` gets the analogous method-side wiring). The thunk body
    // is built ONCE per (`ps`, receiver LLVM type, substitution) and cached
    // (propertyThunks_, fix #5306) — the receiver's LLVM type is a key
    // component precisely because this shape is baked into the body, the
    // same reason methodThunks_ keys on the instantiated signature (#2766).
    //   - CLASS/INTERFACE receiver (or no receiver at all — a static
    //     property; `thisVal` then has no real use since a static getter
    //     body never reads `this`): unchanged pointer load.
    //   - RECORD receiver: env holds the struct VALUE (an aggregate,
    //     non-pointer type). Reload it, then re-spill to a fresh alloca so
    //     the getter body's `this.field` GEPs still see a pointer — mirrors
    //     the ordinary (non-thunk) record-getter read path
    //     (LlvmBackend_Exprs.cpp, "issue #347 / §9.2").
    //   - ENUM (or primitive-extension) receiver: env holds the raw SCALAR
    //     value (e.g. i32 — enumLlvmType). Reload it as-is and use it
    //     directly as `this` — never spill to a pointer, mirroring CG30 /
    //     the §10.4 `isEnumReceiver` carve-out in that same read path (a
    //     `case this` arm needs the bare scalar to icmp against an enum
    //     constant; comparing a spilled pointer against one is malformed IR).
    llvm::Value* envArg = thunk->getArg(0);
    llvm::Type* recvLlvmTy = receiverVal ? receiverVal->getType() : nullptr;
    llvm::Value* thisVal;
    if (!recvLlvmTy || recvLlvmTy->isPointerTy()) {
        thisVal = builder_.CreateLoad(ptrTy(), envArg);
    } else if (recvLlvmTy->isAggregateType()) {
        llvm::Value* loadedRecv = builder_.CreateLoad(recvLlvmTy, envArg);
        llvm::AllocaInst* recvTmp = entryAlloca(recvLlvmTy);
        builder_.CreateStore(loadedRecv, recvTmp);
        thisVal = recvTmp;
    } else {
        thisVal = builder_.CreateLoad(recvLlvmTy, envArg);
    }
    currentThis_ = thisVal;

    // Compute the getter result. Virtual/interface properties dispatch through
    // the receiver's vtable/itable; otherwise evaluate the concrete getter.
    llvm::Value* result = nullptr;
    bool isIfaceProp = ps->parent &&
                       ps->parent->kind == ast::TypeDeclKind::Interface;
    auto getIt = propGetSlot_.find(ps);
    auto ifGetIt = ifacePropertyGetIndex_.find(ps);
    bool dynamicGet = thisVal->getType()->isPointerTy() &&
        (getIt != propGetSlot_.end() || ifGetIt != ifacePropertyGetIndex_.end());
    if (dynamicGet) {
        auto* fnTy = llvm::FunctionType::get(retTy, {ptrTy()}, false);
        llvm::Value* vptr = builder_.CreateLoad(ptrTy(), thisVal);
        llvm::Value* fnPtr = nullptr;
        if (isIfaceProp && ifGetIt != ifacePropertyGetIndex_.end()) {
            auto descIt = descArray_.find(ps->parent);
            if (descIt != descArray_.end()) {
                llvm::Value* itmapPtr = builder_.CreateLoad(
                    ptrTy(),
                    builder_.CreateGEP(ptrTy(), vptr, {builder_.getInt32(1)}));
                auto* lookupFn = runtime_.declare("bz_itable_lookup", ptrTy(),
                                                  {ptrTy(), ptrTy()});
                llvm::Value* itab = builder_.CreateCall(
                    lookupFn, {itmapPtr, descIt->second}, "pthunk.itab");
                fnPtr = builder_.CreateLoad(
                    ptrTy(),
                    builder_.CreateGEP(ptrTy(), itab,
                                       {builder_.getInt32(ifGetIt->second)}),
                    "pthunk.ifn");
            }
        } else if (getIt != propGetSlot_.end()) {
            fnPtr = builder_.CreateLoad(
                ptrTy(),
                builder_.CreateGEP(ptrTy(), vptr,
                                   {builder_.getInt32(getIt->second)}),
                "pthunk.vfn");
        }
        if (fnPtr) {
            result = builder_.CreateCall(fnTy, fnPtr, {thisVal}, "pthunk.r");
            emitPendingCheck();
        }
    }
    if (!result) {
        if (const ast::Expr* getter = computedGetterOf(ps)) {
            // fix #2501 (#574 / §10.4 / §19.2 precedent): an enum computed
            // property's getter body commonly dispatches with `case this ...`
            // — patternMatches needs enumTypeOf("this") to resolve the
            // declaring enum type, and enumTypeOf falls back to
            // currentEnumMethod_ for a bare `this` identifier because sema
            // attaches no exprType to it. The ordinary (non-thunk) getter
            // read path sets this (LlvmBackend_Exprs.cpp, the #574 fix);
            // makePropertyThunk never did, so an enum property referenced as
            // a function value with a `case this` body was rejected at
            // codegen ("pattern … did not resolve to a type, enum constant,
            // or named constant") even after the receiver-capture fix above.
            const sema::TypeSymbol* savedEnumMethod = currentEnumMethod_;
            if (ps->parent && ps->parent->kind == ast::TypeDeclKind::Enum)
                currentEnumMethod_ = ps->parent;
            // fix #4113 (§35.2/§35.5, v0.295): the choice twin of the enum
            // workaround above — a choice property read as a function value
            // (`var f: () -> T := s.SomeProperty;`) whose getter body is
            // `case this of …` needs the identical choiceTypeOf() recovery.
            //
            // fix #4143 (§35.2/§35.5, v0.295): SET-FROM-OWNER, not
            // conditionally-set-else-inherit — this thunk switches
            // `currentFn_` to a genuinely separate, memoized function
            // (`pthunk$N`, `propertyThunks_`) via its OWN hand-rolled
            // save/restore above, NOT the `NestedBodyScope` guard (this
            // function predates it and is not one of the six builders that
            // guard wraps), so an unconditional-else-untouched write here
            // leaks a caller's `currentChoiceMethod_` into this thunk's body
            // exactly as the inline read site did (LlvmBackend_Exprs.cpp) —
            // same mechanism, different call site.
            const sema::TypeSymbol* savedChoiceMethod = currentChoiceMethod_;
            currentChoiceMethod_ =
                (ps->parent && ps->parent->kind == ast::TypeDeclKind::Choice)
                    ? ps->parent
                    : nullptr;
            // fix-forward #8127 (§8.5 / §18.5, v0.355): the thunk is emitted
            // from inside its first caller's body; record the property's
            // OWNER as `this`'s type while its getter expression is lowered.
            ThisReceiverScope thisRecvScope(*this, ps->parent);
            result = lowerExpr(*getter);
            thisRecvScope.close();
            // fix #2761 (§8.6 "Boxing" / §27.6, v0.240): the PROPERTY-AS-
            // FUNCTION-VALUE face of the same expression getter. Its `ret` is
            // typed from `pd->type` a few lines above, so a value-typed body
            // under an `Object`/interface declared type produced `ret i32` from
            // a `ptr`-returning thunk — a hard build failure, reproduced on
            // 0e554e3 with `var f: () -> Object := h.O; f()`. Same box, same
            // reasoning as the inlined read (LlvmBackend_Exprs.cpp).
            if (pd && pd->type)
                result = boxForTarget(result, ctx_.resolvedType(*pd->type),
                                      getter);
            currentEnumMethod_ = savedEnumMethod;
            currentChoiceMethod_ = savedChoiceMethod;
        } else if (const ast::PropertyAccessor* acc = blockGetterOf(ps)) {
            if (llvm::Function* fn = ensurePropertyBlockGetter(
                    pd, acc, ps, ps, /*mintReaderRef=*/true)) {
                // fix #2501 (§9.2/§27.6, v0.236): ensurePropertyBlockGetter's
                // generated function always takes `this` as a POINTER
                // (`fnTy = (ptr) -> retTy`, its own `currentThis_ = &*fn->
                // args().begin()`), mirroring the ordinary (non-thunk)
                // block-getter read path's unconditional spill
                // (LlvmBackend_Exprs.cpp, "issue #347 / §9.2" — spills even
                // an enum/primitive `this`, unlike the expression-getter
                // path's isEnumReceiver carve-out just above). `thisVal` here
                // is the raw scalar for an enum/primitive receiver (by
                // design, so `case this` above can icmp it directly) — spill
                // it to a fresh pointer for this call site specifically,
                // rather than passing the scalar where a pointer is expected
                // (a thunk->fn signature mismatch / malformed-IR call).
                llvm::Value* blockThis = thisVal;
                if (!blockThis->getType()->isPointerTy()) {
                    llvm::AllocaInst* blockTmp =
                        entryAlloca(blockThis->getType());
                    builder_.CreateStore(blockThis, blockTmp);
                    blockThis = blockTmp;
                }
                result = builder_.CreateCall(fn->getFunctionType(), fn,
                                             {blockThis});
                emitPendingCheck();
            }
        } else if (sema::isAutoPropertyStorageSymbol(ps, ctx_)) {
            // fix #2478 (§9.2/§22.8): isAutoPropertyStorageSymbol, not the bare
            // decl-dependent hasAstAutoPropertyDecl — an imported auto-property
            // referenced as a FUNCTION VALUE (`var f := obj.Prop;`, §27.6)
            // fell through to the `llvm::Constant::getNullValue` default
            // below without this, silently yielding a permanently-0 thunk.
            auto idxIt = fieldIndex_.find(ps);
            if (idxIt != fieldIndex_.end()) {
                llvm::StructType* st = classStruct(ps->parent);
                llvm::Type* fty = st->getElementType(idxIt->second);
                result = builder_.CreateLoad(
                    fty, builder_.CreateStructGEP(st, thisVal, idxIt->second));
            }
        } else if (ps->parent &&
                   ps->parent->kind == ast::TypeDeclKind::Class) {
            // fix #2489 (§9.2/§27.6, v0.236): an imported, non-virtual,
            // non-auto COMPUTED property (an arrow-getter or block-form
            // getter with no ast::PropertyDecl to drive computedGetterOf/
            // blockGetterOf above, and no storage slot for
            // isAutoPropertyStorageSymbol's branch either) referenced as a
            // FUNCTION VALUE fell through every branch above straight to
            // the `getNullValue` default below — silently yielding a
            // thunk that always returns 0, never calling anything.
            // Confirmed by probe: `var fn: () -> int := obj.Getter;
            // return fn();` against an imported CLASS's arrow-getter
            // property returned 0 instead of the field's real value.
            // Mirror the ordinary (non-thunk) imported-getter fallback
            // (LlvmBackend_Exprs.cpp's "imported non-virtual property
            // getter" site, issue #503/#2474): call the exported
            // `$propget` stub declareImportedPropertyGetters declared.
            // `thisVal` here is ALWAYS `ptr` because this branch's own guard
            // (`ps->parent->kind == Class`, just above) excludes Record/Enum
            // — no by-value spill is needed the way the ordinary read path
            // needs one.
            //
            // UPDATE (fix #2501, §27.6 v0.236): the general bug this
            // comment originally described — buildPropertyClosureCell left
            // the env null for any non-pointer (Record/Enum) receiver, so
            // `thisVal` would have been a null pointer here had this branch
            // admitted one — is now fixed at its source: buildPropertyClosureCell
            // captures ANY receiver shape (sized by getTypeStoreSize,
            // mirroring buildMethodClosureCell), and the `this`-reconstruction
            // a few lines above this function's start now branches on that
            // shape (pointer / spilled-record-pointer / raw-enum-scalar), so
            // a LOCAL record or enum arrow-getter referenced as a function
            // value no longer SIGSEGVs (see makePropertyThunk's `this`-
            // reconstruction comment). This branch's restriction to Class is
            // kept AS-IS regardless: it exists for the CROSS-MODULE ABI
            // surface (the imported `$propget` stub call below), which
            // #2501 did not exercise or test end-to-end (no `importedPropGetterFns_`
            // entry was involved in its repro) — widening it to Record/Enum
            // is a #2489-shaped follow-up, not folded in here.
            auto git = importedPropGetterFns_.find(ps);
            if (git != importedPropGetterFns_.end()) {
                llvm::Function* fn = git->second;
                result = builder_.CreateCall(fn->getFunctionType(), fn,
                                             {thisVal});
                emitPendingCheck();
            }
        }
    }
    if (!result) result = llvm::Constant::getNullValue(retTy);
    builder_.CreateRet(result);

    // Restore emitter state.
    currentFn_ = savedFn;
    currentThis_ = savedThis;
    locals_ = std::move(savedLocals); paramSlots_ = std::move(savedParams);
    refParams_ = std::move(savedRefParams);
    disposeStack_ = std::move(savedDisposeStack);
    loopStack_ = std::move(savedLoopStack);
    finallyStack_ = std::move(savedFinallyStack);          // #2281 / §31.2
    finallyBodyStack_ = std::move(savedFinallyBodies);     // #2281 / §29.7
    unwindTarget_ = savedUnwind; propagateBB_ = savedProp;
    currentCaughtExc_ = savedCaught; unwindScopeDepth_ = savedUnwindDepth;
    diverged_ = savedDiverged;
    subst_.unscopedWrite().llvmTypes = std::move(savedSubst);
    subst_.unscopedWrite().semaTypes = std::move(savedSemaTy);
    if (savedBB) builder_.SetInsertPoint(savedBB);

    // §27.7.1 (v0.180, #1544): cache the thunk so subsequent references to
    // this property (e.g. a repeated `b.Count` read as a function value)
    // reuse the SAME fn pointer — mirrors makeMethodThunk's methodThunks_.
    // fix #5306: under the per-instantiation key computed above, never `ps`
    // alone.
    propertyThunks_[thunkKey] = thunk;
    return buildPropertyClosureCell(thunk, receiverVal, pkind);
}

// fix #5306 (§14.1 / §27.6 / §27.7.1, v0.313): the substitution half of a
// property thunk's memo key — see PropertyThunkKey in LlvmBackend_impl.hpp.
// Each entry pairs an LLVM type with `typeRefIdentityKey`'s recursive
// structural encoding of the sema type (#1947: erased LLVM types alone
// conflate `Box<A>` with `Box<B>`, both `ptr`, whose bodies can differ). A
// property whose owner declares no type parameters gets the EMPTY key:
// nothing in its thunk depends on a substitution, and splitting it by the
// caller's unrelated one would give two references to the same property on
// the same receiver different fn pointers (#1544's §27.7.1 equality).
//
// fix-forward #5306 (review R-1): the key is the OWNER's instantiation and
// nothing else — one entry per `sema::genericParamNames(ps->parent)` name, in
// declaration order, each the owner parameter's binding in the live map.
//
// WHY NOT THE WHOLE LIVE MAP (the first #5306 form). When makePropertyThunk's
// §14.1 install block runs it REPLACES the live map with exactly the owner's
// bindings, so both forms agree there. It does not run for `this.v` (`this`
// carries no exprType) nor for a bare-name `v` (no MemberAccessExpr), and
// inside a specialized generic METHOD the live map then also binds the
// method's own parameters: `this.v` inside `RefAt<U>` of `Holder<T>` keyed on
// {T, U}, so one property at one instantiation got a thunk per `U` and per
// site, and `hi.RefAt<int>(1) = hi.RefAt<string>("u")` (and `= hi.v`) was
// False — §27.7.1's "guaranteed equal" broken, and with it event `-=`
// unsubscription. A thunk's signature and body depend only on the owner's
// bindings (a getter body is class-scope code and cannot name a method's
// `U`), so those bindings are the whole of what the key must carry.
//
// UNBOUND OWNER PARAMETER. When some owner parameter has no binding in the
// live map — a reference from a DERIVED class's own body (`class D<X> :
// Holder<X>` forming `this.v`, #5316's family) or from the erased template —
// the owner's instantiation cannot be identified by name. The key then falls
// back to the first #5306 form, the whole live map in NAME order
// (`subst_` is unordered, and an iteration-order-dependent key would
// vary run to run), behind a sentinel entry no owner-only key can produce
// (`typeRefIdentityKey` never yields a string starting with `!`), so the two
// forms can never collide and every such shape partitions its references
// exactly as before this fix-forward.
void Emitter::propertyThunkSubstKey(const sema::PropertySymbol* ps,
                                    std::vector<llvm::Type*>& llvmKey,
                                    std::vector<std::string>& idKey) {
    llvmKey.clear();
    idKey.clear();
    if (!ps || !ps->parent) return;
    const std::vector<std::string_view> gpNames =
        sema::genericParamNames(ps->parent);
    if (gpNames.empty()) return;  // non-generic owner: the EMPTY key
    auto pushEntry = [&](std::string_view name, llvm::Type* ty) {
        llvmKey.push_back(ty);
        auto sit = subst_.semaTypes().find(name);
        idKey.push_back(sit != subst_.semaTypes().end() && sit->second
                            ? type_identity::typeRefIdentityKey(sit->second)
                            : std::string());
    };
    // The owner's instantiation, in declaration order.
    bool allBound = true;
    for (std::string_view name : gpNames) {
        auto lit = subst_.llvmTypes().find(name);
        if (lit == subst_.llvmTypes().end()) { allBound = false; break; }
        pushEntry(name, lit->second);
    }
    if (allBound) return;
    // Fallback: the whole live map, name-sorted, behind the sentinel.
    llvmKey.clear();
    idKey.clear();
    llvmKey.push_back(nullptr);
    idKey.push_back("!owner-unbound");
    std::vector<std::string_view> names;
    names.reserve(subst_.llvmTypes().size());
    for (const auto& [name, ty] : subst_.llvmTypes()) names.push_back(name);
    std::sort(names.begin(), names.end());
    for (std::string_view name : names)
        pushEntry(name, subst_.llvmTypes().find(name)->second);
}

// §27.7.1 (#1544): classify the equality kind of a property-reference function
// value. A static property (no receiver captured) is FVK_FN_ONLY; a class /
// interface receiver is FVK_FN_PLUS_RECV; a record receiver is FVK_REF_IDENTITY
// (no identity — equals only itself). Mirrors closureKindForMethod.
FnValKind Emitter::closureKindForProperty(sema::PropertySymbol* ps,
                                                   llvm::Value* receiverVal) {
    // A static property reference has no receiver (receiverVal is null and the
    // thunk's env is null) — §27.6: "() -> PropertyType for static properties".
    if (!receiverVal) return FVK_FN_ONLY;
    if (ps->parent) {
        auto k = ps->parent->kind;
        if (k == ast::TypeDeclKind::Class ||
            k == ast::TypeDeclKind::Interface)
            return FVK_FN_PLUS_RECV;
    }
    // record receiver — value-shaped: equals only itself (§27.7.1 third bullet).
    return FVK_REF_IDENTITY;
}

llvm::Value* Emitter::buildPropertyClosureCell(llvm::Function* thunk,
                                               llvm::Value* receiverVal,
                                               FnValKind kind) {
    // Build the closure cell { thunk_ptr, env_ptr, rc, envdtor, kind } at the
    // call site. The env holds the receiver as a BORROW (§28.3); bz_closure_
    // release frees the cell + env, never the receiver. #1544: a FRESH cell+env
    // is built per reference (the thunk fn is shared via propertyThunks_), so
    // each reference still has its own rc/lifetime; equality is by the cell's
    // { fn, receiver-in-env, kind } value (bz_closure_value_equals), mirroring
    // buildMethodClosureCell.
    //
    // fix #2501 (§27.6, v0.236): "the instance is captured at formation — by
    // reference for class-typed receivers, by copy for value-shaped (record)
    // receivers". Before this fix the env was populated ONLY when
    // `receiverVal->getType()->isPointerTy()` — true for a class/interface
    // receiver, but false for a RECORD (a by-value struct, §9.2/#347) or an
    // ENUM/primitive-extension receiver (a scalar, e.g. i32). For those the
    // env silently stayed the null-pointer default, and makePropertyThunk's
    // body unconditionally loaded `this` through it — a null-pointer read
    // that SIGSEGVs the moment the getter body actually uses the receiver
    // (confirmed: issue #2501's local-record repro). Capture ANY receiver
    // shape (not just pointers), sized by getTypeStoreSize, mirroring
    // buildMethodClosureCell's instMethod branch exactly. This is a raw
    // value copy, never a retain: a record cannot declare `owned` fields or a
    // destructor (§9.7 — "Records cannot have destructors, owned fields...
    // the record does not own what they point to"), so there is nothing for
    // the record itself to own or release, and envdtor stays null below
    // (foundation: "a closure cell holds only borrows; freeing it frees ONLY
    // the cell and its env block", bezel_runtime_refcounting.cpp) — exactly
    // the same no-retain, no-envdtor contract buildMethodClosureCell already
    // relies on for a record method-reference receiver.
    uint64_t cellSz =
        module_->getDataLayout().getTypeAllocSize(runtimeTypes_.closureCellType());
    llvm::Value* closureObj = builder_.CreateCall(
        callocFn(), {builder_.getInt64(1), builder_.getInt64((int64_t)cellSz)});
    builder_.CreateStore(thunk, closureObj);
    llvm::Value* envObj = llvm::ConstantPointerNull::get(ptrTy());
    if (receiverVal) {
        uint64_t envSz = module_->getDataLayout()
                             .getTypeStoreSize(receiverVal->getType())
                             .getFixedValue();
        if (envSz < 8) envSz = 8;  // minimum 8 for alignment
        envObj = builder_.CreateCall(
            callocFn(), {builder_.getInt64(1), builder_.getInt64((int64_t)envSz)});
        builder_.CreateStore(receiverVal, envObj);
    }
    builder_.CreateStore(
        envObj,
        builder_.CreateGEP(ptrTy(), closureObj, {builder_.getInt32(1)}));
    initClosureRc(closureObj);
    initClosureEnvdtor(closureObj);
    initClosureKind(closureObj, kind); // §27.7.1 (#1544): equality-rule tag
    initClosureObjectHeader(closureObj); // #5978: the Object view's header
    return closureObj;
}


sema::MemberSymbol* Emitter::storageMemberOf(sema::Symbol* sym) {
    if (auto* fs = dynamic_cast<sema::FieldSymbol*>(sym)) return fs;
    // fix #2478 (§9.2/§22.8): isAutoPropertyStorageSymbol, not the bare
    // decl-dependent hasAstAutoPropertyDecl — this is the central GEP-address
    // resolution function for a plain member-access read/write
    // (fieldAddr/implicitFieldAddr and their callers below), so leaving it
    // on the decl-dependent predicate meant an imported auto-property's
    // STORAGE SLOT could be correctly counted by collectInstanceStorage/
    // collectRecordStorage (this same issue's layout fix) while every
    // ordinary READ/WRITE of that member still fell through to a different,
    // wrong path (confirmed: `b.W` on an imported record with `public
    // property W: int := 42;` still read `0` post-layout-fix until this
    // line was widened too — the layout fix alone was necessary but not
    // sufficient). See isAutoPropertyStorageSymbol's own comment
    // (LlvmBackend_impl.hpp) for the full rationale and scope boundary.
    // fix #2931 (§11.2/§23.1/§22.3/§12.1, v0.240): a property DECLARED IN AN
    // INTERFACE has NO backing storage — not in the interface (never
    // instantiated) and not in any implementing object, whose own matching
    // member owns whatever storage exists. §11.2, verbatim: "Interface members
    // are implicitly public, have no body, and end with `;`. A class
    // implements an interface implicitly: by declaring matching public
    // members." §23.1's "The compiler generates the backing field" is the
    // AUTO-PROPERTY rule; §23.2 names the two apart in one breath —
    // "auto-properties (§23.1) and interface properties, whose accessor sets
    // are declared, not shaped".
    //
    // The two forms are SPELLED IDENTICALLY (`property P: T;`) and the parser
    // records both as `PropertyBodyKind::Auto` (Parser_Decls.cpp, the
    // interface arm's "simple signature form"), so `hasAstAutoPropertyDecl` answers
    // TRUE for an interface property — and so does the exporter's wire bit
    // (`ModuleMetadataBuilder.cpp`: `out.isAutoProperty = pd->bodyKind ==
    // Auto`), which is how an IMPORTED interface property reached the same
    // wrong answer through `isAutoPropertyStorageSymbol`'s decl-null fallback. Both
    // sources meet at this one line, so excluding here covers the local and
    // the cross-module spelling alike.
    //
    // WHAT IT COST (MEASURED on 10bd6d3). This function is "the central
    // GEP-address resolution function for a plain member-access read/write",
    // so `fieldAddr` returned a GEP into the RECEIVER at the interface
    // property's ORDINAL among the interface's own declarations — not a
    // constant 0: an interface declaring `A` then `B`, implemented by a class
    // whose first two fields are `_f0`, `_f1`, sent `ref i.B`'s write into
    // `_f1` and `ref i.A`'s into `_f0`. With FIVE interface properties and a
    // ONE-field implementer, `ref i.E` was an ASan heap-buffer-overflow ("12
    // bytes after 16-byte region"). Three `lvalueAddr` consumers reached it
    // live and silently: a `ref` argument (`z=5, v=0` where `z=0, v=5` is
    // correct), an `out` argument (`z=9, v=0`), and a BUILTIN `out`
    // (`int.TryParse("42", out i.IP)` → `z=42, v=0`).
    //
    // Declining here is what routes the whole family at once: every one of
    // those consumers already falls back to §22.3's copy-in/copy-out bracket
    // (`emitAccessorRefArgCopyIn`) the moment `lvalueAddr` returns null, and
    // that bracket drives the getter and the setter through the dispatching
    // helpers. So the gate is the PROPERTY "does this member have a storage
    // slot of its own?", not an enumeration of consumers. The concrete-type
    // spelling of each shape was already correct, because a class's
    // implementing property carries accessor bodies (`PropertyBodyKind::
    // Block`) and so was never classified as storage.
    //
    // SCOPE: only the ADDRESS-resolution question is answered here.
    // `isAutoPropertyStorageSymbol` deliberately keeps its `true` for an interface
    // property — see its own comment for the disposal-classification consumers
    // that would turn a borrow into a use-after-free if it flipped.
    if (auto* ip = dynamic_cast<sema::PropertySymbol*>(sym))
        if (ip->parent && ip->parent->kind == ast::TypeDeclKind::Interface)
            return nullptr;
    if (sema::isAutoPropertyStorageSymbol(sym, ctx_))
        return dynamic_cast<sema::PropertySymbol*>(sym);
    return nullptr;
}


llvm::Value* Emitter::implicitFieldAddr(const ast::Expr& e, llvm::Type*& elemTy) {
    if (!dynamic_cast<const ast::IdentifierExpr*>(&e)) return nullptr;
    auto* ms = storageMemberOf(ctx_.exprSymbol(e));
    if (!ms || !ms->parent || !currentThis_) return nullptr;
    auto idxIt = fieldIndex_.find(ms);
    // fix #2474 (§9.2/§23.1/§23.2, v0.235): `idxIt == end()` here does NOT
    // necessarily mean `ms` is a static field (the pre-fix assumption, which
    // returned null unconditionally at this point) — fieldIndex_ is
    // populated lazily, by classStruct/recordStruct's FIRST call for
    // ms->parent. A local CLASS always has its struct built early
    // (declareVtables calls classStruct for every class up front to lay out
    // the vtable), but a RECORD's struct is built lazily on first real use.
    // When a record field is read ONLY from inside that field's own
    // computed-property getter body (`property Getter: int => _pub;`, e.g.
    // via emitExportedPropertyGetters/ensurePropertyAccessorFn — #2474's own
    // fix widened that path to records — with no OTHER use of the record
    // earlier in the same module), THIS call can be the very first thing to
    // touch the record's layout at all, so the struct genuinely has not
    // been built yet. The sibling qualified-access path, `fieldAddr` (a few
    // hundred lines below in this file), already retries via
    // `classStruct(ms->parent)` before concluding a field is absent —
    // exactly the "imported/sibling path does a step this one skips" shape
    // (lane protocol) except the sibling here isn't cross-module, it's this
    // function's own qualified-access twin. Do not conclude "static field"
    // (and return null, silently collapsing the caller's whole expression to
    // a zero constant via ensurePropertyAccessorFn's own null-value
    // fallback) until AFTER the retry below — which needs the ancestor
    // generic-substitution setup installed first, exactly as fieldAddr does,
    // so it is deferred to occur once that setup below has run rather than
    // duplicated here.
    // §12 / §14 (#989): an INHERITED field declared on a generic base (ms->parent
    // has generic params) accessed via bare identifier inside a derived-class
    // method (implicit `this.field`). classStruct(ms->parent) with no active
    // subst_ uses the T→i32 placeholder layout, causing a type mismatch
    // between the GEP element type and the field's concrete type (IR_FAIL for
    // string/bool return; SIGSEGV for class-pointer field; wrong value for int).
    // Install the ancestor generic substitution from the enclosing class (looked
    // up via currentFn_/methodFns_) before calling classStruct, then restore —
    // exactly mirroring the qualified fieldAddr path at LlvmBackend_Layout.cpp
    // around line 2720.
    auto savedSubst = subst_.llvmTypes();
    auto savedSemaTy = subst_.semaTypes();
    if (!ms->parent->genericParams.empty()) {
        // Recover the enclosing class. Two cases:
        //  (a) emitting a method's STANDALONE body (currentFn_ is the method's
        //      own compiled function): the enclosing class is the method's
        //      declaring class.
        //  (b) inlining a method body via emitInlineGenericMethod: currentFn_
        //      is the CALLER's function (e.g. main()), and currentSpecMethodSymbol_
        //      names the method being inlined. The semantically correct
        //      enclosing class is the INLINED method's class — `this` in the
        //      inlined body is an instance of that class, and the base-chain
        //      walk must START from it to find the right inherited generic
        //      param binding.
        //
        // fix #3347: prefer currentSpecMethodSymbol_->parent when it is set
        // (case b). The previous `currentSpecMethodSymbol_` was only a FALLBACK
        // to the currentFn_ lookup, which finds the CALLER's class — not the
        // inlined method's. For `new GD<Pt>(new Pt(7, 8))` against
        //   class GD<U> : GBase<U> { method V(): U => _v; }
        // the inlined V() body reads `_v` from GBase<T>; the active
        // subst_ binds U→Pt but does not bind GBase's T, so the
        // computeAncestorGenericSubst walk must START from GD (the inlined
        // method's class) to derive T→Pt. Starting from main()'s C
        // (case b's caller) finds no path to GBase and returns false, leaving
        // the substitution empty — classStruct(GBase) returns the
        // T→i32 placeholder spec, the inlined GEP reads only the first 4 bytes
        // of `_v`, and `V()` returns X=7 with Y=garbage. Case (a) is unaffected:
        // currentSpecMethodSymbol_ is unset during standalone body emission.
        // fix #9977 (§14.1 / §12.1, v0.361): the ENCLOSING class — the class
        // whose BASE CLAUSE names the instantiation the inherited field's
        // layout is read at. Candidates, most specific first:
        //
        //  (a) the INLINED SPECIALIZED method's class (#3347's rule, unchanged);
        //  (b) `thisReceiverOwner`'s answer — THE one recovery of "whose body
        //      is `this` in": its step 0 is the FRAME a body opened OUT of its
        //      own type's emission context pushes (an inlined getter / setter,
        //      a lazily emitted block accessor, a field initializer), and its
        //      steps 2-4 are the constructor / property-accessor /
        //      indexer-accessor memos. Those name the body's OWN owner, where
        //      the HOST scan below names the CALLER. Before the fix none of
        //      them was consulted here, so the ancestor generic substitution
        //      was never installed for such a body and `classStruct(ms->parent)`
        //      fell to the ERASED `T -> i32` template layout: an inherited
        //      field of a CLOSED generic base (`class Mid: AbsG<string>`) was
        //      read at the template's byte offset instead of the
        //      instantiation's — a wrong ANSWER (the field sits at a
        //      different byte offset in the object), not a crash;
        //  (c) the HOST function's own method (the #989 scan).
        //
        // Each candidate is tried by walking the base chain, and the FIRST one
        // that can PROVE the binding wins — a candidate that cannot is
        // skipped. The order matters for the shape where the accessor's owner
        // IS the class that DECLARES the field (`class Sub: Box<string>`
        // reading `Box<T>`'s own field through the inherited property `P`):
        // the walk from `Box` is vacuous — the instantiation is named by
        // `Sub`'s BASE CLAUSE — so the HOST's class is the one that answers.
        const sema::TypeSymbol* specCls =
            (currentSpecMethodSymbol_ && currentSpecMethodSymbol_->parent)
                ? currentSpecMethodSymbol_->parent
                : nullptr;
        const sema::TypeSymbol* hostCls = nullptr;
        if (currentFn_) {
            for (const auto& [sym, fn] : methodFns_)
                if (fn == currentFn_ && sym->parent) {
                    hostCls = sym->parent;
                    break;
                }
            if (!hostCls)
                if (auto* m = owningReturns_->methodOf(currentFn_))
                    hostCls = m->parent;
        }
        const ThisReceiverOwner owner = thisReceiverOwner();
        const sema::TypeSymbol* cands[3] = { specCls, owner.type, hostCls };
        for (int ci = 0; ci < 3; ++ci) {
            const sema::TypeSymbol* c = cands[ci];
            if (!c || c == ms->parent) continue;
            bool dup = false;
            for (int cj = 0; cj < ci; ++cj)
                if (cands[cj] == c) { dup = true; break; }
            if (dup) continue;
            // Build a synthetic TypeRef for the enclosing class (concrete,
            // no generic args of its own) and walk the base chain to bind
            // ms->parent's generic params to their concrete types.
            sema::TypeRef synth;
            synth.kind = sema::TypeRef::Kind::Named;
            synth.declaration = const_cast<sema::TypeSymbol*>(c);
            std::unordered_map<std::string_view, llvm::Type*> ancSubst;
            std::unordered_map<std::string_view, const sema::TypeRef*> ancSema;
            if (!computeAncestorGenericSubst(&synth, ms->parent, ancSubst,
                                             ancSema))
                continue;
            // REPLACE for the host function's own class (the pre-existing
            // #989 answer) and for #3347's inlined-method class; MERGE for the
            // MORE SPECIFIC answer of (b) — an accessor / inlined body is
            // lowered under the OWNER's own substitution (a per-instantiation
            // accessor tag, §14.1), and that map can carry the owner's own
            // parameter bindings, which the ancestor's map does not name:
            // `class Box<U>: Base<U>` with `property P: int => _i` is built
            // under `U -> int` and the ancestor's map is `T -> int`; replacing
            // would drop `U` and leave the rest of the accessor body on the
            // ERASED `U`. So the merge keeps every name the ancestor's map
            // does NOT name; the names it DOES name are decided by the merge
            // rule itself (fix #10010, below) — the flat name-keyed map cannot
            // hold two bindings of one spelling, so a name the two maps share
            // has ONE owner, and for the base's own parameter that owner is
            // the ancestor's map (the limitation `ancestorGenericSubstAdditions`
            // records is about the ALLOCATION face, which has no such owner to
            // defer to).
            if (ci == 1 && owner.type != hostCls) {
                // fix #10010 (§14.1 "Generic declarations" / §12.1, v0.361): the
                // ANCESTOR's binding WINS over an ambient binding of the same
                // SPELLING. The merge keeps every name the ancestor's map does
                // NOT name; a name it DOES name is the CLOSED base's OWN
                // parameter binding, and that is the binding the layout read
                // below is built at.
                //
                // `computeAncestorGenericSubst` binds the ancestor's OWN
                // parameters (`ms->parent`'s) and nothing else, so every name in
                // `ancSubst` is one of `ms->parent`'s declared type parameters.
                // The ambient map is FLAT and name-keyed, so a name it already
                // binds may belong to a DIFFERENT type parameter — the READER's
                // own `T` (a method's `<T>`, or the enclosing class's own `T`),
                // which the ancestor's map does not name and the flat map
                // cannot tell apart from the base's own `T`. Leaving the
                // ambient's binding in place built the base's layout at the
                // READER's argument instead of the base's own: `class C:
                // A<string>` read `A`'s inherited field at `A<int>`'s offsets
                // (the field sits at a DIFFERENT byte offset in the object), so
                // the read returned the neighbouring field's bytes — a wrong
                // ANSWER, not a crash.
                //
                // MEASURED on the base (r30-c1), the issue's repro
                // (`class A<T>` with `a_t: T` and `a_i: int`, `class C:
                // A<string>`, and a reader whose OWN type parameter is also
                // spelled `T`): the object was allocated at the closed layout
                // (`%"class.C$spec0" = type { ptr, i8, ptr, i32 }`) while the
                // reader GEP'd `%"class.A$spec1" = type { ptr, i8, i32, i32 }`
                // — `A<int>` — and read `a_i` at that struct's index 3, which
                // is `a_t`'s pointer slot: the program printed `3921600` where
                // `10` was expected. Renaming the reader's type parameter
                // (`T` -> `U`) made the program correct, which is the
                // signature of a NAME-SCOPE collision rather than a layout-width
                // bug.
                //
                // The MERGE's purpose is untouched: the owner's own parameters,
                // which the ancestor's map does not name (`class Box<U>:
                // Base<U>` — the accessor body is lowered under `U -> int`
                // while the ancestor's map is `T -> int`), are still kept.
                for (const auto& [nm, ty] : ancSubst) {
                    subst_.unscopedWrite().llvmTypes[nm] = ty;
                    auto sit = ancSema.find(nm);
                    if (sit != ancSema.end())
                        subst_.unscopedWrite().semaTypes[nm] = sit->second;
                }
            } else {
                subst_.unscopedWrite().llvmTypes = std::move(ancSubst);
                subst_.unscopedWrite().semaTypes = std::move(ancSema);
            }
            break;
        }
    }
    if (idxIt == fieldIndex_.end()) {
        classStruct(ms->parent);
        idxIt = fieldIndex_.find(ms);
        // fix #2474: still absent after the struct is actually built ->
        // genuinely a static field (or otherwise not instance storage), the
        // ORIGINAL "static field" conclusion — restore state and bail, same
        // as the pre-fix unconditional-null return did, just now correctly
        // deferred until the lazy build has had a chance to populate it.
        if (idxIt == fieldIndex_.end()) {
            subst_.unscopedWrite().llvmTypes = std::move(savedSubst);
            subst_.unscopedWrite().semaTypes = std::move(savedSemaTy);
            return nullptr;
        }
    }
    llvm::StructType* st = classStruct(ms->parent);
    elemTy = st->getElementType(idxIt->second);
    llvm::Value* addr = builder_.CreateStructGEP(st, currentThis_, idxIt->second);
    subst_.unscopedWrite().llvmTypes = std::move(savedSubst);
    subst_.unscopedWrite().semaTypes = std::move(savedSemaTy);
    return addr;
}


// §8.3 / §9.1: compare one field value of declared Bezel type `fieldTy`.
// Strings compare by content (§4.6) — the same content equality the `=`
// operator gives strings, and consistent with the content-based hashing in
// emitValueHashCode; two records with equal string content are equal even when
// the strings are distinct heap objects. Nested records recurse structurally
// (§9.1 transitivity). Primitives and enums compare by value; class references
// compare by identity (reference equality, §8.4). When `fieldTy` is null the
// comparison falls back to the LLVM value shape (string ptr → content, struct →
// recurse, float → FCmp, integer/ptr → ICmp).
llvm::Value* Emitter::emitValueEquality(llvm::Value* l, llvm::Value* r,
                                        const sema::TypeRef* fieldTy) {
    using K = sema::TypeRef::Kind;
    // per stdlib §2.5 (#7716; interim decision on #7764): a DateTime compares
    // by tick count -- the Kind bits (62..63) do not take part, matching
    // CompareTo's tick order. Reached by a record/choice field, a `DateTime?`
    // payload (the nullable arm below recurses with the inner type) and every
    // collection membership scan (emitRemoveElementEquality).
    if (isDateTimeValueRef(fieldTy) && l->getType()->isIntegerTy(64) &&
        r->getType()->isIntegerTy(64))
        return builder_.CreateICmpEQ(dtTicksOf(l), dtTicksOf(r), "dt.eq");
    // per §8.3/§9.1: a NULLABLE REFERENCE field (string?, Object?, nullable
    // class/interface) lowers to a plain `ptr` whose null is a real null
    // pointer. Equality is: both-null → equal; exactly-one-null → not-equal;
    // neither-null → the type's normal comparison (content for string,
    // identity for refs). Guard the one-null case BEFORE any loadStringLen /
    // content compare so a null field can't be dereferenced (bug A).
    if (isNullableRefTy(fieldTy) && l->getType()->isPointerTy() &&
        r->getType()->isPointerTy()) {
        auto* nullP = llvm::ConstantPointerNull::get(ptrTy());
        llvm::Value* lNull = builder_.CreateICmpEQ(l, nullP, "eq.lnull");
        llvm::Value* rNull = builder_.CreateICmpEQ(r, nullP, "eq.rnull");
        llvm::Value* bothNull = builder_.CreateAnd(lNull, rNull, "eq.bothnull");
        llvm::Value* eitherNull = builder_.CreateOr(lNull, rNull, "eq.eithernull");
        auto* cmpBB  = llvm::BasicBlock::Create(llvm_, "eq.cmp", currentFn_);
        auto* endBB  = llvm::BasicBlock::Create(llvm_, "eq.end", currentFn_);
        auto* entryBB = builder_.GetInsertBlock();
        // If either is null, skip the content compare; result = bothNull.
        builder_.CreateCondBr(eitherNull, endBB, cmpBB);
        builder_.SetInsertPoint(cmpBB);
        bool isStr = fieldTy->kind == K::Primitive &&
                     fieldTy->primitive == sema::PrimitiveType::String;
        // Both non-null: string → content equality; ref → identity.
        llvm::Value* cmp = isStr ? emitStringEq(l, r)
                                 : builder_.CreateICmpEQ(l, r, "eq.refid");
        auto* cmpEnd = builder_.GetInsertBlock();
        builder_.CreateBr(endBB);
        builder_.SetInsertPoint(endBB);
        auto* phi = builder_.CreatePHI(i1(), 2, "eq.nullable");
        phi->addIncoming(bothNull, entryBB);
        phi->addIncoming(cmp, cmpEnd);
        return phi;
    }
    // per §8.3/§9.1 / issue #364: a NULLABLE VALUE field (int?, bool?, double?,
    // … the value primitives isNullablePrimTy recognizes, AND a nullable enum —
    // isNullableValueTy) lowers to a tagged struct {i8 hasValue; T value}
    // (nullableValueStructTy). The null-safe `=` of §8.4 is: both-null → equal;
    // exactly-one-null → not-equal; neither-null → the inner T's `=`. Drive it
    // off the hasValue tags so the `value` slot is only compared when both are
    // present (an absent value's slot is zero-filled but meaningless).
    if (isNullableValueTy(fieldTy) && l->getType()->isStructTy() &&
        r->getType()->isStructTy()) {
        llvm::Value* lHas = nullablePrimHasValue(l);   // i1
        llvm::Value* rHas = nullablePrimHasValue(r);
        llvm::Value* tagsEq = builder_.CreateICmpEQ(lHas, rHas, "eq.nvtag");
        llvm::Value* bothHave = builder_.CreateAnd(lHas, rHas, "eq.nvboth");
        // Inner T equality of the value slots — primitives/enums compare by
        // value (the fall-through ICmp/FCmp below, reached via a nullable-off
        // recursion so floats use FCmp; an enum's i32 value uses ICmp).
        sema::TypeRef innerTy = *fieldTy;
        innerTy.nullable = false;
        llvm::Value* valEq = emitValueEquality(
            nullablePrimValue(l), nullablePrimValue(r), &innerTy);
        // equal  iff  tags equal AND (both-null OR inner values equal).
        // both-null is (tags equal AND !bothHave); neither-null path needs
        // valEq. Combine: tagsEq AND (NOT bothHave OR valEq).
        llvm::Value* notBoth = builder_.CreateNot(bothHave, "eq.nvnotboth");
        llvm::Value* inner = builder_.CreateOr(notBoth, valEq, "eq.nvinner");
        return builder_.CreateAnd(tagsEq, inner, "eq.nullableval");
    }
    // per §4.4 / fix #663: a non-nullable decimal field — the payload of a
    // decimal? or a bare decimal record field — lowers to %bz.decimal
    // ({i32×4}). Bit-wise struct equality is WRONG: 3.0m and 3.00m have
    // different scale bits but are semantically equal. Route via bz_decimal_cmp.
    if (fieldTy && fieldTy->kind == K::Primitive &&
        fieldTy->primitive == sema::PrimitiveType::Decimal &&
        !fieldTy->nullable &&
        l->getType() == runtimeTypes_.decimalStructType() && r->getType() == runtimeTypes_.decimalStructType()) {
        llvm::AllocaInst* aSlot = entryAlloca(runtimeTypes_.decimalStructType());
        llvm::AllocaInst* bSlot = entryAlloca(runtimeTypes_.decimalStructType());
        builder_.CreateStore(l, aSlot);
        builder_.CreateStore(r, bSlot);
        auto* cmpFn = runtime_.declare("bz_decimal_cmp", i32(), {ptrTy(), ptrTy()});
        llvm::Value* cmp = builder_.CreateCall(cmpFn, {aSlot, bSlot}, "dec.eq.cmp");
        return builder_.CreateICmpEQ(cmp, llvm::ConstantInt::get(i32(), 0), "dec.eq");
    }
    // String field: content equality (§4.6), not pointer identity. per §8.3
    bool isString = fieldTy && fieldTy->kind == K::Primitive &&
                    fieldTy->primitive == sema::PrimitiveType::String;
    if (isString && l->getType()->isPointerTy() && r->getType()->isPointerTy())
        return emitStringEq(l, r);
    // Inline-array element (§15.1.2): an `[N]T` element value lowers to an LLVM
    // ArrayType; recurse element-by-element under the array's own element type
    // (so e.g. a nested `[M]string` slot content-compares its strings). per §8.3
    if (fieldTy && fieldTy->kind == K::InlineArray &&
        l->getType()->isArrayTy()) {
        if (auto* nestedArr = llvm::dyn_cast<llvm::ArrayType>(l->getType()))
            return emitInlineArrayEquality(l, r, nestedArr, fieldTy->arrayElement);
    }
    // Nested record (§9.1 transitivity): recurse with its own type so that
    // record's string fields are likewise compared by content.
    //
    // fix #4234 (§9.1, v0.298): route through a per-INSTANTIATION MEMOIZED
    // helper (a real `call`) instead of re-inlining `emitStructEquality`'s
    // body here — see recordToStringHelperFn's comment (LlvmBackend_Setup.cpp)
    // for why the key/load type must be the operand's OWN struct type, not
    // one re-derived from `fieldTy->declaration` alone. A shared nested
    // record type reached from `branch` sibling FIELD positions otherwise
    // re-expands its entire recursive comparison at EVERY occurrence —
    // O(branch^depth) LLVM IR instructions for a program that only declares
    // the types (measured: an unfixed depth=8/branch=3 diamond alone cost
    // 167s once the sibling ToString blowup was fixed, confirming this arm
    // reproduces the identical defect class one level of nesting later).
    // `l`/`r` share one type by construction (a well-typed record `=`/
    // `Equals` never compares across instantiations), so `l`'s type keys
    // and loads both operands.
    if (fieldTy && fieldTy->kind == K::Named && fieldTy->declaration &&
        fieldTy->declaration->kind == ast::TypeDeclKind::Record &&
        l->getType()->isStructTy()) {
        // fix #4251 (§9.1/§14.1/§4.6, v0.298): install THIS field's own
        // generic substitution before the memoized helper's body is (first)
        // built. Issue #462 installs `recordBindings` only at the
        // TOP-LEVEL `=`/`Equals` dispatch (LlvmBackend_Exprs.cpp's
        // `eqSubst`); a NON-generic outer record whose FIELD is a generic
        // record (`record SoloStr(BS: Box<string>)`) never gets any guard
        // for that field's own instantiation, so `recordEqualityHelperFn`'s
        // body (built via `emitStructEquality` on `Box`'s AST decl) ran
        // `recordMemberTypeResolved` on Box's `V: T` field under an EMPTY
        // `subst_.semaTypes()` — it came back bare, unresolved `T`, which
        // the string-content-equality arm above never matches, so it fell
        // to the raw-shape fallback's `ICmpEQ` on the two `bz_string*`
        // pointers: REFERENCE equality, not §4.6 content equality (measured:
        // `SoloStr(Box("hi")) = SoloStr(Box("hi"))` was `False`). `fieldTy`
        // here already carries the CONCRETE `genericArgs` (`Box<string>`),
        // so a guard keyed on it binds `T` -> `string` for exactly this
        // (first) build. A no-op for a non-generic nested record (empty
        // `genericArgs`) or an already-concrete one. `recordBindings`
        // resolves each arg through the CURRENTLY active (outer)
        // substitution before the scope replaces it, so this also chains correctly
        // when the outer record is itself generic and this field's arg is
        // that outer type parameter.
        TypeSubstitution::Scope fieldSubst(subst_, recordBindings(fieldTy));
        auto* recTy = llvm::cast<llvm::StructType>(l->getType());
        llvm::Function* helper =
            recordEqualityHelperFn(fieldTy->declaration, recTy);
        llvm::AllocaInst* lSpill = entryAlloca(recTy);
        llvm::AllocaInst* rSpill = entryAlloca(recTy);
        builder_.CreateStore(l, lSpill);
        builder_.CreateStore(r, rSpill);
        return builder_.CreateCall(helper->getFunctionType(), helper,
                                   {lSpill, rSpill});
    }
    // §9.2 v0.210 (#2083) / §35.7: a value-like choice component — the
    // declared type is a Named with declaration's kind == Choice and the
    // choice is auto-hashable — must compare by active-case then
    // per-case payload. The bit-level fallback below would compare *all*
    // payload slots regardless of the active case, which is unsound: the
    // inactive-case payload slots are `undef` in a freshly constructed
    // choice (different undefs per construction → different bits → false
    // equality), and §35.7's spec rule is exact on the active case. Recurse
    // into the dedicated handler that gates payload compare on tag equal.
    //
    // Borrow-bearing and owning choices are NOT eligible record
    // components (§9.2 admissible list, mirrored by the runtime check): a
    // record field of a borrow-bearing choice would compare class
    // references inconsistently, and an owning choice is move-only (cannot
    // be a record field, §9.7). For the rare case where the type checker
    // admitted an inadmissible choice through some gap, we fall through to
    // the bit-level ICmpEQ of the tag — at worst the user sees a wrong
    // equality; the sema upstream is the canonical enforcement.
    if (fieldTy && fieldTy->kind == K::Named && fieldTy->declaration &&
        fieldTy->declaration->kind == ast::TypeDeclKind::Choice &&
        l->getType()->isStructTy() && r->getType()->isStructTy()) {
        // fix #4278 (sibling of #4251, same root cause, different code path):
        // a generic CHOICE field in a non-generic record lost its type-parameter
        // substitution when recursing into `emitChoiceEquality` — without `instTy`,
        // the choice's payload fields (e.g. `T` in `Maybe<T>`) were compared
        // using the bare type parameter resolved through the (empty) outer
        // substitution, falling back to pointer comparison for the string
        // payload instead of content equality. Pass `fieldTy` (the concrete
        // instantiation, e.g. `Maybe<string>`) as `instTy` so that
        // `substitutedChoicePayloadType` can substitute `T -> string` directly
        // using `instTy->genericArgs`, bypassing the empty outer substitution.
        TypeSubstitution::Scope fieldSubst(subst_, recordBindings(fieldTy));
        return emitChoiceEquality(l, r, fieldTy->declaration, fieldTy);
    }
    // fix #11173 (§9.1 / §31.4 / stdlib §4.8 / stdlib §2.15, v0.376): the
    // BUILT-IN RECORDS — the records the spec / stdlib declare as
    // `public record` and the compiler models WITHOUT a user TypeDecl:
    //
    //   spec §31.4   `public record ExceptionInfo(TypeName: string, Message: string, StackTrace: string);`
    //   stdlib §4.8  `public record DictionaryEntry<K, V>(Key: K, Value: V);`
    //   stdlib §2.15 `public record JsonOptions(Indented: bool, IndentWidth: int, AllowTrailingCommas: bool, IgnoreUnknownFields: bool, MaxDepth: int);`
    //
    // §9.1: "Value equality (`=`, `<>`) based on all positional fields" and
    // §8.3: "Field-by-field value equality" — so a field whose declared type
    // is one of these records compares over its DECLARED COMPONENTS, each at
    // its own declared type (a `string` component by §4.6's CONTENT, a nested
    // record by §9.1's transitivity, a `T?` by §8.4's null-safe `=`).
    //
    // The type carries NO TypeSymbol (isDictEntryRecordTy's comment), so the
    // record arms above never see it: the comparison fell to the shape-driven
    // fallback below, which compares each component by LLVM SHAPE — a
    // `string` component by POINTER. Two records with EQUAL CONTENT therefore
    // compared UNEQUAL (issue #11173): `new ExceptionInfo("T","M","S") =
    // new ExceptionInfo("T","M","S")` was `False`, a
    // `Set<ExceptionInfo>` never found an equal element, and a
    // `Dictionary<ExceptionInfo, V>` never found an equal key.
    //
    // The comparison is driven by the components' DECLARED types — the same
    // per-member dispatch `emitStructEquality` performs for a user record
    // (issue #462's `recordMemberTypeResolved`) — so the built-in record
    // compares exactly as the equivalent user record does. The `Key`/`Value`
    // order is the record's declaration order (§9.1), which is also the
    // `{K, V}` layout order `lowerTypeRef` gives the entry.
    //
    // fix #11173: this arm REPLACES the `DictionaryEntry`-only arm that
    // preceded it (#10168) — the general one covers every built-in record
    // whose layout is its components, so the entry is no longer a SECOND
    // comparison beside the record path.
    if (fieldTy && l->getType()->isStructTy() &&
        r->getType()->isStructTy() && l->getType() == r->getType()) {
        std::vector<RecordMember> members;
        std::vector<sema::TypeRef> primTypes;
        if (collectBuiltinRecordMembers(fieldTy, members, primTypes))
            return emitStructEquality(l, r,
                                      llvm::cast<llvm::StructType>(l->getType()),
                                      nullptr, &members);
    }
    // Fallback by LLVM shape (covers null fieldTy and primitives/enums/refs).
    // Nested structs recurse; floats use FCmp; everything else (integers,
    // and ptr fields when the declared type is unknown) compares by ICmp —
    // identical to the pre-fix behavior. A string field is only reliably
    // identified by its declared type, so when `fieldTy` is absent we do NOT
    // assume ptr-means-string (that would wrongly content-compare class
    // references). Both real call sites pass the record type, so this fallback
    // is purely defensive.
    //
    // fix #11371 (§8.3 / §9.2, v0.376): the two operands must have the SAME
    // LLVM type for a struct comparison — the member slots are extracted from
    // BOTH, so a mismatched pair read past the end of the narrower operand
    // (issue #11371: the compiler ABORTED on `CreateExtractValue` of a
    // scalar). Such a pair is not a comparison at all: it is a record
    // against an operand of a DIFFERENT type, which §8.3 / §9.2 answer
    // "unequal without the body running".
    if (auto* nested = llvm::dyn_cast<llvm::StructType>(l->getType())) {
        if (r->getType() != l->getType()) return builder_.getInt1(false);
        return emitStructEquality(l, r, nested);
    }
    // Inline-array shape with no declared element type (defensive): recurse
    // element-wise so an aggregate operand never reaches the scalar ICmp below
    // (which rejects array operands). per §15.1.2
    if (auto* arr = llvm::dyn_cast<llvm::ArrayType>(l->getType()))
        return emitInlineArrayEquality(l, r, arr);
    if (l->getType()->isFloatingPointTy()) {
        // §9.2 / §4.4 (fix #1165): a float/double field's `=` must use the
        // SAME NaN-aware reflexive equality the scalar `=` uses (§4.3.1:
        // "NaN = NaN is true"), not raw IEEE oeq. Mirror the scalar lowering in
        // LlvmBackend_Exprs.cpp (`oeq(l,r) OR (isNaN(l) AND isNaN(r))`) so two
        // records with equal NaN fields compare equal. isNaN(x) is `fcmp uno
        // x, x`. (+0.0/-0.0 stay equal: oeq is already true for them.)
        llvm::Value* ieee_eq  = builder_.CreateFCmpOEQ(l, r, "feq");
        llvm::Value* l_is_nan = builder_.CreateFCmpUNO(l, l, "lnan");
        llvm::Value* r_is_nan = builder_.CreateFCmpUNO(r, r, "rnan");
        llvm::Value* both_nan = builder_.CreateAnd(l_is_nan, r_is_nan, "bnan");
        return builder_.CreateOr(ieee_eq, both_nan, "feq_ref");
    }
    return builder_.CreateICmpEQ(l, r);
}

llvm::Value* Emitter::emitStructEquality(llvm::Value* l, llvm::Value* r,
                                llvm::StructType* st,
                                const sema::TypeSymbol* rec,
                                const std::vector<RecordMember>* members) {
    // §9.1/§9.2: when the record type is known, drive comparison off each
    // storage member's declared Bezel type (the same order recordStruct lays
    // out, and the same collectRecordStorage / recordMemberType machinery the
    // synthesized GetHashCode uses) so string fields compare by content.
    //
    // §9.2 (v0.307) / fix #4643: `equality skip` removes the member from
    // auto-equality synthesis but NOT from the record layout, so the
    // physical extractvalue index (the `i` below) MUST advance on every
    // layout slot — even the equality-skipped ones, which we then skip
    // emitting a comparison for. `collectRecordStorageForEquality` returns
    // the kept members in layout order; we advance `i` once per kept
    // member AND once per skipped member, using the full layout order to
    // keep the extractvalue indices aligned with `recordStruct`.
    //
    // fix #11173 (§9.1 / §9.2, v0.376): the member list is the shared shape
    // — a user record's storage members and a BUILT-IN record's declared
    // components (§31.4 / stdlib §4.8) both become it, and the per-member
    // comparison is the ONE dispatch they share. A caller that already holds
    // the list (the built-in-record path) passes it in `members`; a caller
    // that holds only the record's declaration passes `rec`, and the list is
    // built here.
    std::vector<RecordMember> built;
    if (!members && rec) {
        std::vector<const sema::Symbol*> storage;
        collectRecordStorage(rec, storage);
        std::vector<const sema::Symbol*> equalityStorage;
        collectRecordStorageForEquality(rec, equalityStorage);
        unsigned i = 0;
        size_t eqIdx = 0;
        for (const sema::Symbol* m : storage) {
            if (i >= st->getNumElements()) break;
            if (memberHasEqualitySkip(m)) { ++i; continue; }
            const sema::Symbol* eqM = (eqIdx < equalityStorage.size())
                                          ? equalityStorage[eqIdx++]
                                          : m;
            // issue #462 / §14.1: resolve a generic record's `T`-typed field to
            // its concrete type under the active substitution so a string field
            // compares by CONTENT (not pointer bits) and a record field recurses.
            built.push_back(RecordMember{i, recordMemberTypeResolved(eqM)});
            ++i;
        }
        members = &built;
    }
    // §9.1 / §9.2: the ONE per-member comparison of a record's value — each
    // member compared at its DECLARED type, in LAYOUT order.
    //
    // §9.1: "Value equality (`=`, `<>`) based on all positional fields …
    // generated only when every participating positional field is of an
    // admissible component type (§9.3)". The comparison of a member is the
    // comparison its DECLARED type has: a `string` member compares by CONTENT
    // (§4.6), a `decimal` member by its normalized value (§6.4), a nested
    // RECORD member recurses structurally (§9.1 transitivity), a `T?` member by
    // the null-safe `=` (§8.4) — which is exactly what `emitValueEquality`
    // dispatches on the declared type.
    //
    // The member list is the shared shape (the `RecordMember` struct): a USER
    // record's storage symbols become it here, a BUILT-IN record's DECLARED
    // components (§31.4's `ExceptionInfo`, stdlib §4.8's
    // `DictionaryEntry<K, V>`, stdlib §2.15's `JsonOptions`) become it in
    // `collectBuiltinRecordMembers`. ONE comparison, so the two families
    // cannot drift — and the hash half reads the SAME list, so §8.3's
    // hash-equality invariant holds by construction.
    //
    // §9.2 (v0.376), the `equality skip` clause, "All members skipped":
    // "A record whose every storage component is equality-skipped has an empty
    // participating set and takes the zero-auto-property equality and hashing
    // semantics above …: every pair of values equal, a fixed implementation-
    // defined hash". §9.2's zero-auto-property paragraph says the same of the
    // empty record: "The generated `=` returns `true` for every pair of values;
    // the generated `GetHashCode` returns a fixed implementation-defined
    // constant". So an EMPTY member list is not "no information" — it is
    // "always equal": the comparison is over no member, and the hash half
    // (`emitRecordHashCode`) folds none either, leaving its seed constant.
    //
    // ⇒ the test is the list's PRESENCE, not its emptiness: `if (members)`.
    // Reading emptiness as "unknown" let a record whose fields are ALL skipped
    // fall through to the shape-driven fallback below, which compares the
    // SKIPPED members (and a zero-field record's padding slot): two such
    // records compared UNEQUAL, silently, and a `Set` of them held two
    // entries (issue #11173, round 2 — MEASURED: `new S1(1) = new S1(2)`
    // answered `False`).
    if (members) {
        llvm::Value* acc = builder_.getInt1(true);
        for (const RecordMember& m : *members) {
            if (m.slot >= st->getNumElements()) break;
            llvm::Value* li = builder_.CreateExtractValue(l, {m.slot});
            llvm::Value* ri = builder_.CreateExtractValue(r, {m.slot});
            acc = builder_.CreateAnd(acc, emitValueEquality(li, ri, m.declaredTy));
        }
        return acc;
    }
    // NO member list at all — the record's type is unknown to this call (the
    // defensive shape-driven path): compare by LLVM field shape (per-field
    // emitValueEquality with a null declared type — recurses into nested
    // structs, content-compares ptr fields). per §8.3
    llvm::Value* acc = builder_.getInt1(true);
    for (unsigned i = 0; i < st->getNumElements(); ++i) {
        llvm::Value* li = builder_.CreateExtractValue(l, {i});
        llvm::Value* ri = builder_.CreateExtractValue(r, {i});
        acc = builder_.CreateAnd(acc, emitValueEquality(li, ri, nullptr));
    }
    return acc;
}

// fix #11173 (§9.1 / §31.4 / stdlib §4.8 / stdlib §2.15, v0.376): the storage
// members of the BUILT-IN record `rt` — the DECLARED components of the
// records the spec / stdlib declare as `public record` and the compiler
// models WITHOUT a user TypeDecl:
//
//   spec §31.4   `public record ExceptionInfo(TypeName: string, Message: string, StackTrace: string);`
//   stdlib §4.8  `public record DictionaryEntry<K, V>(Key: K, Value: V);`
//   stdlib §2.15 `public record JsonOptions(Indented: bool, IndentWidth: int, AllowTrailingCommas: bool, IgnoreUnknownFields: bool, MaxDepth: int);`
//
// §9.1: "Value equality (`=`, `<>`) based on all positional fields". These
// records HAVE positional fields, so their equality compares them, each at
// its DECLARED type — the same per-member dispatch a user record's equality
// uses (`emitStructEquality` over a member list). Before this the built-in records
// had NO path to it: they carry no `ast::TypeDecl`, so the record arms that
// read a `TypeSymbol` never saw them, and the comparison fell to the LLVM
// SHAPE fallback — a `string` component compared by POINTER, so two records
// with equal content compared UNEQUAL (issue #11173).
//
// The components come from the ONE table (`sema::builtinRecordComponents`),
// and the record qualifies only when its runtime layout IS its components
// (`sema::builtinRecordLayoutIsComponents`) — stdlib §9.8's `Range<T>`, whose
// layout is not its components, keeps its own comparison.
//
// `primTypes` receives a fresh TypeRef for each component whose DECLARED type
// is a PRIMITIVE (the components table names those by kind); the member list
// points into it, so the CALLER owns it and must keep it alive for the
// comparison.
bool collectBuiltinRecordMembers(const sema::TypeRef* rt,
                                 std::vector<RecordMember>& out,
                                 std::vector<sema::TypeRef>& primTypes) {
    out.clear();
    if (!rt || rt->nullable) return false;
    if (rt->kind != sema::TypeRef::Kind::Named) return false;
    if (!sema::isBuiltinRecordTypeRef(rt)) return false;
    const std::string_view head = sema::builtinRecordName(rt);
    if (!sema::builtinRecordLayoutIsComponents(head)) return false;
    const auto comps = sema::builtinRecordComponents(head);
    // The member list POINTS INTO `primTypes`, so the vector must not
    // REALLOCATE while the members are built — a reallocation would leave the
    // earlier components' declared types dangling. Reserve room for every
    // component up front (the vector may already carry entries).
    primTypes.reserve(primTypes.size() + comps.size());
    for (const sema::BuiltinRecordComponent& c : comps) {
        const sema::TypeRef* declared = nullptr;
        switch (c.type) {
        case sema::BuiltinRecordComponentType::String:
        case sema::BuiltinRecordComponentType::Bool:
        case sema::BuiltinRecordComponentType::Int:
        case sema::BuiltinRecordComponentType::Long: {
            sema::TypeRef prim;
            prim.kind = sema::TypeRef::Kind::Primitive;
            switch (c.type) {
            case sema::BuiltinRecordComponentType::String:
                prim.primitive = sema::PrimitiveType::String; break;
            case sema::BuiltinRecordComponentType::Bool:
                prim.primitive = sema::PrimitiveType::Bool; break;
            case sema::BuiltinRecordComponentType::Int:
                prim.primitive = sema::PrimitiveType::Int; break;
            default:
                prim.primitive = sema::PrimitiveType::Long; break;
            }
            primTypes.push_back(prim);
            declared = &primTypes.back();
            break;
        }
        case sema::BuiltinRecordComponentType::Arg0:
            if (rt->genericArgs.empty()) return false;
            declared = rt->genericArgs[0];
            break;
        case sema::BuiltinRecordComponentType::Arg1:
            if (rt->genericArgs.size() < 2) return false;
            declared = rt->genericArgs[1];
            break;
        case sema::BuiltinRecordComponentType::Arg0Nullable:
            // `Range<T>`'s nullable endpoint — not one of the plain-slot
            // families (its layout is not its components), so unreachable here.
            return false;
        }
        if (!declared) return false;
        out.push_back(RecordMember{static_cast<unsigned>(c.slot), declared});
    }
    return !out.empty();
}

llvm::Value* Emitter::emitInlineArrayEquality(llvm::Value* l, llvm::Value* r,
                                llvm::ArrayType* at,
                                const sema::TypeRef* elemTy) {
    // §8.3 (equality table) / §15.1.2: "Two inline-array values of the same
    // type are equal iff their elements are pairwise equal under the element
    // type's equality. Inline arrays follow record-equality discipline:
    // structural equality grounded in element equality, with no special cases."
    // Parallels emitStructEquality: extract each slot and AND the element-wise
    // comparisons. The slot count is fixed at compile time (N is constant per
    // §15.1.2), so an unrolled compare matches the record-equality machinery.
    // Each element is compared via its declared Bezel type (emitValueEquality):
    // string slots compare by content (§4.6), record slots recurse via
    // emitStructEquality, nested inline arrays recurse, primitives/enums use
    // ICmp and floats use FCmp.
    llvm::Value* acc = builder_.getInt1(true);
    for (unsigned i = 0; i < at->getNumElements(); ++i) {
        llvm::Value* li = builder_.CreateExtractValue(l, {i});
        llvm::Value* ri = builder_.CreateExtractValue(r, {i});
        acc = builder_.CreateAnd(acc, emitValueEquality(li, ri, elemTy));
    }
    return acc;
}

// §35.7 (v0.210, #2083): choice equality. The choice struct is laid out as
// `{ i32 tag, case0_payload_struct, case1_payload_struct, ... }` (see
// choiceStruct). Two choices are equal iff (a) their tags match, and (b)
// the active case's payload fields compare pairwise by the case's payload
// declared types. Inactive-case payload slots are NOT compared — they
// contain `undef` for a freshly constructed value, and any tag-indifferent
// comparison would yield spurious inequality (the pre-fix bug that caused
// two equal-Red values to compare as unequal: tag matched, but the
// inactive case1 / case2 / case0's i8 placeholder versus itself came out
// as `undef` from the LLVM `false` constant); §35.7 is exact on "same
// active case and every corresponding payload compares equal", so the
// sound implementation here matches.
//
// REAL CONTROL FLOW, not a select chain (#2083 rework): the payload compare
// of case ci must execute ONLY when ci is the active case. Inactive-case
// payload slots hold `undef` (construction fills only tag + the active
// payload, LlvmBackend_Calls2.cpp), so a straight-line emit that runs every
// case's compare and merely SELECTs the result still *executes* the side
// effects — a string payload's emitStringEq walks an undef pointer, a
// record/nested-choice payload recurses into loads through undef — which is
// UB and an ASan crash, regardless of the select masking the result. The
// shape mirrors emitOwningChoiceActiveCaseDisposal (§35.4): switch on the
// tag, one basic block per payload-bearing case, PHI join. The switch
// default (payload-free cases and, defensively, an out-of-range tag) yields
// true — a payload-free case is equal to itself by tag alone.
//
// fix #6169: a case payload's NULLABILITY is declared at the PAYLOAD SITE
// (`choice W<T> Ok(v: T?)`) and the concrete type ARGUMENT carries none of it
// (`W<Col>`'s `Col` is non-nullable). BOTH payload-type resolutions below —
// the `instTy->genericArgs` substitution and `resolveTypeParamRef` — returned
// the bare substituted type and dropped the `?`, so a `T?` payload of a choice
// argument read back as a NON-NULLABLE `Col`. That is sound for `lf`/`rf` only
// if they were the bare choice struct, and they are not: `nullableValueStructTy`
// wraps a nullable choice as `{i8 hasValue; <choiceStruct>}`
// (LlvmBackend_Layout.cpp's `isNullableChoiceTy` arm, #2447). The mismatch
// dropped `emitValueEquality`'s null-safe nullable-value arm (`isNullableValueTy`,
// which DOES include `isNullableChoiceTy`) and fell into the bare-choice arm
// instead, which read the `hasValue` flag as the case tag and indexed payload
// slot `{2,0}` on a two-field wrapper — `CreateExtractValue`'s null result
// segfaulted in `Value::setName` (bezelc exit 139, `W<Col>` `=`, `GetHashCode`,
// and any `Set<W<Col>>`). Per §9.2 "`T?` where `T` is admissible" and §8.4's
// null-safe `=`, `T?` IS admissible, so sema accepting the program is correct
// and the codegen read was the defect. Both resolutions now OR the declared
// nullability in; nullable is idempotent, so an argument that is itself
// nullable (`W<Col?>`) stays nullable. `emitChoiceHashCode` carries the same
// pair of resolutions and the same fix. // per §9.2, §8.4, §35.7
//
// fix #6459 (§8.3 / §35.7, v0.338): all three of those resolutions collapse
// into `choicePayloadTypeResolved` below, which substitutes the payload type
// through the WHOLE type rather than only a bare top-level parameter — see
// that function's header for the measured uninitialised-read mechanism.
sema::TypeRef Emitter::choicePayloadTypeResolved(const ast::Param& pf,
                                                const sema::TypeSymbol* choiceTy,
                                                const sema::TypeRef* instTy) {
    using K = sema::TypeRef::Kind;
    if (!pf.type) return {};
    const sema::TypeRef* rawTy = ctx_.resolvedType(*pf.type);
    if (!rawTy) return {};
    // The §14.1 substitution this payload is read under. `instTy` (the
    // receiver's concrete instantiation) is authoritative when the caller has
    // one; otherwise the ambient `subst_.semaTypes()` a `recordBindings` scope
    // installed for the receiver stands in. An empty map is the identity.
    std::unordered_map<std::string_view, const sema::TypeRef*> subst;
    if (instTy && !instTy->genericArgs.empty() && choiceTy &&
        !choiceTy->genericParams.empty() &&
        instTy->genericArgs.size() == choiceTy->genericParams.size()) {
        for (std::size_t i = 0; i < choiceTy->genericParams.size(); ++i)
            if (choiceTy->genericParams[i])
                subst.emplace(choiceTy->genericParams[i]->name,
                              instTy->genericArgs[i]);
    }
    if (subst.empty()) subst = subst_.semaTypes();
    // `TypeInstantiator::substitute` walks Named genericArgs recursively and
    // preserves a bare parameter's `?` across the substitution (`T? -> Col?`,
    // #6169's requirement), so it covers the bare-parameter case #4278 added
    // AND the buried-parameter case #6459 adds in one step. An identity
    // substitution returns its argument unchanged (no allocation), which keeps
    // this a no-op for a non-generic choice.
    const sema::TypeRef* resolved = types_->substitute(rawTy, subst);
    // `TypeInstantiator::substitute` reads the bare-parameter head through
    // `TypeRef::headName()`. A payload type whose OWN nullability was declared
    // at the payload site (`Ok(v: T?)` resolving to a bare `T` that carries
    // `?` on the ref) keeps it, but a resolution that dropped it — e.g. the
    // substitution landed on a non-nullable argument — is restored here.
    // Nullable is idempotent, so an argument that is itself nullable
    // (`W<Col?>`) stays nullable. per §9.2, §8.4, §35.7
    sema::TypeRef out = *resolved;
    if (rawTy->nullable && !out.nullable) out.nullable = true;
    return out;
}

llvm::Value* Emitter::emitChoiceEquality(llvm::Value* l, llvm::Value* r,
                                         const sema::TypeSymbol* choiceTy,
                                         const sema::TypeRef* instTy) {
    llvm::Value* lTag = builder_.CreateExtractValue(l, {0u}, "cheq.ltag");
    llvm::Value* rTag = builder_.CreateExtractValue(r, {0u}, "cheq.rtag");
    llvm::Value* tagsEq = builder_.CreateICmpEQ(lTag, rTag, "cheq.tag");
    auto* entryBB = builder_.GetInsertBlock();
    auto* swBB  = llvm::BasicBlock::Create(llvm_, "cheq.sw",  currentFn_);
    auto* endBB = llvm::BasicBlock::Create(llvm_, "cheq.end", currentFn_);
    builder_.CreateCondBr(tagsEq, swBB, endBB);

    // Join incomings: (pred block, i1 value). Different tags → false from
    // the entry block; the switch default → true (payload-free / defensive
    // out-of-range); each payload-bearing arm → its per-payload AND.
    std::vector<std::pair<llvm::BasicBlock*, llvm::Value*>> incoming;
    incoming.emplace_back(entryBB, builder_.getInt1(false));

    builder_.SetInsertPoint(swBB);
    auto cases = choiceCasesOf(choiceTy);
    auto* sw = builder_.CreateSwitch(lTag, endBB,
                                     static_cast<unsigned>(cases.size()));
    incoming.emplace_back(swBB, builder_.getInt1(true));
    for (std::size_t ci = 0; ci < cases.size(); ++ci) {
        const sema::ChoiceCaseSymbol* cc = cases[ci];
        if (!cc || !cc->caseDecl || cc->caseDecl->payload.empty())
            continue;  // payload-free — arm collapses to the default (true).
        auto* armBB = llvm::BasicBlock::Create(llvm_, "cheq.arm", currentFn_);
        sw->addCase(builder_.getInt32(static_cast<int>(ci)), armBB);
        builder_.SetInsertPoint(armBB);
        // Active case ci: compare its payload fields pairwise. The field
        // index in the choice struct: the ci-th case's payload slot is
        // struct field 1+ci; its pi-th payload field is {1+ci, pi}. The
        // extracts and the per-field equality (which may itself emit
        // control flow — a string compare, a nested record/choice recurse)
        // are all emitted inside this arm, so they run ONLY under tag==ci.
        llvm::Value* caseEq = builder_.getInt1(true);
        for (std::size_t pi = 0; pi < cc->caseDecl->payload.size(); ++pi) {
            const ast::Param& pf = cc->caseDecl->payload[pi];
            // §9.2 / §35.7 (v0.307, #4652): a payload field marked `equality
            // skip` is excluded from the auto-equality membership computation.
            // The physical layout slot is still present (layout is unchanged),
            // but the field takes no part in the `=` comparison.
            if (pf.equality && pf.equality->isSkip) continue;
            llvm::Value* lf = builder_.CreateExtractValue(
                l, {static_cast<unsigned>(1 + ci),
                    static_cast<unsigned>(pi)}, "cheq.lf");
            llvm::Value* rf = builder_.CreateExtractValue(
                r, {static_cast<unsigned>(1 + ci),
                    static_cast<unsigned>(pi)}, "cheq.rf");
            // fix #4278 / #6169 / #6459 — see the header notes above and on
            // `choicePayloadTypeResolved`, which is the single resolution all
            // three §35.7 emitters now share.
            sema::TypeRef pTy = choicePayloadTypeResolved(pf, choiceTy, instTy);
            caseEq = builder_.CreateAnd(caseEq,
                                        emitValueEquality(lf, rf, &pTy));
        }
        // The per-field equality may have opened nested blocks — the arm's
        // terminator belongs on the CURRENT block, and that block is the
        // PHI's predecessor.
        auto* armEnd = builder_.GetInsertBlock();
        builder_.CreateBr(endBB);
        incoming.emplace_back(armEnd, caseEq);
    }
    builder_.SetInsertPoint(endBB);
    auto* phi = builder_.CreatePHI(i1(), static_cast<unsigned>(incoming.size()),
                                   "cheq");
    for (auto& [bb, v] : incoming) phi->addIncoming(v, bb);
    return phi;
}

// §35.7 (v0.210, #2083): choice hash. The choice struct's i32 tag is
// hashed first (h = 17*31 + tag), then the ACTIVE case's payload fields
// are folded in (h = h*31 + fieldHash). For a payload-free case the
// payload contributes nothing beyond the tag. Per §35.7 the discriminant
// is part of the hash (so two values in different cases never collide),
// and ONLY the active case's payload participates — equal values must
// hash equal even when their inactive (undef) slots differ.
//
// REAL CONTROL FLOW, not a select chain (#2083 rework): the per-case
// payload hash of case ci must EXECUTE only when ci is the active case.
// A straight-line emit ran every case's fold unconditionally — for a
// string-bearing choice in a payload-free active case, emitValueHashCode
// deterministically walked the string-hash loop through an undef pointer
// (there was no tag precondition at all), a guaranteed crash. Switch on
// the tag, one basic block per payload-bearing case, PHI join — the same
// shape as emitChoiceEquality / emitOwningChoiceActiveCaseDisposal. The
// switch default (payload-free cases and, defensively, an out-of-range
// tag) yields the tag-only hash.
llvm::Value* Emitter::emitChoiceHashCode(llvm::Value* val,
                                         const sema::TypeSymbol* choiceTy,
                                         const sema::TypeRef* instTy) {
    llvm::Value* tag = builder_.CreateExtractValue(val, {0u}, "ch.tag");
    // Seed: hash the tag with a non-zero starting point, so a payload-free
    // choice variant still has a meaningful hash (mirrors the record seed
    // in emitRecordHashCode).
    llvm::Value* tagMix = builder_.CreateAdd(
        builder_.CreateMul(builder_.getInt32(17), builder_.getInt32(31)),
        tag, "ch.tagmix");
    auto cases = choiceCasesOf(choiceTy);
    bool anyPayload = false;
    for (const sema::ChoiceCaseSymbol* cc : cases)
        if (cc && cc->caseDecl && !cc->caseDecl->payload.empty())
            anyPayload = true;
    if (!anyPayload) return tagMix;  // all cases payload-free — tag-only hash,
                                     // no control flow needed.
    auto* entryBB = builder_.GetInsertBlock();
    auto* endBB = llvm::BasicBlock::Create(llvm_, "ch.end", currentFn_);
    auto* sw = builder_.CreateSwitch(tag, endBB,
                                     static_cast<unsigned>(cases.size()));
    // Join incomings: default (payload-free / out-of-range) → tag-only hash;
    // each payload-bearing arm → its per-payload fold.
    std::vector<std::pair<llvm::BasicBlock*, llvm::Value*>> incoming;
    incoming.emplace_back(entryBB, tagMix);
    for (std::size_t ci = 0; ci < cases.size(); ++ci) {
        const sema::ChoiceCaseSymbol* cc = cases[ci];
        if (!cc || !cc->caseDecl || cc->caseDecl->payload.empty())
            continue;  // payload-free — arm collapses to the default.
        auto* armBB = llvm::BasicBlock::Create(llvm_, "ch.arm", currentFn_);
        sw->addCase(builder_.getInt32(static_cast<int>(ci)), armBB);
        builder_.SetInsertPoint(armBB);
        llvm::Value* caseH = tagMix;  // base: tag folded in once.
        for (std::size_t pi = 0; pi < cc->caseDecl->payload.size(); ++pi) {
            const ast::Param& pf = cc->caseDecl->payload[pi];
            // §9.2 / §35.7 (v0.307, #4652): a payload field marked `equality
            // skip` is excluded from the hash. The physical layout slot is
            // still present (layout is unchanged), but the field is not folded
            // into the case hash accumulator.
            if (pf.equality && pf.equality->isSkip) continue;
            // fix #4278 / #6169 / #6459 — the SAME resolution `emitChoiceEquality`
            // uses, so §8.3's hash-equality invariant cannot be broken by the
            // two folds disagreeing. See `choicePayloadTypeResolved`.
            sema::TypeRef pTy = choicePayloadTypeResolved(pf, choiceTy, instTy);
            llvm::Value* pfVal = builder_.CreateExtractValue(
                val, {static_cast<unsigned>(1 + ci),
                      static_cast<unsigned>(pi)}, "ch.pf");
            // The payload hash (which may itself emit control flow — a
            // string content hash, a nested record/choice fold) is emitted
            // inside this arm, so it runs ONLY under tag==ci.
            llvm::Value* pfH = emitValueHashCode(pfVal, &pTy);
            caseH = builder_.CreateAdd(
                builder_.CreateMul(caseH, builder_.getInt32(31)), pfH);
        }
        auto* armEnd = builder_.GetInsertBlock();
        builder_.CreateBr(endBB);
        incoming.emplace_back(armEnd, caseH);
    }
    builder_.SetInsertPoint(endBB);
    auto* phi = builder_.CreatePHI(i32(),
                                   static_cast<unsigned>(incoming.size()),
                                   "ch.hash");
    for (auto& [bb, v] : incoming) phi->addIncoming(v, bb);
    return phi;
}


// fix #10503 (§26.4 *Type-parameter binding* / §12 / §14.1, v0.361): the
// RECEIVER's INSTANTIATION for a member read — the class that DECLARES the
// member (`owner`) has its generic parameters bound to the RECEIVER's
// ARGUMENTS.
//
// §26.4: a type parameter binds POSITIONALLY ("the binding rule applies at
// any nesting depth"), and the RECEIVER's declared type names the owner's
// parameters in the RECEIVER's own vocabulary (`Pair<V, K>` for `pn` over
// `class Holder<K, V>`), so the owner's parameters must be bound to the
// receiver's ARGUMENTS BY POSITION — never by NAME (the two vocabularies
// collide, and under a permuted head they are unrelated). An owner that is an
// ANCESTOR of the receiver's class (an inherited member) binds through the
// inheritance clauses' base type arguments instead (§12 / §14.1).
//
// ONE implementation, TWO spellings. The `.` spelling (`Emitter::fieldAddr`)
// and the `?.` spelling (the storage-member arm of `LlvmBackend_Exprs.cpp`)
// read the member at the SAME instantiation — §7.5 rule 2: "`x?.M` resolves `M`
// as `x.M` does". Before this the `?.` spelling kept a SECOND copy of the
// binding, and it fired only for a `this`-rooted chain in a generic EXTENSION
// block (where the block's head names the receiver's arguments); a plain
// generic class's `this` has no head, so the `?.` member was read at the
// AMBIENT substitution — the enclosing class's own parameters, which collide
// with the owner's — and the member came out at the wrong specialization's
// layout (a different byte offset and a different member type).
//
// The substitution is installed by the CALLER for the layout computation and
// restored right after, so every other reader keeps the ambient one.
bool Emitter::receiverInstantiationSubst(
    const sema::TypeRef* recvTy, const sema::TypeSymbol* owner,
    std::unordered_map<std::string_view, llvm::Type*>& outSubst,
    std::unordered_map<std::string_view, const sema::TypeRef*>& outSema) {
    if (!recvTy || recvTy->kind != sema::TypeRef::Kind::Named ||
        !recvTy->declaration || !owner || owner->genericParams.empty())
        return false;
    if (recvTy->declaration == owner) {
        const std::vector<std::string_view> gpNames =
            sema::genericParamNames(owner);
        if (gpNames.empty() || gpNames.size() != recvTy->genericArgs.size())
            return false;
        for (std::size_t gi = 0; gi < gpNames.size(); ++gi) {
            if (!recvTy->genericArgs[gi]) continue;
            outSubst[gpNames[gi]] = lowerTypeRef(recvTy->genericArgs[gi]);
            outSema[gpNames[gi]] =
                resolveTypeParamRef(recvTy->genericArgs[gi]);
        }
        return !outSubst.empty();
    }
    // §12 / §14.1: an INHERITED member — the owner's parameters bind through
    // the inheritance clauses' base type arguments, never by position.
    return computeAncestorGenericSubst(recvTy, owner, outSubst, outSema);
}

// The bound is read only for a parameter the body leaves unbound. A parameter
// bound to another, still open parameter of an outer template stays open: its
// name says nothing about the scope that declares it.
const sema::TypeRef* Emitter::memberSurfaceType(const sema::TypeRef* t) {
    if (!isBareTypeParamRef(t)) return t;
    const sema::TypeRef* argument = resolveTypeParamRef(t);
    if (argument != t) return argument && argument->declaration ? argument : t;
    if (subst_.llvmTypes().count(t->headName())) return t;
    const sema::MethodSymbol* method =
        currentSpecMethodSymbol_ ? currentSpecMethodSymbol_ : currentMethod_;
    for (const sema::TypeRef* bound : symbol_queries::typeParameterBounds(
             t->headName(), method,
             method ? method->parent : thisReceiverOwner().type, ctx_))
        if (bound->declaration->kind == ast::TypeDeclKind::Class)
            return types_->substitute(bound, subst_.semaTypes());
    return t;
}


// fix #10576 (§7.5 rule 2 / §26.4, v0.361): the RECEIVER's TYPE for a member
// read — the ONE recovery the `.` spelling and the `?.` spelling use.
//
// §7.5 rule 2: "`x?.M` resolves `M` as `x.M` does" — so the `?.` spelling
// resolves the member at the SAME receiver the `.` spelling resolves it at,
// and it recovers the receiver's type the SAME way. Before this the `?.`
// spelling kept its OWN copy of the recovery beside the `.` spelling's copy,
// so the two could drift apart again: the copy the `?.` spelling had did NOT
// reach the receiver's OWN STATIC TYPE for a LOCAL receiver, and the member
// was read at the AMBIENT substitution — the TEMPLATE layout for a receiver
// whose class is generic (issue #10576's repro: the compiler ABORTED with an
// IR-verification failure).
//
// The recovery, in order:
//   1. the extension-block walk (`extensionReceiverChainType`) — a `this`-rooted
//      chain in a generic EXTENSION block, where the block's head names the
//      receiver's arguments (§26.4);
//   2. the receiver's OWN STATIC TYPE — the LOCAL receiver's case;
//   3. the extension block's HEAD for a `this` / `base` receiver that carries
//      no exprType (`extensionHeadThisType`) — null outside an extension block,
//      where the ambient substitution already binds the enclosing class's own
//      parameters.
//
// Null when the receiver has no type at all.
const sema::TypeRef* Emitter::memberReadReceiverType(const ast::Expr* target) {
    if (!target) return nullptr;
    // (1) the extension-block walk.
    if (const sema::TypeRef* walked = extensionReceiverChainType(target))
        return walked;
    // (2) the receiver's own static type — the LOCAL receiver's case.
    if (const sema::TypeRef* own = ctx_.exprType(*target)) return own;
    // (3) the extension block's head (`this` / `base`).
    return extensionHeadThisType(
        target, thisReceiverOwner().direct,
        !thisReceiverFrames_.empty() &&
            thisReceiverFrames_.back().fn == currentFn_,
        currentSpecMethodSymbol_, !subst_.semaTypes().empty(), ctx_);
}


llvm::Value* Emitter::fieldAddr(const ast::MemberAccessExpr& ma,
                       llvm::Type*& elemTy, llvm::Value** outRecvPtr) {
    auto* ms = storageMemberOf(ctx_.exprSymbol(ma));
    // per §14.1/§14.2 (issue #505): when `ms` is null, sema did not resolve
    // the member access (e.g. `x.v` where `x` is an unannotated lambda param
    // of a generic method call — sema typed `x` as the bare T TypeRef so it
    // could not look up field `v`). If the TARGET identifier has a
    // lambdaParamTypeHint_ for a concrete class TypeRef (injected by the
    // pre-pass in lowerCall), resolve the member by name from that class.
    if (!ms && ma.target) {
        if (auto* id = dynamic_cast<const ast::IdentifierExpr*>(ma.target.get())) {
            sema::Symbol* tSym = ctx_.exprSymbol(*id);
            auto hit = lambdaParamTypeHint_.find(tSym);
            if (hit != lambdaParamTypeHint_.end() && hit->second) {
                sema::TypeRef* hintTy = hit->second;
                if (hintTy->kind == sema::TypeRef::Kind::Named &&
                    hintTy->declaration) {
                    // Look up member by name on the hinted class/record.
                    for (sema::Symbol* m : hintTy->declaration->members) {
                        if (!m || m->name != ma.member) continue;
                        ms = storageMemberOf(m);
                        if (ms) break;
                    }
                }
            }
        }
    }
    // §9 / §12 / §14 (issue #590, follow-on to #585): when `ms` is null AND the
    // TARGET's static type is a bare GENERIC PARAMETER (`T` — a single-part Named
    // TypeRef with no declaration), sema could not resolve the nested member: a
    // field `_val: T` read as `_val.X` inside a generic method/ctor leaves `.X`
    // unresolved because `T` has no members at the declaration site. Inside a
    // MONOMORPHIZED body the active `subst_.semaTypes()` binds `T` to its
    // concrete type for this instantiation (e.g. `T → Pt`); resolve the member
    // by name on that concrete type's declaration so `_val.X` GEPs the
    // specialized record/class layout (without this the read fell through to
    // `ret 0` — the standalone `Container<Pt>.GX()` and the inherited
    // `Wrapper<Pt>` paths all read 0).
    if (!ms && ma.target && !subst_.semaTypes().empty()) {
        if (sema::TypeRef* tt = ctx_.exprType(*ma.target)) {
            if (tt->kind == sema::TypeRef::Kind::Named && !tt->declaration &&
                tt->astNode && tt->astNode->name &&
                tt->astNode->name->parts.size() == 1) {
                auto cit = substSemaFind(tt);
                if (cit != subst_.semaTypes().end() && cit->second &&
                    cit->second->kind == sema::TypeRef::Kind::Named &&
                    cit->second->declaration) {
                    for (sema::Symbol* m : cit->second->declaration->members) {
                        if (!m || m->name != ma.member) continue;
                        ms = storageMemberOf(m);
                        if (ms) break;
                    }
                    // #2445 (§14.2, v0.236): the substitution-site check for a
                    // property/field READ on a bare type-parameter receiver.
                    // The active `subst_.semaTypes()` binds the receiver's
                    // bare `T` to its concrete substituted type for THIS
                    // instantiation (e.g. `T → Pt`), and the loop above
                    // resolved the member by name on that substituted type's
                    // declaration. When the substituted type is a genuine
                    // record/class/choice/interface with a declaration but
                    // no member by that name exists, the substitution site
                    // IS where "no such member" is soundly decidable: the
                    // monomorphized body cannot be re-checked against any
                    // other substitution, and silently returning nullptr
                    // degrades the slot to a zero value via CG8's fall-
                    // through (#2547's generic "internal: codegen cannot
                    // read member...") — a silent wrong-value miscompile
                    // that the user has no way to trace back to the
                    // substituted type. Emit the spec-cited §14.2
                    // diagnostic here, naming the substituted type AND the
                    // type parameter so the user can either (a) add a
                    // `where T: <constraint>` that provides the member, or
                    // (b) correct the member name. The wording mirrors
                    // sema's #1078 reject (ExprTypecheck_Calls.cpp ~3095)
                    // so the two diagnostics are recognizably the same
                    // family. NOT fired for the substitution's own
                    // `declaration==nullptr` shape (e.g. a builtin
                    // declaration-less Named type like Array<T>, which has
                    // no member surface to look up) — that case is
                    // already covered by the CG8 fall-through diagnostic
                    // for the concrete builtin-family path. Likewise NOT
                    // fired for a `ma.member` that names a non-storage
                    // member (a method, event, property-getter without a
                    // backing field); such names are NOT in
                    // `declaration->members` by name, but a method-call
                    // form is sema-rejected upstream (#1078) and a
                    // property-getter read is handled by the
                    // property-read sibling site, not fieldAddr.
                    if (!ms && cit->second->declaration) {
                        // fix #10052 (§27.6 / §14.2, v0.361): a METHOD
                        // reference over a bare type-parameter receiver
                        // (`var f: (string) -> string := e.Get;` under
                        // `where T: IA, IB`) is not a field read: sema
                        // resolved the member (its symbol is a MethodSymbol),
                        // so the member IS on the receiver's surface through
                        // the bound (§14.2: "Inside the generic body, T's
                        // surface includes IFoo's members"). The #2445
                        // diagnostic below is about a member that is ABSENT
                        // from the substituted type's surface, so it must
                        // not fire for a member sema found: the §27.6
                        // method-reference path (CG60) lowers the reference.
                        if (dynamic_cast<const sema::MethodSymbol*>(
                                ctx_.exprSymbol(ma)))
                            return nullptr;
                        std::string_view subName =
                            cit->second->declaration->name;
                        ctx_.diagnostics().report(
                            Severity::Error, ma.span.begin,
                            std::string("no member `") +
                                std::string(ma.member) +
                                "` on substituted type `" +
                                std::string(subName) +
                                "` for type parameter `" +
                                std::string(tt->headName()) +
                                "`; the member is not part of `" +
                                std::string(subName) +
                                "`'s documented surface, or add a `where " +
                                std::string(tt->headName()) +
                                ": <constraint>` that provides this "
                                "member (\xC2\xA7""14.2, #2445)");
                        return nullptr;
                    }
                }
            }
        }
    }
    // #2445 (§14.2, v0.236): RESIDUAL DECLINED — a property/field READ on a
    // bare type-parameter receiver when `subst_.semaTypes()` is empty (the
    // generic method body is being validated independent of any
    // instantiation, or no caller in this compilation unit ever instantiates
    // it). Sema has no substitution information to consult, and codegen has
    // none either. The "is this member soundly decidable here?" question is
    // UNANSWERABLE at this site — the same architectural reason #1078's
    // sema-level allowlist was structurally unsound (Bezel generics are
    // monomorphized; sema runs ONCE, at the generic method's declaration
    // site, with no visibility into the unenumerable, open-ended set of
    // call-site type arguments). The original issue (#2445) explicitly
    // flagged this as a "residual, unresolved question — possibly a
    // 'worth a spec/rationale check' question per CLAUDE.md's
    // decline-with-reasons discipline, since this may be an intentional
    // consequence of the monomorphization design (comparable to C++
    // template bodies not being validated for dependent names until
    // instantiated)". A diagnostic here would also break legitimate
    // uses — confirmed live: a `Container<Pt>.GetX()` reading
    // `_val.X` on a bare-T field is emitted TWICE (once monomorphized
    // with `T → Pt` for the call site, and once for the dead
    // template-body IR-verification pass without substitution); the
    // template-body pass would trip this check on the legitimate
    // member read even though the monomorphized body resolves it
    // correctly. Per CLAUDE.md "decline-with-reasons, never silently"
    // discipline: the residual case is filed as a follow-up issue for
    // an owner/spec decision (whether the dead template body needs a
    // diagnostic at all, and if so what wording distinguishes it from
    // the substitution-site error). Today the existing CG8 fall-through
    // generic #2547 message continues to fire on this path for the
    // bogus-member case, so the silent-fallthrough miscompile is no
    // worse than the pre-#2445 state.
    if (!ms || !ms->parent || !ma.target) return nullptr;
    auto idxIt = fieldIndex_.find(ms);
    // CG-generic: for generic class field access (e.g. bd.value where
    // bd: Box<double>), set up the substitution from the target's exprType
    // so classStruct uses the correct concrete field types.
    auto savedSubst = subst_.llvmTypes();
    // §14.1 (#786): also save/build the SEMA-type substitution. The LLVM-type
    // map (subst_.llvmTypes()) alone is insufficient for a nullable VALUE field
    // `V: T?` — its layout (`{i8, value}`) is driven by subst_.semaTypes() in
    // lowerTypeRef's nullable bare-param branch, which falls to the `{i8, i32}`
    // placeholder when that map is empty. So a `Box<bool>` field force-unwrap
    // read `b.V!` GEP'd an i32 value and `br i32 %nv.val` failed IR verification
    // (i32 is not i1). Mirror recordBindings/#766/#768: install both maps.
    auto savedSemaTy = subst_.semaTypes();
    // fix #10151 (§26.4, v0.361): `this` in a generic extension body has no
    // exprType; its static type is the block's HEAD, so the receiver class's
    // parameters bind POSITIONALLY to the head's arguments below, not by
    // NAME from the block's binding (`extension Pair<V, K>` binds the block's
    // `V` to the receiver's FIRST argument, which is Pair's `K`).
    //
    // fix #10233 / #10211 / #10242 (§26.4, §12, §14.1, v0.361): a read through
    // a `this`- or `base`-rooted CHAIN in a generic extension body has its
    // receiver typed by `extensionReceiverChainType` — each step re-derived from
    // the member's declared type with the member's OWNER bound to the
    // receiver's arguments — not by sema's type, which spells the owner's own
    // parameter names (`Pair<V, K>` for `this.p`) and so resolves, by NAME,
    // through the block's binding to the wrong instantiation.
    //
    // fix #10576 (§7.5 rule 2 / §26.4, v0.361): the receiver's type is
    // recovered by the ONE routine BOTH spellings use
    // (`Emitter::memberReadReceiverType`), so the `.` spelling and the `?.`
    // spelling cannot drift apart again.
    const sema::TypeRef* targetTy = memberReadReceiverType(ma.target.get());
    if (targetTy) {
        if (targetTy->kind == sema::TypeRef::Kind::Named &&
            targetTy->declaration == ms->parent &&
            !targetTy->genericArgs.empty()) {
            // fix #3143 (§14.1 / §2.5, v0.254): ONE branch, reading the
            // parameter names from whichever source carries them. This used to
            // be an AST arm plus #428's separate imported arm, and they had
            // DRIFTED — only the AST arm ran the #828/#2014 `hasUnresolved`
            // recovery through `localGenericSubst_`, so an imported generic
            // receiver reached through a bare-parameter argument skipped it.
            //
            // fix #10503 (§26.4 / §12 / §14.1, v0.361): the binding itself is
            // the ONE routine both spellings use (`receiverInstantiationSubst`)
            // — the `.` spelling here and the `?.` spelling in
            // `LlvmBackend_Exprs.cpp` — so the two cannot drift apart again.
            std::unordered_map<std::string_view, llvm::Type*> newSubst;
            std::unordered_map<std::string_view, const sema::TypeRef*>
                newSema;
            receiverInstantiationSubst(targetTy, ms->parent, newSubst, newSema);
            if (!newSubst.empty()) {
                const std::vector<std::string_view> gpNames =
                    sema::genericParamNames(ms->parent);
                // §14.1 (#786): resolve a bare-param arg through the outer
                // subst (built BEFORE subst_.semaTypes() is replaced).
                // If any generic ARG is genuinely an unresolved type parameter,
                // try looking up the local's stored concrete substitution.
                // #828: detect this from the SEMA arg (a bare single-part Named
                // ref with no declaration — an actual type parameter), NOT from
                // the lowered LLVM type being i32. A concrete `int` arg also
                // lowers to i32, so the old `ty == i32()` test misfired on a
                // nested `Box<Box<int>>` / `Box<int>`: it read the inner instance's
                // legitimate `T = int` as "unresolved" and overrode it with the
                // OUTER local's substitution (`T → ptr`), loading the inner field
                // at ptr width (ret-ptr-vs-i32 IR_FAIL / a cast-assertion abort).
                bool hasUnresolved = false;
                for (std::size_t gi = 0; gi < gpNames.size(); ++gi) {
                    const sema::TypeRef* arg = targetTy->genericArgs[gi];
                    if (arg && arg->kind == sema::TypeRef::Kind::Named &&
                        !arg->declaration && arg->astNode &&
                        arg->astNode->name &&
                        arg->astNode->name->parts.size() == 1) {
                        // #2014 / §14: a bare-param arg (`Box<U>`) is only
                        // GENUINELY unresolved when the ACTIVE substitution does
                        // not already bind it. In a MONOMORPHIZED enclosing body
                        // (e.g. `Run<U>` specialized to U=long) the active subst
                        // resolves `U` to its concrete type, so `newSubst[param]`
                        // above is ALREADY the correct concrete layout type
                        // (lowerTypeRef(arg) honored subst_). Overriding it
                        // with localGenericSubst_ is wrong here: that map is keyed
                        // on the ENCLOSING method's param name (`U`), NOT this
                        // record's param (`T`), so classStruct(ms->parent) cannot
                        // find `T`, falls back to the i32 template layout, and GEPs
                        // the wrong specialized-struct offset — a garbage owned-
                        // field read → SEGV (`move box.f!`, #2014). Only when the
                        // param stays a bare param after resolution (the #828 case:
                        // no active binding, so we need the local's stored subst)
                        // do we fall through to the localGenericSubst_ lookup.
                        const sema::TypeRef* argR = resolveTypeParamRef(arg);
                        if (argR && argR->kind == sema::TypeRef::Kind::Named &&
                            !argR->declaration) {
                            hasUnresolved = true;
                            break;
                        }
                    }
                }
                if (hasUnresolved) {
                    // Chase through PostfixBangExpr/MemberAccessExpr to
                    // find the root local variable (e.g. root._left!._val
                    // peels !._left to reach `root`).
                    const ast::Expr* cur = ma.target.get();
                    const ast::Node* decl = nullptr;
                    while (cur && !decl) {
                        sema::Symbol* sym = ctx_.exprSymbol(*cur);
                        if (auto* loc = dynamic_cast<sema::LocalSymbol*>(sym))
                            decl = loc->decl;
                        if (!decl) {
                            if (auto* bg = dynamic_cast<const ast::PostfixBangExpr*>(cur))
                                cur = bg->operand.get();
                            else if (auto* sub = dynamic_cast<const ast::MemberAccessExpr*>(cur))
                                cur = sub->target.get();
                            else
                                break;
                        }
                    }
                    if (decl) {
                        auto lit = localGenericSubst_.find(decl);
                        if (lit != localGenericSubst_.end())
                            newSubst = lit->second;
                    }
                }
                // #428 / §14.1 / §2.5: this covers the IMPORTED generic type
                // too — no ast::TypeDecl, but TypeSymbol::genericParams has the
                // param names, so recordStruct/classStruct still produce the
                // correct specialized struct for field-index mapping.
                subst_.unscopedWrite().llvmTypes = std::move(newSubst);
                subst_.unscopedWrite().semaTypes = std::move(newSema);
            }
        } else if (targetTy->kind == sema::TypeRef::Kind::Named &&
                   targetTy->declaration &&
                   targetTy->declaration != ms->parent &&
                   !ms->parent->genericParams.empty()) {
            // §12 / §14 (issue #585): direct access of an INHERITED field
            // declared on a generic BASE (`ms->parent`) through a derived
            // instance (`targetTy` == Wrapper<Pt>). The branch above requires
            // targetTy->declaration == ms->parent, so it does not fire — without
            // a substitution classStruct(ms->parent) uses the T→i32 template
            // layout and the GEP/field type are wrong for a non-int base field
            // (read 0 / garbage). Bind the base's generic params to the concrete
            // arguments the derived class supplied (walking the base chain).
            //
            // fix #2840 (§12 / §14.1 / §2.5, v0.240): this branch used to
            // ALSO require `!targetTy->genericArgs.empty()` — i.e. the
            // receiver had to be a generic instantiation of its own. A
            // NON-generic derived class (`class D : Base<long>`) has no
            // generic args, so `d.v` / `d.tag` skipped the substitution
            // entirely and GEP'd `classStruct(Base)` under the EMPTY subst —
            // the T→i32 template layout — while `new D()` allocated the
            // correctly specialized derived struct. Writing `d.v` then stored
            // 8 bytes at the template's 4-byte-slot offset and silently
            // clobbered the following field (measured: `tag` read back 28,
            // the high half of the stored `long`); at `T = string` the same
            // mismatch produced an unlocated IR-verifier abort. The bare-
            // identifier twin of this access — `implicitFieldAddr`, fixed for
            // exactly this shape by #989 — already builds a synthetic
            // no-generic-args receiver TypeRef and calls
            // computeAncestorGenericSubst; this is the qualified-access path
            // doing the step its own sibling does. computeAncestorGenericSubst
            // seeds `curArgs` from `recvTy->genericArgs` against the
            // receiver's own param names, so an EMPTY-args non-generic
            // receiver is the 0 == 0 case and walks the chain correctly; it
            // returns false (leaving the substitution untouched) whenever the
            // chain cannot be resolved, so widening the guard cannot install a
            // wrong substitution.
            std::unordered_map<std::string_view, llvm::Type*> ancSubst;
            std::unordered_map<std::string_view, const sema::TypeRef*> ancSema;
            // fix #10503 (§26.4 / §12 / §14.1, v0.361): the ancestor branch of
            // the ONE binding routine both spellings use
            // (`receiverInstantiationSubst`) — it dispatches to
            // `computeAncestorGenericSubst` for an owner that is not the
            // receiver's own class.
            if (receiverInstantiationSubst(targetTy, ms->parent, ancSubst,
                                           ancSema)) {
                subst_.unscopedWrite().llvmTypes = std::move(ancSubst);
                // §14.1 (#786): install the parallel sema-type map so an
                // inherited generic-base nullable field also resolves.
                subst_.unscopedWrite().semaTypes = std::move(ancSema);
            }
        }
    } else if (!ms->parent->genericParams.empty()) {
        // fix #9977 (§14.1 / §12.1, v0.361): the receiver has NO static type —
        // the `this` / `base` keywords (sema attaches no exprType to either,
        // so the branch above cannot fire), and `classStruct(ms->parent)` fell
        // to the ERASED `T -> i32` template layout: `this._i` read an
        // inherited field of a CLOSED generic base (`class Mid: AbsG<string>`)
        // at the TEMPLATE's byte offset instead of the instantiation's — a
        // wrong ANSWER (the field sits at a different byte offset in the
        // object), not a crash. The receiver's static type is the ENCLOSING
        // class — `thisReceiverOwner` is THE one recovery of "whose body is
        // `this` in" — so ask it, and bind the ancestor's parameters to the
        // CLOSED instantiation the enclosing class's base clause induces.
        // (`base._i` is the same reader: the base instance IS at the closed
        // instantiation's layout, and the enclosing class's base clause names
        // it — measured broken on the base, `base._i` GEP'd `%class.AbsG`.)
        //
        // MERGE (the ambient map may already carry the enclosing class's own
        // parameter bindings, which the ancestor's map does not name) — the
        // same discipline as `implicitFieldAddr`'s twin above, including its
        // fix #10010 rule: a name the TWO maps share is the closed base's own
        // parameter, and the ancestor's map owns it.
        const auto* thisId =
            dynamic_cast<const ast::IdentifierExpr*>(ma.target.get());
        if (thisId && (thisId->name == "this" || thisId->name == "base")) {
            // fix #9977: the same candidate order as `implicitFieldAddr`'s
            // twin — the body's OWN owner (`thisReceiverOwner`: the frame a
            // body opened out of its own type's emission context pushes, the
            // accessor memos) first, the HOST function's own method second,
            // and the FIRST candidate that can PROVE the binding wins. The
            // order matters where the body's owner IS the class that
            // DECLARES the field (`class Sub: Box<string>` reading `Box<T>`'s
            // own field): the walk from `Box` is vacuous — the instantiation
            // is named by `Sub`'s BASE CLAUSE — so the HOST's class answers.
            const sema::TypeSymbol* hostCls = nullptr;
            if (currentFn_) {
                for (const auto& [sym, fn] : methodFns_)
                    if (fn == currentFn_ && sym->parent) {
                        hostCls = sym->parent;
                        break;
                    }
                if (!hostCls)
                    if (auto* m = owningReturns_->methodOf(currentFn_))
                        hostCls = m->parent;
            }
            const ThisReceiverOwner owner = thisReceiverOwner();
            // fix #10242 (§14.1 / §12, v0.361): the body of a GENERIC EXTENSION
            // block has neither (no `ms->parent`, and `owner.type` names the
            // extended class only once a binding is active), so the third
            // candidate is the extension head's own class — the receiver's
            // static type when `this` / `base` read a member inherited from
            // that class's generic base.
            const sema::TypeSymbol* headCls =
                (owner.direct && owner.direct->kind ==
                                     sema::TypeRef::Kind::Named)
                    ? owner.direct->declaration
                    : nullptr;
            // fix #10433 (§12 / §14.1, v0.361): the FIRST candidate is the
            // class of the METHOD whose body is being lowered
            // (`owner.methodClass`) — the RECEIVER's static type, and so the
            // class whose BASE CLAUSE names the ancestor's instantiation
            // (§14.1). The candidates below cannot name it when the body is
            // INLINED into a caller: the `currentFn_` reverse-lookup names the
            // CALLER's class, and the body's own owner names the PROPERTY's
            // declaring class (an inlined getter's owner). The order mirrors
            // `implicitFieldAddr`'s twin above, which already consults the
            // specialized/inlined method's own class first.
            const sema::TypeSymbol* methodCls = owner.methodClass;
            const sema::TypeSymbol* cands[4] = { methodCls, owner.type,
                                                 hostCls, headCls };
            for (int ci = 0; ci < 4; ++ci) {
                const sema::TypeSymbol* c = cands[ci];
                if (!c || c == ms->parent) continue;
                if (ci >= 1 && cands[0] == c) continue;
                if (ci == 2 && cands[1] == c) continue;
                if (ci == 3 && (cands[0] == c || cands[1] == c ||
                                cands[2] == c)) continue;
                sema::TypeRef synth;
                synth.kind = sema::TypeRef::Kind::Named;
                synth.declaration = const_cast<sema::TypeSymbol*>(c);
                std::unordered_map<std::string_view, llvm::Type*> ancSubst;
                std::unordered_map<std::string_view, const sema::TypeRef*>
                    ancSema;
                if (!computeAncestorGenericSubst(&synth, ms->parent, ancSubst,
                                                 ancSema)) {
                    continue;
                }
                // fix #10433: the RECEIVER's class MERGES like the body's own
                // owner does — the ancestor's binding wins per name (#10010)
                // and the ambient's own names (the receiver class's type
                // parameters) are kept, because the ancestor's map binds only
                // the ANCESTOR's parameters.
                const bool mergeCand =
                    (methodCls && c == methodCls) ||
                    (c == owner.type && owner.type != hostCls);
                if (mergeCand) {
                    // fix #10010 (§14.1 / §12.1, v0.361): the same rule as
                    // `implicitFieldAddr`'s twin above — the ANCESTOR's binding
                    // WINS over an ambient binding of the same SPELLING, because
                    // `computeAncestorGenericSubst` binds the ancestor's OWN
                    // parameters (`ms->parent`'s) and those describe the CLOSED
                    // instantiation the field's storage was laid out at. The
                    // ambient's binding of the same spelling may belong to a
                    // DIFFERENT type parameter (the READER's own `T`), which the
                    // flat name-keyed map cannot tell apart — and using it built
                    // the base's layout at the READER's argument, so the field
                    // was read at the wrong byte offset (issue #10010). The
                    // owner's own parameters, which the ancestor's map does not
                    // name, are still kept — the merge's purpose is unchanged.
                    for (const auto& [nm, ty] : ancSubst) {
                        subst_.unscopedWrite().llvmTypes[nm] = ty;
                        auto sit = ancSema.find(nm);
                        if (sit != ancSema.end())
                            subst_.unscopedWrite().semaTypes[nm] = sit->second;
                    }
                } else {
                    subst_.unscopedWrite().llvmTypes = std::move(ancSubst);
                    subst_.unscopedWrite().semaTypes = std::move(ancSema);
                }
                break;
            }
        }
    }
    if (idxIt == fieldIndex_.end()) {
        // Re-run classStruct to populate fieldIndex_ under the substitution.
        classStruct(ms->parent);
        idxIt = fieldIndex_.find(ms);
    }
    if (idxIt == fieldIndex_.end()) {
        // §22.12 / #213 / #747: a STATIC field (or static auto-property) has no
        // slot in the instance struct, so its FieldSymbol is absent from
        // fieldIndex_ even after classStruct() repopulates it. Return nullptr so
        // the caller falls through to staticFieldGlobal(), which reads/writes the
        // program-lifetime backing global — exactly the path a qualified
        // `Type._x` access already takes (the read in LlvmBackend_Exprs.cpp and
        // the write in lvalueAddr both have that fallback). Without this guard
        // the `idxIt->second` dereferences below run off end() and SIGSEGV the
        // compiler on an instance-receiver static access (e.g. `c._x` where
        // `_x: int` is `public static`).
        subst_.unscopedWrite().llvmTypes = std::move(savedSubst);
        subst_.unscopedWrite().semaTypes = std::move(savedSemaTy);
        return nullptr;
    }
    llvm::StructType* st = classStruct(ms->parent);
    subst_.unscopedWrite().llvmTypes = std::move(savedSubst);
    subst_.unscopedWrite().semaTypes = std::move(savedSemaTy);
    // CG29: a record is a first-class struct value, not a pointer. To take
    // the address of one of its fields, GEP the record's storage:
    //  - an addressable target (a record local/parameter) → GEP its slot
    //    directly, the natural value-type access;
    //  - an already-pointer target (a `this` pointer inside a record
    //    method) → GEP it as-is;
    //  - a temporary record value (e.g. a freshly returned record) → spill
    //    it to a stack slot and GEP that.
    if (ms->parent->kind == ast::TypeDeclKind::Record) {
        // §7.2 / §7.4 / issue #416: when the target is a NULLABLE record
        // (`b: Box?`, member-accessed after `if b <> null`), its storage is the
        // tagged {i8 hasValue; <record payload>} struct, not the bare record
        // struct. Sema permits this access (the §7.4 narrowing keeps the
        // declared type, which is still `Box?` at codegen); the payload lives at
        // tag-struct index 1, so GEP into the payload first and then the field.
        // A failed runtime null (hasValue=0) is the caller's `!`/narrowing
        // responsibility — fieldAddr just locates the field address.
        bool nullableRecordTarget = false;
        if (sema::TypeRef* tt = ctx_.exprType(*ma.target))
            nullableRecordTarget = isNullableRecordTy(tt);
        // The TAGGED nullable-record carrier layout for this record: {i8
        // hasValue; <record payload>} (§7.2 / #416). It is a LITERAL struct,
        // while a record's OWN layout is an IDENTIFIED one (`%record.P`) — so
        // the carrier and a bare record can never be the same LLVM type, even
        // when their element lists coincide (a record whose first field is a
        // byte and whose second is another record has the same SHAPE as a
        // carrier, but not the same type).
        llvm::StructType* carrier =
            llvm::StructType::get(llvm_, {nullablePrimHasValTy(), st});
        // CG29: prefer lvalue address so writes go to the original
        // memory (e.g. grid[2].Cells[x] := v must update grid[2],
        // not a stack copy). Fall back to lowerExpr for temporaries
        // (e.g. a freshly returned record value).
        llvm::Value* base = nullptr;
        llvm::Type* baseTy = nullptr;
        // The STORAGE type at `base` — the type of the value that lives there,
        // not of the pointer. It is what tells a TAGGED carrier slot from a
        // bare-record slot (see the §12.7 arm below).
        llvm::Type* storageTy = nullptr;
        // The struct the base pointer points at: the bare record struct, or the
        // tagged nullable-record struct when the target is a `record?`.
        llvm::StructType* baseStruct =
            nullableRecordTarget ? carrier : st;
        // fix #3090 (§12.7 / §8.6, v0.252): `o.X` where `o: Object` is
        // §12.7-narrowed to this record reads the BOXED record, whose storage is
        // the box payload two words into the wrapper. Checked ahead of the
        // localSlot arm, which short-circuits lvalueAddr (where the sibling hook
        // lives) and would otherwise StructGEP the `Object` SLOT — reading the
        // box pointer's own bytes as the record's first fields (measured: `o.X`
        // on a `Pt(7, 9)` printed 707433248, and the two-field arithmetic raised
        // OverflowException).
        llvm::Type* narrowedTy = nullptr;
        if (llvm::Value* np = narrowedBoxPayloadAddr(*ma.target, narrowedTy)) {
            base = np;
            storageTy = narrowedTy;
        } else if (llvm::AllocaInst* slot = localSlot(*ma.target)) {
            // §27.5: a captured record local lives in its shared cell.
            llvm::Type* ety = nullptr;
            base = boxedStorage(slot, ety);
            storageTy = ety;
        } else {
            base = lvalueAddr(*ma.target, baseTy);
            storageTy = baseTy;
            if (!base) {
                llvm::Value* obj = lowerThisAddrOr(*ma.target);
                if (!obj) return nullptr;
                if (obj->getType()->isPointerTy()) {
                    base = obj;
                } else {
                    llvm::Value* tmp = entryAlloca(obj->getType());
                    builder_.CreateStore(obj, tmp);
                    base = tmp;
                }
            }
        }
        if (!nullableRecordTarget && storageTy == carrier) {
            // fix #7088 (§12.7 / §7.4, v0.340): a §12.7-TYPE-NARROWED carrier.
            //
            // §12.7 (v0.340) flow-narrows the carrier of a successful `is T`
            // test to `T` inside the controlled block, and §7.4 (v0.340) places
            // that narrowing there. The narrowing retypes the READ, not the
            // STORAGE: `c`'s slot is still the tagged {i8, P} carrier, because
            // the carrier's DECLARED type is `P?`. The sema type of the target
            // is therefore the BARE record `P` — so `isNullableRecordTy` above
            // answers NO and the payload GEP was skipped, leaving the member
            // path to address the carrier's slot as if it held a bare record:
            // the field GEP then lands on the carrier's OWN layout, so
            // `c.Stock` read the `Sku` pointer's low half (measured: 2373392
            // where 5 was expected) and `c.Sku` read the tag byte as a string
            // pointer (malformed IR — "GEP base pointer is not a vector or a
            // vector of pointers" — and a SIGSEGV in the generated program).
            //
            // §12.7 "a narrowing converts nothing": a narrowing retypes the
            // carrier and converts no value, so the value still sitting in the
            // slot is the TAGGED carrier and the member read must take its
            // PAYLOAD. The same unwrap #7044 performs at the `with` site.
            //
            // The discriminator is the STORAGE, not the spelling: the address
            // this access resolves to really holds a tagged carrier (its LLVM
            // type is pointer-equal to `{i8, <this record>}`), so the payload
            // is where the record's fields live. A plain non-nullable record
            // source is NOT affected — its own layout is an IDENTIFIED struct
            // (`%record.P`), and the carrier is a LITERAL one, so the pointer
            // equality above can never hold for it (measured: a record whose
            // layout coincidentally IS `{i8, T}` — `record Outer(Flag: byte,
            // Value: Inner)` — keeps working unchanged). An UN-narrowed
            // `record?` target keeps the §7.4 path above, untouched.
            nullableRecordTarget = true;
            baseStruct = carrier;
        }
        if (nullableRecordTarget) {
            // Step into the payload (tag-struct index 1) to reach the bare
            // record struct, then GEP the field on it below.
            base = builder_.CreateStructGEP(baseStruct, base, 1, "nr.payload");
        }
        elemTy = st->getElementType(idxIt->second);
        return builder_.CreateStructGEP(st, base, idxIt->second);
    }
    llvm::Value* obj = lowerThisAddrOr(*ma.target);
    if (!obj) return nullptr;
    // issue #486 / §14.2: guard against emitting a StructGEP from a
    // non-pointer receiver.  This arises when the unspecialized body of a
    // generic method (e.g. `GetName<T>(x: T) where T: IHasName`) is lowered
    // with T's LLVM fallback type `i32`.  In that body `x` lowers to i32;
    // a StructGEP on i32 is malformed IR ("GEP base pointer is not a vector").
    // lowerVirtualPropertyGet already returned nullptr for the same receiver
    // (its !isPointerTy guard at line 1657), so we reach here only for
    // interface/abstract auto-properties that also live in fieldIndex_
    // (bodyKind==Auto for both interface and abstract class declarations).
    // Return nullptr here so the unspecialized stub emits `ret i32 0` — the
    // same safe no-op as emitMethodCall's #484 guard.  The specialized
    // monomorphized body (T = Person, T = Square, …) has a real ptr receiver
    // and is dispatched correctly by lowerVirtualPropertyGet before reaching
    // this path.
    if (!obj->getType()->isPointerTy()) return nullptr;
    // #1039: expose the lowered class-instance receiver pointer so a value-read
    // caller can dispose a fresh `new <class>()` temporary after extracting a
    // value result (otherwise the temp — owned by nothing — leaks).
    if (outRecvPtr) *outRecvPtr = obj;
    // §28.2 v0.135 / issue #621: checked disposal mode guard for stored-field
    // access through a class receiver. Only class instances carry a per-object
    // disposed flag (records are value types with no disposal lifetime).
    //
    // Skip when the target is `this` or `base`: inside an instance method the
    // method-entry guard (issue #601) already covers all `this`-qualified
    // accesses, so adding a second check here is redundant and would double-
    // raise on the FIRST field access in a disposed method (which is already
    // caught by the entry guard). This is a deliberate choice documented here.
    //
    // This guard fires for both READS (lowerExpr's CG8 path calls fieldAddr to
    // get the address, then loads) and WRITES (lowerStmt → lvalueAddr →
    // fieldAddr), so a single insertion covers both.
    if (checkedDisposal_ && ms->parent->kind == ast::TypeDeclKind::Class) {
        bool isThis = false;
        if (auto* tid = dynamic_cast<const ast::IdentifierExpr*>(
                ma.target.get()))
            isThis = (tid->name == "this" || tid->name == "base");
        if (!isThis) {
            unsigned fi = disposedFlagIndex(ms->parent);
            llvm::Value* flagAddr =
                builder_.CreateStructGEP(st, obj, fi, "cd.flag");
            llvm::Value* disposed = builder_.CreateICmpNE(
                builder_.CreateLoad(disposedFlagTy(), flagAddr),
                llvm::ConstantInt::get(disposedFlagTy(), 0), "cd.disposed");
            emitGuardThrow(disposed, "DisposedAccessException");
        }
    }
    elemTy = st->getElementType(idxIt->second);
    return builder_.CreateStructGEP(st, obj, idxIt->second);
}


// fix #1748 (§22.7 "Observing `this` during construction", recorded
// residual, v0.306): rules 1-3's static observation gate (checkDefiniteAssignment)
// rejects every UNSAFE `this`-observation it can SEE, but is explicitly "not a
// completeness guarantee" (the spec's own words, same bound as §22.13's cycle
// approximation): a virtual call reached through a non-virtual helper invoked
// after the gate, external code reached by an admitted `this`-escape that
// dispatches back, or a during-construction closure invocation (rule 3:
// "closures observe at invocation, not at capture" — deliberately NOT gated by
// rule 1) can all still read a field before its constructor-body assignment
// runs. None of those routes are visible to the DA pass — a closure body's
// field reads are exempt from the enclosing constructor's DA tracking by
// design (rule 3), and a helper/escape call site has no static link back to
// "am I being invoked mid-construction" — so the field read reaches codegen
// with no compile-time diagnostic. The spec's own runtime backstop: "a read of
// a non-nullable reference field still at that null watermark raises
// NullReferenceException (§31.4) in checked disposal mode (§28.2) and,
// unchecked, observes the watermark `null` with undefined behavior ... the
// same checked/unchecked split as use-after-dispose." Before this fix,
// checked-disposal mode had NO watermark guard at all: a program built with
// --checked-disposal segfaulted identically to an unchecked build instead of
// raising NullReferenceException (measured: a `this`-capturing closure
// invoked synchronously from the constructor body, reading a field before the
// statement that assigns it — SIGSEGV in both modes pre-fix).
//
// Scoped to non-nullable REFERENCE fields only (sema::isNonNullableReferenceType)
// — a value-typed or nullable field has a well-defined §7.9 default and is
// never reported, matching the spec's own "reference-typed field" wording.
// `elemTy->isPointerTy()` is a belt-and-braces match against the LLVM shape
// isNonNullableReferenceType predicts (a bare generic type parameter reads as
// a non-nullable reference type even before monomorphization; an
// unspecialized generic body's fallback lowering for such a field is not a
// pointer, so the guard correctly declines there rather than misreading
// fallback bits as an address).
//
// Gated on checkedDisposal_ only — not on "are we inside a constructor" or
// "inside a this-capturing closure" — matching the spec's checked/unchecked
// split and mirroring the existing checked-disposal DisposedAccessException
// guard's shape (fieldAddr, above, issue #621): in a checked build this fires
// on EVERY class/record instance-field read, regardless of whether it happens
// during construction. That is deliberately sound rather than merely
// sufficient: after construction completes, a non-nullable reference field
// can never legitimately be null (§7.9's definite-assignment guarantee), so
// the guard is a provably-false no-op on every ordinary post-construction
// read, and it closes all three residual routes above uniformly — the
// runtime VALUE being the null watermark is exactly the condition the spec
// names, independent of which route produced it. A narrower guard keyed to
// "lexically inside a constructor" would miss the helper-call and
// this-escape routes entirely, since neither is lexically inside the
// constructor body.
void Emitter::emitFieldWatermarkGuard(const ast::Expr& e, llvm::Value* val,
                                      llvm::Type* elemTy) {
    if (!checkedDisposal_ || diverged_ || !val || !elemTy) return;
    if (!elemTy->isPointerTy()) return;
    const sema::TypeRef* fty = ctx_.exprType(e);
    // fix #1748 follow-up (§7.10 "Generics and nullability", v0.306): a bare
    // type parameter `T` is only *conservatively* non-nullable. §7.10's own
    // words: "A field ... of bare type T ... follows §7.9's non-nullable-
    // reference rules ... since T may be instantiated non-nullable; *reads*
    // remain conservatively possibly-null per this section." That
    // conservatism exists to make §7.9's DEFINITE-ASSIGNMENT obligation sound
    // (the field must be assigned SOMETHING), not to claim every read is
    // non-null: `new Box<string?>(null)` assigns null legitimately, and
    // §7.10's "idempotent `?` under substitution" rule makes the substituted
    // field genuinely `string?` there — `sema::isNonNullableReferenceType`
    // itself has no way to see that (it reads the unsubstituted declared
    // TypeRef, which for a bare `T` field is always Named/no-declaration,
    // §7.10's own conservative default). Resolve through the active
    // monomorphization binding first — `resolveTypeParamRef` is the same
    // `subst_.semaTypes()` lookup already trusted elsewhere in this file for
    // the identical bare-T ambiguity (issue #567's hash-collection dispatch,
    // #568's nullable-value unwrap) — so a nullable instantiation's read
    // reports its true substituted type instead of T's declared-site
    // pessimism. Empirically confirmed, not assumed: `BEZEL_DUMP_IR=1` on
    // `new Box<string?>(null); var s := b.Get();` under --checked-disposal
    // shows `Box$Get$spec` as bare `getelementptr`/`load`/`ret`, byte-for-
    // byte the same shape the plain (unchecked) build already emits there —
    // no compare, because resolveTypeParamRef found subst_.semaTypes()["T"]
    // = `string?` and isNonNullableReferenceType declined on the nullable
    // result. If resolution does NOT find a binding (subst_.semaTypes() has
    // no entry for this name — an unspecialized generic body is already
    // excluded above by elemTy->isPointerTy(), i32 there, not ptr, so this
    // is only a genuinely unrelated/headless reference type, e.g. an
    // imported builtin whose name collides with no active generic param),
    // resolveTypeParamRef returns `fty` UNCHANGED and classification falls
    // through to isNonNullableReferenceType's existing, pre-#1748 posture
    // for that shape (the same one every other call site in this codebase
    // already relies on) — this fix adds no NEW guess in the raising
    // direction; it only stops MIS-guessing on the one shape (a resolvable
    // bare T) that #1748's original fix did not consider.
    // fix #9603 (§7.1 / §7.10 / §22.7, v0.361): `resolveTypeParamRef` resolves
    // a bare type parameter to its CONCRETE substitution and DROPS the `?` (see
    // its own comment), while §7.10's "`?` is idempotent under substitution"
    // keeps it: `T?` denotes the nullable form of the substituted `T`, so a
    // field declared `V: T?` is a NULLABLE field at every instantiation. The
    // stripped resolution turned `T?` into the non-nullable `string`, and
    // §22.7's backstop — which is scoped to "a read of a NON-NULLABLE
    // reference field still at that null watermark" — then raised
    // NullReferenceException on the field's legitimately-null value. Measured:
    // `class W<T> { public V: T?; public property EP: T? => V; }` read through
    // `w.EP` on a `W<string>` raised System.NullReferenceException in checked
    // disposal mode, where the same field read directly (`w.V`, no
    // substitution in scope) correctly yielded null.
    //
    // Resolve through the NULLABLE form (`nullableTypeParamConcrete`, #568 —
    // the same resolution the #567/#568 mechanisms use for a `T?` operand)
    // whenever the DECLARED type is nullable, so the classification below
    // reads the field's true nullability. The other arm is unchanged: a field
    // declared `V: T` (bare) still resolves to the concrete type, so the
    // guard still fires for a non-nullable reference instantiation and still
    // declines for a nullable one (`T` substituted at `string?`), exactly as
    // the #1748 follow-up measured.
    sema::TypeRef nullableSubst;
    if (fty && fty->nullable && nullableTypeParamConcrete(fty, nullableSubst))
        fty = &nullableSubst;
    else
        fty = resolveTypeParamRef(fty);
    if (!fty || !sema::isNonNullableReferenceType(fty)) return;
    emitGuardThrow(
        builder_.CreateICmpEQ(val, llvm::ConstantPointerNull::get(ptrTy())),
        "NullReferenceException");
}

void Emitter::emitCellSeedRetain(const llvm::AllocaInst* origSlot,
                                 llvm::Value* seed) {
    if (!origSlot) return;
    auto it = cellSeedRetainSlots_.find(origSlot);
    if (it == cellSeedRetainSlots_.end()) return;
    if (it->second == CellSeedKind::Closure)
        refs_->emitClosureRetain(seed);
    else if (it->second == CellSeedKind::String)
        refs_->emitStringRetain(seed);
    else if (it->second == CellSeedKind::StringSlots)
        retainStringSlots(seed);
    else  // TakenOver: the slot's reference is the cell's now
        builder_.CreateStore(
            llvm::ConstantPointerNull::get(ptrTy()),
            const_cast<llvm::AllocaInst*>(origSlot));
}

void Emitter::popErasedRefScope() {
    if (!erasedRefScopes_.empty()) erasedRefScopes_.pop_back();
}

bool Emitter::typeParamErasedAsReference(std::string_view name) const {
    for (auto it = erasedRefScopes_.rbegin(); it != erasedRefScopes_.rend(); ++it) {
        auto f = it->find(name);
        if (f != it->end()) return f->second;
    }
    return false;
}

llvm::Constant* Emitter::zeroLike(llvm::Value* v) {
    return llvm::ConstantInt::get(v->getType(), 0);
}

llvm::Constant* Emitter::minIntLike(llvm::Value* v) {
    unsigned bits = v->getType()->getIntegerBitWidth();
    return llvm::ConstantInt::get(
        v->getContext(), llvm::APInt::getSignedMinValue(bits));
}

// §9.2 "The `equality skip` clause" (v0.307) / fix #4643, cross-module
// follow-up: true when the record-storage member is removed from the
// auto-equality membership computation. Used by
// `collectRecordStorageForEquality` (and by `emitStructEquality` /
// `emitRecordHashCode`, which walk the FULL layout and need to know which
// physical slots to step over) to drop the member from the synthesized
// `=`/`<>`/`GetHashCode` while leaving it laid out — so reads, `with`,
// ToString and serialization still see it.
//
// Delegates to the ONE sema predicate (umbrella #3152). The first spelling
// of this helper recovered the clause by casting `Symbol::decl` to a
// PropertyDecl / FieldDecl, and for a positional field by index arithmetic
// back through `parent->decl`'s `positionalFields` — all three null for an
// IMPORTED member, so an imported record's skipped component was compared
// and hashed at the import while the exporter's own module excluded it
// (measured: `True` in-module, `False` across the boundary, on both `=`
// and `GetHashCode`). `sema::memberEqualitySkip` reads the symbol bit both
// collectors fill, so the two sides answer from one source.
bool Emitter::memberHasEqualitySkip(const sema::Symbol* m) {
    return sema::memberEqualitySkip(m);
}

sema::PrimitiveType Emitter::enumUnderlyingPrim(const sema::TypeSymbol* enumTy) {
    if (enumTy && enumTy->enumUnderlyingType)
        return enumTy->enumUnderlyingType->primitive;
    return sema::PrimitiveType::Int;
}

llvm::Type* Emitter::enumLlvmType(const sema::TypeSymbol* enumTy) {
    return lowerPrimitive(enumUnderlyingPrim(enumTy));
}

bool Emitter::enumIsUnsigned(const sema::TypeSymbol* enumTy) {
    return isUnsignedPrim(enumUnderlyingPrim(enumTy));
}

const sema::TypeSymbol* Emitter::enumOfConstant(const sema::Symbol* m) {
    if (auto* ec = dynamic_cast<const sema::EnumConstantSymbol*>(m))
        return ec->parent;
    return nullptr;
}

bool Emitter::typeRefIsUnsigned(const sema::TypeRef* rt) {
    if (!rt) return false;
    if (rt->kind == sema::TypeRef::Kind::Primitive)
        return isUnsignedPrim(rt->primitive);
    if (rt->kind == sema::TypeRef::Kind::Named && rt->declaration &&
        rt->declaration->kind == ast::TypeDeclKind::Enum)
        return enumIsUnsigned(rt->declaration);
    return false;
}

std::string Emitter::escapedSymbol(std::string_view prefix,
                                   std::string_view key) {
    std::string sym(prefix);
    static const char* const hex = "0123456789abcdef";
    for (unsigned char c : key) {
        const bool plain = (c >= '0' && c <= '9') ||
                           (c >= 'a' && c <= 'z') ||
                           (c >= 'A' && c <= 'Z') || c == '_' || c == '.';
        if (plain) {
            sym += static_cast<char>(c);
        } else {
            sym += '$';
            sym += hex[c >> 4];
            sym += hex[c & 15];
        }
    }
    return sym;
}

llvm::Constant* Emitter::fnValVtable() {
    return module_->getOrInsertGlobal(
        "bz_fnval_vtable", llvm::ArrayType::get(ptrTy(), 6));
}

void Emitter::stampFnValFormedType(llvm::Value* cellObj,
                                   const sema::TypeRef* formedTy) {
    if (!formedTy || formedTy->kind != sema::TypeRef::Kind::Function)
        return;
    builder_.CreateStore(
        fnSigDescriptorFor(formedTy),
        builder_.CreateStructGEP(runtimeTypes_.closureCellType(), cellObj, 7));
}

llvm::Value* Emitter::fnValToObjectView(llvm::Value* cell) {
    llvm::Value* view = builder_.CreateCall(
        runtime_.declare("bz_fnval_as_object", ptrTy(), {ptrTy()}), {cell},
        "fnval.obj");
    // The view of a statement temp's value is the same reference: a slot
    // that takes the view takes the temp's reference (`forward`), so the
    // result register follows the conversion (`followManaged`).
    if (lastManaged_ && lastManaged_->value() == cell)
        lastManaged_ = lastManaged_->rebased(view);
    // A consumer that lowered more since the cell was produced follows
    // the conversion from its own value (`followManaged`).
    lastFnView_ = {cell, view};
    return view;
}

llvm::Value* Emitter::fnValForObjectTarget(llvm::Value* v,
                                           const sema::TypeRef* declTy,
                                           const ast::Expr* init) {
    if (!v || !declTy || !init || !v->getType()->isPointerTy()) return v;
    const sema::TypeRef* t = resolveTypeParamRef(declTy);
    if (!t || t->kind != sema::TypeRef::Kind::Primitive ||
        t->primitive != sema::PrimitiveType::Object)
        return v;
    if (!isFnValuedExpr(*init)) return v;
    return fnValToObjectView(v);
}

void Emitter::noteFnAtObject(const ast::Expr* e, const sema::TypeRef* target,
                             bool namedSlot, bool scanned,
                             bool giveBack) {
    if (e && target && namedSlot) fnAtObjectKeep_.insert(e);
    if (e && target && scanned) fnAtObjectScan_.insert(e);
    if (e && target && scanned && giveBack)
        fnAtObjectScanGiveBack_.insert(e);
    if (e && target) fnAtObject_[e] = target;
}

bool Emitter::resolvesToObject(const sema::TypeRef* t) {
    t = t ? resolveTypeParamRef(t) : nullptr;
    return t && t->kind == sema::TypeRef::Kind::Primitive &&
           t->primitive == sema::PrimitiveType::Object;
}

bool Emitter::isFnValuedExpr(const ast::Expr& e) {
    const sema::TypeRef* s = resolveTypeParamRef(ctx_.exprType(e));
    if (!s || s->kind != sema::TypeRef::Kind::Function) return false;
    if (auto* bin = dynamic_cast<const ast::BinaryExpr*>(&e))
        if (bin->op == "??" && bin->left && bin->right) {
            const ast::Expr* r = bin->right.get();
            const bool rightKeeps =
                dynamic_cast<const ast::ThrowExpr*>(r) ||
                dynamic_cast<const ast::NullLiteralExpr*>(r) ||
                isFnValuedExpr(*r);
            return rightKeeps && isFnValuedExpr(*bin->left);
        }
    return true;
}

const ast::Expr* Emitter::fnObjectViewSource(const ast::Expr* e) {
    while (auto* te = dynamic_cast<const ast::TypeTestExpr*>(e)) {
        if (te->op != "as" || !te->operand || !te->testType ||
            !resolvesToObject(ctx_.resolvedType(*te->testType)) ||
            !isFnValuedExpr(*te->operand))
            break;
        e = te->operand.get();
    }
    return e;
}

bool Emitter::fnJoinArms(const ast::Expr& e, FnJoinArms& out,
                         bool underIf) const {
    const ast::Expr* arms[2] = {nullptr, nullptr};
    if (auto* bin = dynamic_cast<const ast::BinaryExpr*>(&e)) {
        if (bin->op != "??") return false;
        arms[0] = bin->left.get();
        arms[1] = bin->right.get();
    } else if (auto* c = dynamic_cast<const ast::ConditionalExpr*>(&e)) {
        arms[0] = c->thenValue.get();
        arms[1] = c->elseValue.get();
        underIf = true;
    } else {
        return false;
    }
    for (const ast::Expr* arm : arms) {
        if (!arm || fnJoinArms(*arm, out, underIf)) continue;
        if (fnOwnedRvalues_.count(arm)) {  // declared +1 (step F1)
            out.temp = true;
        } else if (isOwnedFnLocalRead(arm)) {
            out.local = true;
            if (underIf || !fnLocalReleasedBeforeTheFlip(arm))
                out.heldLocal = true;
        }
    }
    return true;
}

bool Emitter::fnJoinKeepsItsValue(const ast::Expr& e) const {
    FnJoinArms arms;
    return fnJoinArms(e, arms) &&
           (arms.local ? arms.heldLocal : arms.temp);
}

llvm::Value* Emitter::fnValFromObjectView(llvm::Value* obj) {
    return builder_.CreateCall(
        runtime_.declare("bz_fnval_from_object", ptrTy(), {ptrTy()}), {obj},
        "fnval.cell");
}

bool Emitter::protoFnType(const sema::TypeRef* t) {
    return t && t->kind == sema::TypeRef::Kind::Function;
}

// §7.2/§7.11 (#2888): the PAYLOAD type of the tagged `{i8 hasValue; T}`
// lowering of a nullable VALUE type, or null when `t` is not that shape.
//
// The test is on the LLVM shape, not a source category, because
// emitCompoundOp has only the lowered operands. It is exact: every nullable
// value type is built by `nullablePrimStructTy` / `nullableValueStructTy`
// with `StructType::get` — a LITERAL struct — while every class, record and
// choice is built with `StructType::create` and is therefore NAMED, and
// `decimal` itself is the named `%bz.decimal`. Restricting the payload to
// an integer / floating-point / `%bz.decimal` scalar is what emitCompoundOp
// and emitDecimalArith can actually operate on; a nullable record, choice
// or Guid payload (an aggregate) yields null and takes no lifted path.
llvm::Type* Emitter::nullableValuePayloadTy(llvm::Type* t) {
    auto* st = llvm::dyn_cast_or_null<llvm::StructType>(t);
    if (!st || !st->isLiteral() || st->getNumElements() != 2) return nullptr;
    if (st->getElementType(0) != nullablePrimHasValTy()) return nullptr;
    llvm::Type* pay = st->getElementType(1);
    if (pay->isIntegerTy() || pay->isFloatingPointTy() ||
        pay == runtimeTypes_.decimalStructType())
        return pay;
    return nullptr;
}

llvm::Constant* Emitter::nullablePrimNull(sema::PrimitiveType pt) {
    return llvm::ConstantAggregateZero::get(nullablePrimStructTy(pt));
}

// fix #3095 / §4.7 (v0.252): is `rt` the NULLABLE UNIT type `()?`? §4.7,
// verbatim: "Wrapping the unit type with `?` (yielding `()?`) is permitted
// by the grammar and produces an optional with two values, `null` and
// `()`." Two values is one BIT of state, so the tag alone carries the whole
// type — but the type still needs a REPRESENTATION, and before this fix it
// had none: `lowerTypeRef`'s `Kind::Unit` case returned LLVM `void`
// REGARDLESS of `nullable`, which is right for a unit RETURN type and wrong
// for every storage position. At a PARAMETER that void reached
// `entryAlloca` (bindParameters), and `CreateAlloca(void)` hits a
// `DataLayout` `llvm_unreachable` that this libLLVM build compiles to a
// hardware trap — `bezelc` died with SIGILL, no diagnostic, on a program
// §4.7 declares well-formed. `()?` is therefore a member of the nullable-
// VALUE-type family like every other optional over a value type, and joins
// it HERE so that the family's shared machinery (the all-zero `null`
// constant, the `{i8 1, …}` present wrap, the `= null` tag test, parameter
// /return/field passing) covers it with no per-site `()?` arm to forget.
// Its payload slot is one INERT byte (unitPlaceholderTy): §4.7 gives the
// unit type exactly one value, so no byte pattern distinguishes one `()`
// from another and the payload is never read — exactly the reasoning #1619
// already recorded for the unit LOCAL slot. Keeping the two-element shape
// (rather than a tag-only `{i8}`) is what makes the family's existing
// element-1 reads well-typed for `()?` too. // per §4.7
bool Emitter::isNullableUnitTy(const sema::TypeRef* rt) {
    return rt && rt->kind == sema::TypeRef::Kind::Unit && rt->nullable;
}

// fix #3527 (§4.7 *The unit type*, v0.283): the ONE spelling of "the
// STORAGE form of a lowered type". `lowerType`/`lowerTypeRef` answer LLVM
// `void` for exactly one thing — the unit type's `Kind::Unit` arm; every
// other arm answers a sized type — and `void` is not a legal alloca,
// parameter, struct-member or array-element type. Asking `DataLayout` for
// its size or alignment executes an `llvm_unreachable`, which in a release
// LLVM is a `ud2`: `bezelc` dies of SIGILL with NO DIAGNOSTIC, the worst
// outcome available. §4.7 gives the unit type exactly one value, so it
// carries no information and one inert byte is a faithful slot.
//
// Before this helper the substitution existed as an INLINE idiom, repeated
// per site, and `storageType`'s POSITIONAL RECORD FIELD arm simply did not
// have it — issue 3527: declaring `record R(A: int, U: ());` killed the
// compiler outright, no value of the record required.
//
// ROUTED THROUGH HERE — named rather than counted by grep (a grep for this
// helper's name also matches its declaration and the prose that discusses
// it, so the enumeration IS the inventory and a number beside it is a
// fourth thing to get wrong.  It has been wrong three times: "8 call
// sites", then a "reproducible recipe" that miscounted twice, then "12"
// when the true count was 14.  Do not add the number back):
//   `entryAlloca`; `lowerParamType`; `lowerParamTypeRef`; `storageType`'s
//   three member arms (positional field, body `FieldDecl`, auto
//   `PropertyDecl`); `collectSuspendLocals`' local-slot and for-loop-variable
//   arms (the state-machine frame planner — added by issue 3453, which is
//   where the missing one actually was, not a pre-existing site);
//   `lowerLambda`'s parameter arm (#3095); `lowerLocalDecl`'s slot (#1619);
//   and the ITERATOR ELEMENT TYPE at all four of its faces (fix #3537) —
//   `emitIteratorMethod` and `emitAsyncIteratorMethod` producer-side,
//   `lowerIEnumerableBuiltinFor` and `lowerAwaitFor` consumer-side.
//   `lowerLocalDecl`'s slot spelled the placeholder `i8()` where every other
//   site spelled it `unitPlaceholderTy()` — the same type, two names, which
//   is precisely the drift this helper closes.
//   The InlineArray ELEMENT position — `lowerTypeRef`'s `Kind::InlineArray`
//   arm (LlvmBackend_Layout.cpp), the ninth site — wraps the raw element
//   lowering in this helper before handing it to `ArrayType::get`, so a
//   unit-typed element (`[N]()`) lowers to `[N x i8]` instead of the
//   illegal `[N x void]` (fix #3528). Every earlier site here substitutes
//   at the TOP-LEVEL lowered type; this is the first one applied one level
//   down, at the element, which is why the top-level
//   `entryAlloca`/`bindParameters` guards never caught `[N]()` on their
//   own.
//   `fillOmittedParamDefaults`' `default(T)` arm (LlvmBackend_Assign.cpp,
//   fix #4665) — the OMITTED-argument default for a unit-typed parameter.
//   That arm deliberately lowers the PARAMETER's own annotation rather
//   than the `DefaultExpr`'s inner type (#1163), so it inherits the same
//   `void` and fed it to `Constant::getNullValue`, whose
//   `llvm_unreachable` is a `ud2` here. It is a storage-shaped position
//   for the usual reason: `lowerParamType` already put the placeholder
//   byte in the callee's signature, so the caller owes that byte.
//
// The four #3537 sites are ONE decision at four faces, not four decisions:
// the element type becomes the frame's `current_val` field, `Current`'s
// (slot 3) return type, the operand of every load/store against that field,
// and the callee type the CONSUMER builds for slot 3. Routing only the
// trailing field moves the trap to the `CreateStore` beside it; routing only
// the producer leaves the consumer calling `void (ptr)` where the producer
// emitted `i8 (ptr)`. Both were measured while fixing it.
//
// NOT ROUTED, DELIBERATELY — do not read the list above as "every `void`
// in the compiler now comes here":
//   * `buildStateMachineFrame`'s `extraTrailing` (Iterators.cpp) still takes
//     already-lowered types from its callers and does not substitute. Both
//     of its live callers now hand it a substituted element type (above), so
//     no `void` reaches it today — but a NEW caller passing a raw
//     `lowerTypeRef` result would trap again, in `StructLayout`.
//   * `lowerIEnumerableFor`'s element type (Stmts.cpp) — the USER-CLASS
//     `IEnumerable` consumer — derives `elemTy` from the class's own declared
//     `Current` member rather than from the interface's generic argument, and
//     a hand-written `Current(): ()` really is a `void`-returning function, so
//     the producer/consumer agreement that justifies the four sites above
//     does not hold there. Left alone deliberately; issue 3544.
//   * `emitValueToString`'s unit arm answers §8.5's `"()"` string, and its
//     caller only ROUTES a `Kind::Unit` operand there — a rendering
//     decision, not a storage-type one, so it is not this helper's
//     business.  (An earlier revision of this bullet said that arm
//     "materialises a VALUE (`ConstantInt::get(unitPlaceholderTy(), 0)`)".
//     It does not: the arm returns `lowerStringLiteral(...)`, and
//     `LlvmBackend_String.cpp` mentions `unitPlaceholderTy` only in a
//     comment.  The conclusion was right and the reason was wrong — which
//     is the third time this inventory has been corrected, so the reason
//     is now stated in terms of what the code returns.)
//   * The five signature-building sites `lowerTypeRef`'s own comment lists
//     as still calling the raw lowerings (extern/FFI parameter list, the
//     static-auto-property global, the imported indexer's parameter and
//     `value` lists, and the function-VALUE call's parameter list, #3137).
//
// Keep this inventory honest when you add a call: an enumeration that
// claims completeness it does not have is worse than no enumeration, because
// the next reader stops looking.
llvm::Type* Emitter::unitStorageTy(llvm::Type* ty) {
    return (ty && ty->isVoidTy()) ? unitPlaceholderTy() : ty;
}

// A nullable VALUE type — a value primitive (isNullablePrimTy), an enum
// (isNullableEnumTy), a record (isNullableRecordTy), a CHOICE
// (isNullableChoiceTy, fix #2447), a value-builtin
// (isNullableValueBuiltinTy, #1954), a VALUE-STRUCT BUILTIN
// (isNullableValueStructBuiltinTy, fix #2763 — Span/Range/JsonOptions/
// ExceptionInfo/ReadOnlyStringSpan), or the UNIT type (isNullableUnitTy,
// fix #3095). All lower to the tagged {i8 hasValue; T
// value} struct; the only difference is T (the primitive's LLVM type, i32 for
// an enum, the bare record struct, the bare choice struct, the
// value-builtin's lowering — i64 for DateTime/TimeSpan, i32 for
// DateOnly/TimeOnly, {i64,i64} for Guid — or unit's inert placeholder
// byte). All null/wrap/value-semantics sites key off this combined
// predicate.
bool Emitter::isNullableValueTy(const sema::TypeRef* rt) {
    return isNullablePrimTy(rt) || isNullableEnumTy(rt) ||
           isNullableRecordTy(rt) || isNullableChoiceTy(rt) ||
           isNullableValueBuiltinTy(rt) ||
           isNullableValueStructBuiltinTy(rt) || isNullableUnitTy(rt) ||
           // fix #8232 (stdlib §4.8 / §5, v0.355): the NULLABLE
           // `DictionaryEntry<K, V>` (synthetic or written) -- §5's
           // `ElementAtOrNull` forms its `T?` at a dictionary's element
           // type, and that type has no declaration. See the predicate's
           // own declaration for why it needs its own term.
           isNullableDictEntryTy(rt) ||
           isNullableTextWriterTy(rt) || isNullableI32BuiltinTy(rt);
}

bool Emitter::isNullableI32BuiltinTy(const sema::TypeRef* rt) {
    return rt && rt->nullable && rt->kind == sema::TypeRef::Kind::Named &&
           !rt->declaration &&
           (rt->headName() == "TextReader" || rt->headName() == "Encoding");
}

// narrow #7792 (stdlib §2.1 / §7.4, v0.355): `TextWriter?` — the nullable
// form of the built-in `TextWriter`, whose value is the i32 descriptor of
// a standard stream (isBuiltinTextWriterTypeRef). It lowers to the same
// tagged `{i8 hasValue; i32}` carrier as `int?`, and it is a MEMBER of the
// isNullableValueTy family so that every nullable-merge lowering keyed on
// that predicate (`??`, an `if` / `case` expression arm, `?.`, `!`,
// `= null`, the argument / return / field / element wraps, `default`)
// treats it as the value it is. Before this it reached the carrier only
// through lowerTypeRef's bare-type-parameter placeholder arm (the name is
// not a reserved built-in), and `n ?? Console.Error` fell to the "#1045
// non-nullable LHS" arm, returning the RAW carrier: a null `TextWriter?`
// then wrote through descriptor 0 (standard input) instead of the right
// operand. MEASURED on 1021a84f: `var n: TextWriter? := null;
// (n ?? Console.Error).WriteLine("ce");` wrote `ce` to fd 0.
bool Emitter::isNullableTextWriterTy(const sema::TypeRef* rt) {
    return rt && rt->nullable && isBuiltinTextWriterTypeRef(rt);
}

llvm::Constant* Emitter::nullableValueNull(const sema::TypeRef* rt) {
    return llvm::ConstantAggregateZero::get(nullableValueStructTy(rt));
}

llvm::Constant* Emitter::nullableUnitPresent(const sema::TypeRef* rt) {
    auto* st = nullableValueStructTy(rt);
    return llvm::ConstantStruct::get(
        st, {llvm::ConstantInt::get(nullablePrimHasValTy(), 1),
             llvm::ConstantInt::get(unitPlaceholderTy(), 0)});
}

// fix #10497 / §7.2 / §14.1 / §3.6 (v0.361): the ONE resolver for a
// COLLECTION ELEMENT's nullable-VALUE type AT THE CURRENT INSTANTIATION.
//
// A collection's element type inside a generic body is written `T?` — a
// NULLABLE BARE TYPE PARAMETER. `isNullableValueTy` cannot classify that
// shape (the parameter resolves to no known value type until the active
// monomorphization binds it), so a site that decides the element's SLOT
// REPRESENTATION from `isNullableValueTy(elemTyRef)` alone reads "not a
// nullable value" and keeps the BARE `T` value — while the runtime copies
// the ELEMENT SIZE, which is the CARRIER's (`{i8 hasValue, T}`).
//
// MEASURED (issue #10497): a generic class `H<T>` with an `Array<T?>`
// field, instantiated at `int`, stored `ys![1] := v` through the indexer
// setter, which allocated the element slot from the BARE `i32` value and
// then `bz_array_set(..., esz = 8)` copied EIGHT bytes out of that FOUR-byte
// stack slot (ASan: stack-buffer-overflow in `memcpy`). The read-back then
// took the payload's low byte as the hasValue tag and the slot's garbage
// as the payload — `3` for a stored `42` — and at `double` the tag byte
// was 0, so the element read back as `null`.
//
// The resolution is the #569 mechanism (`nullableTypeParamConcrete` over the
// active `subst_.semaTypes()`): `T?` -> the CONCRETE `int?`, whose
// carrier is `{i8 hasValue, i32}` — the SAME carrier the element SIZE
// (`collectionElemSize`) and the indexer-get LOAD (`lowerTypeRef`) already
// use at this instantiation. So the element's store and its load agree.
//
// Returns the concrete nullable-value type (a copy in `buf`) when the
// element IS one at this instantiation; nullptr otherwise — a reference
// element (a nullable reference is a plain pointer, §7.1), a plain value
// element, or a parameter with no active binding (the erased template
// body, whose placeholder carrier `lowerTypeRef` already fixes).
const sema::TypeRef* Emitter::nullableElemValueType(const sema::TypeRef* elemTyRef,
                                                     sema::TypeRef& buf) {
    if (!elemTyRef) return nullptr;
    if (isNullableValueTy(elemTyRef)) return elemTyRef;
    // fix #569 / §14.1: a BARE nullable type parameter (`T?`) inside a
    // monomorphized body — resolve it through the active substitution.
    if (elemTyRef->nullable &&
        elemTyRef->kind == sema::TypeRef::Kind::Named &&
        !elemTyRef->declaration && !subst_.semaTypes().empty() &&
        nullableTypeParamConcrete(elemTyRef, buf) &&
        isNullableValueTy(&buf))
        return &buf;
    return nullptr;
}

// fix #3095 / §4.7 / #1619: the LLVM type of a BY-VALUE PARAMETER slot.
//
// `lowerTypeRef` answers LLVM `void` for the unit type, which is correct at
// the one position `void` is valid — a function's RETURN type — and invalid
// at every other. A `void` PARAMETER is not merely useless: `bindParameters`
// allocas each by-value parameter, and `CreateAlloca(void)` reaches a
// `DataLayout` `llvm_unreachable` that this libLLVM build compiles to a
// hardware trap, so `bezelc` died with SIGILL and no diagnostic on
// `method Take(u: ())` (measured on 663a68e: exit 132, core dumped, with
// the trap in `DataLayout::getPrefTypeAlign` under
// `IRBuilderBase::CreateAlloca` under `bindParameters`). §4.7 gives the
// unit type exactly one value, so the parameter carries no information and
// one inert byte is a faithful slot — the SAME substitution #1619 already
// makes for a unit LOCAL, now made at the signature so caller and callee
// agree on the arity and types. The caller supplies the byte in
// `buildOrderedArgs`.
//
// `()?` never needs this: `lowerTypeRef` gives it the tagged `{i8, i8}`
// optional (isNullableUnitTy), which is an ordinary first-class type.
llvm::Type* Emitter::lowerParamType(const ast::Type* t) {
    llvm::Type* ty = lowerType(t);
    // `lowerType(nullptr)` also answers void, but that is "no type node"
    // (an unannotated parameter), which this substitution must not claim.
    return t ? unitStorageTy(ty) : ty;
}

llvm::Type* Emitter::lowerParamTypeRef(const sema::TypeRef* rt) {
    llvm::Type* ty = lowerTypeRef(rt);
    return rt ? unitStorageTy(ty) : ty;
}

void Emitter::collectInstanceStorage(const sema::TypeSymbol* t,
                                     std::vector<const sema::Symbol*>& out) {
    for (const sema::TypeSymbol* b : t->baseTypes) {
        if (b && b->kind == ast::TypeDeclKind::Class) {
            collectInstanceStorage(b, out);
            break;  // a class has at most one base class
        }
    }
    for (const sema::Symbol* m : t->members) {
        auto* fs = dynamic_cast<const sema::FieldSymbol*>(m);
        if (fs && !isStaticField(fs)) { out.push_back(m); continue; }
        // fix #2478 (§9.2/§22.8): isAutoPropertyStorageSymbol (not the bare
        // decl-dependent hasAstAutoPropertyDecl) so an IMPORTED auto-property
        // occupies its correct storage slot — see that helper's comment
        // for the confirmed memory-safety hazard this closes.
        if (sema::isAutoPropertyStorageSymbol(m, ctx_)) out.push_back(m);
        // per §24 (#1176): each INSTANCE event declaration (sync
        // or async) gets a compiler-generated owned backing field of type
        // EventSource<T> / AsyncEventSource<T>, laid out as a plain `ptr`
        // slot. Static events (static-init backed) are handled separately in
        // the staticEventGlobals_ path and must not appear here.
        if (auto* es = dynamic_cast<const sema::EventSymbol*>(m)) {
            // fix #2421 (§24/§2.8.2): eventIsStatic, not the bare
            // decl-dependent `ed->isStatic` — an IMPORTED (decl-null) event
            // was silently dropped here before, giving it no fieldIndex_
            // slot so a directly-typed/imported-base event's EventSource
            // lived at no offset.
            if (!eventIsStatic(es)) out.push_back(m);
        }
    }
}

bool Emitter::mergeAncestorGenericSubst(const sema::TypeSymbol* t) {
    std::unordered_map<std::string_view, llvm::Type*> add;
    std::unordered_map<std::string_view, const sema::TypeRef*> addSema;
    if (!ancestorGenericSubstAdditions(t, add, addSema)) return false;
    for (const auto& [nm, ty] : add) subst_.unscopedWrite().llvmTypes[nm] = ty;
    for (const auto& [nm, tr] : addSema)
        subst_.unscopedWrite().semaTypes[nm] = tr;
    return true;
}

// §9.1 / §9.2: a record's instance storage members in declaration order —
// non-static FieldSymbols (positional + explicit body fields) and
// auto-property PropertySymbols (body-record storage). The same ordering
// recordStruct lays out, and the order the value-semantics synthesis
// (Equals / GetHashCode / ToString) iterates. The struct LAYOUT must
// include every storage member — `equality skip` does NOT remove a
// member from the record's layout (the spec keeps it accessible for
// reads / ToString / serialization; it only opts it OUT of auto-`=`
// synthesis). Auto-equality uses the narrower
// `collectRecordStorageForEquality` helper below.
void Emitter::collectRecordStorage(const sema::TypeSymbol* t,
                                   std::vector<const sema::Symbol*>& out) {
    for (const sema::Symbol* m : t->members) {
        auto* fs = dynamic_cast<const sema::FieldSymbol*>(m);
        if (fs && !isStaticField(fs)) { out.push_back(m); continue; }
        // fix #2478 (§9.2/§22.8): isAutoPropertyStorageSymbol (not the bare
        // decl-dependent sema::hasAstAutoPropertyDecl) so an IMPORTED
        // record's auto-property occupies its correct storage slot —
        // see that helper's comment (near hasAstAutoPropertyDecl) for the
        // confirmed memory-safety hazard this closes.
        if (sema::isAutoPropertyStorageSymbol(m, ctx_)) out.push_back(m);
    }
}

// §9.2 (v0.307) / fix #4643: the narrower storage order used by the
// synthesized Equals / GetHashCode. Like `collectRecordStorage`, but
// drops every member marked `equality skip` — those members are
// present in the record's layout but excluded from auto-equality.
// Iterates alongside the layout order so the index used in
// `emitStructEquality` (which `extractvalue`s layout slots by their
// physical index) lines up with the layout even after skips: we
// advance the storage index alongside the layout index by emitting a
// placeholder for skipped slots. The caller (`emitStructEquality` /
// `emitRecordHashCode`) does this bookkeeping itself, so this helper
// returns the kept members in layout order — same physical index as
// recordStruct would assign them.
void Emitter::collectRecordStorageForEquality(const sema::TypeSymbol* t,
                                              std::vector<const sema::Symbol*>& out) {
    collectRecordStorage(t, out);
    out.erase(std::remove_if(out.begin(), out.end(),
                             [](const sema::Symbol* m) {
                                 return memberHasEqualitySkip(m);
                             }),
              out.end());
}

bool Emitter::isExtensionMethod(const sema::MethodSymbol* ms) {
    return ms && ms->extensionDecl != nullptr;
}

bool Emitter::isBuiltinExceptionType(const sema::TypeRef* tt) const {
    if (!tt || tt->kind != sema::TypeRef::Kind::Named) return false;
    return tt->declaration == nullptr;  // built-ins have no TypeSymbol
}

// #405 / §31.4: precise recognizer — `tt` resolves to one of the language-
// built-in exception types (it has a built-in vtable from
// setupBuiltinExceptions). Unlike isBuiltinExceptionType this checks the
// type NAME against the built-in exception set, so it does not match other
// declaration-less Named types (collections, primitives). Used by the
// owned-field / using-var auto-dispose paths to recognize a builtin
// exception held as an owned field/local (§28.5 / §28.10): such an object is
// an ordinary owned heap class instance (§31.1) and must be disposed +
// reclaimed when the owning slot's lifetime ends.
bool Emitter::isBuiltinExceptionTypeRef(const sema::TypeRef* tt) const {
    if (!tt || tt->kind != sema::TypeRef::Kind::Named) return false;
    if (tt->declaration != nullptr) return false;  // built-ins have none
    // The type NAME comes from the AST node (a TypeRef carries no name of
    // its own); match it against the built-in exception vtable set.
    const ast::Type* ty = tt->astNode;
    if (!ty || !ty->name || ty->name->parts.empty()) return false;
    return builtinVtable_.find(
               std::string(ty->name->parts.back())) != builtinVtable_.end();
}

// fix #8415 (§31.2.1, §31.4, v0.376): the READ-site recognizer — the free
// function `codegen::isBuiltinExceptionReceiver` in
// codegen/BuiltinExceptionReceiver.hpp — reads BOTH of the two name carriers
// a TypeRef carries (the AST node and the `importedName`), so it answers for
// the headless catch-arm ref AND for an IMPORTED module's built-in exception
// type. It is confined to the READ sites (§31.4's surface; `ToString`): the
// LAYOUT and DISPOSAL paths keep `isBuiltinExceptionTypeRef`, whose AST-node
// form does not reach an imported built-in exception type — treating that
// type as the built-in exception there made the CALLER release an instance
// the HOLDER releases again (a double free: #8415's F1).

// #595 / §12 / §31: detect whether a user-defined class or any of its user-
// class ancestors has a built-in exception type as a direct AST-declared base
// (e.g. `class ErrA: Exception`, or `class ErrB: ErrA` where ErrA: Exception).
//
// Built-in exception types have no user TypeSymbol (their TypeRef carries
// `declaration == nullptr` and they are absent from TypeSymbol::baseTypes —
// see ExprTypecheck.cpp line ~820).  We walk the AST TypeDecl::baseTypes list
// at each level of the user class hierarchy, matching base-type names against
// builtinVtable_.
//
// The FULL ancestor chain is checked (not just the direct base) because a
// multi-level user hierarchy (ErrB: ErrA, ErrA: Exception) must embed the same
// message-ptr prefix in ErrB's struct so byte offset 8 is uniform across the
// entire user-exception subtree.
//
// Returns the built-in exception base name (e.g. "Exception"), or "" if none.
//
// fix #2950 (§12 / §31.4 / §2.8.3 rule 4, v0.240): this used to BE the AST
// walk described above, and that walk answers "no built-in base" for every
// IMPORTED class — an imported symbol has no `ast::TypeDecl` at all, so the
// `td` cast is null and the loop finds nothing, silently. Because this is
// the predicate `classStruct` / `disposedFlagIndex` /
// `buildImportedGenericVtable` gate the §31.4 header on, the importer laid
// an imported exception subclass out WITHOUT the header (measured: exporter
// `{ptr,ptr,ptr,ptr,ptr,i8,i32}` = 48 B, importer `{ptr,i8,i32}` = 16 B),
// `calloc`'d 16 bytes, and then called the EXPORTER's own compiled
// constructor, which stored the field 28 bytes past the end of the block.
// The same `b->decl` gate on the ancestor step stopped the walk at the
// module boundary in the other direction too, so a LOCAL class deriving
// from an IMPORTED exception subclass lost the header as well.
//
// The walk now lives in `sema::builtinExceptionBaseOf`, which reads
// `TypeSymbol::builtinExceptionBase` — populated by Type Resolution for
// local types and restored by ModuleLoader from the artifact for imported
// ones — and falls back to the AST for anything that predates it. The name
// set there is `common::isBuiltinExceptionName`, i.e. the same
// `kBuiltinExceptionHierarchy` table `builtinVtable_` is built from
// (verified name-for-name identical), so this is not a widening.
std::string Emitter::directBuiltinExceptionBase(const sema::TypeSymbol* t) const {
    return std::string(sema::builtinExceptionBaseOf(t));
}

bool Emitter::hasBuiltinExceptionBase(const sema::TypeSymbol* t) const {
    return !directBuiltinExceptionBase(t).empty();
}

// fix #3120 (§12.7 / §8.6 / §17.4, v0.252): a CONCRETE non-nullable
// VALUE type whose `#3120` static-decision branch may answer `x is T` at
// codegen — primitive (non-string/non-Object), record, enum, value-builtin
// (DateTime/TimeSpan/DateOnly/TimeOnly/Guid), inline array (non-nullable,
// non-owning — the move-only `[N owned]T` is a §15.3 move-only and is not
// a static-decision candidate the same way the others are), and unit.
//
// EXCLUDES: a nullable value type (handled by the existing §12.7/§7
// nullable branch above — its `hasValue` is the answer); a reference
// location (`Object` / interface — the operand would lower to a pointer and
// never reach the non-pointer branch); a function TypeRef (reference type
// per §3.1/§5.1, would also lower to ptr); and a bare type parameter
// (Named with `declaration == nullptr`, the #490 unspecialized generic-
// template body that is never executed and for which `reportDroppedTest`
// deliberately stays silent — warning there would fire on dead code).
bool Emitter::concreteValueTypeOperand(const sema::TypeRef* rt) {
    if (!rt) return false;
    using K = sema::TypeRef::Kind;
    if (rt->nullable) return false;       // nullable value → existing branch
    switch (rt->kind) {
        case K::Primitive:
            // `string` and `Object` are reference types per §4.6 / §8.1.
            return rt->primitive != sema::PrimitiveType::String &&
                   rt->primitive != sema::PrimitiveType::Object;
        case K::Unit:
            return true;                   // () is a value type, §4.7
        case K::InlineArray:
            // Move-only `[N owned]T` boxes via §8.6's move-only exclusion
            // and is never the operand of a static-decision candidate the
            // way non-owning inline arrays are. The size-only comparison
            // below still yields the correct answer for it (the runtime
            // tag is irrelevant for a value-typed operand), so admit it.
            return true;
        case K::Named:
            // A bare type parameter (`T` in `Box<T>`) has no declaration;
            // the unspecialized body never executes (issue #490), so its
            // `is`/`as` has no concrete answer to produce. A Named value
            // type is a record/enum/value-builtin — the kinds `isBoxable
            // ValueType` covers (with the range builtin class sym, #3127)
            // and the §8.6 general-record/enum/value-builtin rules.
            return rt->declaration != nullptr;
        default:
            return false;                  // Function / Error / unclassified
    }
}

// fix #3120 (§12.7 / §8.6 / §17.4, v0.252): SHALLOW TypeRef identity, the
// relation a non-nullable VALUE-type operand's static `is T` decides on.
// Two concrete value types are identical when their kinds agree AND the
// kind-specific identity field matches: same primitive PrimitiveType, same
// Named declaration (records / enums / value-builtins), same Unit kind,
// same inline-array shape (ownedness + folded size + element base, per
// #2001's "size N is part of the type" rule, §15.1). Nullable is excluded
// at the call site (concreteValueTypeOperand). Type parameters / Function
// / Error / Object / String never reach this predicate (the call site
// gates on concreteValueTypeOperand on the operand only — the target
// `rt` is the type-test target, which is checked as-is and compared
// structurally: e.g. an interface target vs a value-typed operand is
// never identical here, so `int is IFoo` answers false).
bool Emitter::staticTypeIdentical(const sema::TypeRef* a,
                                  const sema::TypeRef* b) {
    if (!a || !b) return a == b;
    if (a->kind != b->kind) return false;
    using K = sema::TypeRef::Kind;
    if (a->kind == K::Primitive) return a->primitive == b->primitive;
    if (a->kind == K::Unit) return true;
    if (a->kind == K::Named) {
        // Two declaration-ful Named type refs are identical exactly when
        // they name the same declaration. A declaration-less Named type
        // ref (an imported / builtin synthetic head) is matched on its
        // `importedName` / `astNode->name` head as a stable substitute;
        // concrete value types the user spells (records, value-builtins,
        // builtin class syms) all resolve through `declaration`, which is
        // what the target of an `is T` test reaches.
        if (a->declaration && b->declaration)
            return a->declaration == b->declaration;
        return false;  // mixed or both declarationless — a generic-
                       // template shape that does not reach here; default
                       // to non-equal to keep the static decision local.
    }
    if (a->kind == K::InlineArray) {
        // §15.1: size N is part of the type. Ownedness distinguishes
        // (`[N]T` vs `[N owned]T`); size distinguishes when both fold to
        // the same N (the #2001 rule); element identity recurses into
        // staticTypeIdentical.
        if (a->arrayOwned != b->arrayOwned) return false;
        if (a->arraySizeValue >= 0 && b->arraySizeValue >= 0 &&
            a->arraySizeValue != b->arraySizeValue)
            return false;
        return staticTypeIdentical(a->arrayElement, b->arrayElement);
    }
    return false;
}

// narrow #4926 (§12.7 / §14, v0.307): generic-ARGUMENT identity for the
// builtin-collection static-decision branch in `lowerTypeTest`
// (LlvmBackend_Layout.cpp), which decides `x is Array<T>` / `LinkedList<T>`
// / `Dictionary<K,V>` / ... purely statically when the OPERAND's static
// type is itself a ground instance of a builtin collection (see that
// branch's header comment for why the erased-carrier shape the issue's
// own repro uses is NOT decided this way). `staticTypeIdentical` above
// deliberately answers `false` for a pair of declaration-less Named types
// (its own comment: "a generic-template shape that does not reach here")
// — but a builtin collection's element type can itself be another builtin
// collection (`Array<Array<char>>`), and for that shape `false` would be
// the WRONG answer, not just an imprecise one. This recurses through the
// declaration-less-Named case by HEAD NAME + arity (Bezel generics are
// invariant, §14 — no covariance, so a differing head or arity can never
// be the same type), falling back to staticTypeIdentical for every shape
// it already decides correctly (Primitive, Unit, InlineArray,
// declaration-ful Named — records/enums/value-builtins as element types).
bool Emitter::builtinCollectionArgIdentical(const sema::TypeRef* a,
                                             const sema::TypeRef* b) {
    if (!a || !b) return a == b;
    if (a->kind != b->kind) return false;
    if (a->nullable != b->nullable) return false;
    if (a->kind == sema::TypeRef::Kind::Named && !a->declaration &&
        !b->declaration) {
        if (a->headName() != b->headName()) return false;
        if (a->genericArgs.size() != b->genericArgs.size()) return false;
        for (size_t i = 0; i < a->genericArgs.size(); ++i)
            if (!builtinCollectionArgIdentical(a->genericArgs[i],
                                                b->genericArgs[i]))
                return false;
        return true;
    }
    return staticTypeIdentical(a, b);
}

// fix #9197 (§28.9 / §28.11 / §14.1, v0.359): the dictionary's VALUE
// type as the INSTANTIATION sees it — the ONE effective type the box's
// TAKE half (`boxValueNeedsStringRetain`) and its RELEASE half
// (`dictValueBoxFreer`) must AGREE on.
//
// Inside a MONOMORPHIZED generic body the dictionary's V is still the
// PLACEHOLDER type parameter (`T`) — a Named TypeRef with NO
// `declaration` — so both halves used to see "no per-V shape" and
// NEITHER fired: the box took no `+1` on the value's string fields, and
// the box went back with a plain `free(box)` that releases no string at
// all (issue #9197). Resolving V through the ACTIVE substitution fixes
// the PAIR: the same resolution `elementPolicyFor` does for the element
// slot (fix #4596, §28.11 / §14.1) and the owned-FIELD path does for its
// element (fix #816).
//
// The NULLABLE shapes keep the DECLARED type on purpose, so the two
// halves stay PAIRED:
//   * a DECLARED nullable V (`T?`) is the `{i8, T}` wrapper shape, and
//     the wrapper's release is decided on the DECLARED nullability;
//   * a DECLARED non-nullable V whose SUBSTITUTION is nullable is that
//     same wrapper shape at the instantiation.
// In both cases the box's release half stays on the plain thunk, so the
// take half must stay on "no retain" too: resolving the nullable
// substitution would give the generic path a release without its
// matching retain (a heap-use-after-free, MEASURED in this lane) or a
// retain without its matching release (a leak). Both are worse than the
// status quo, so the nullable V stays UNCHANGED.
//
// The non-generic path is byte-identical: a concrete V is returned
// unchanged here, and `resolveTypeParamRef` returns its argument
// unchanged for anything that is not a bare type parameter and outside an
// active substitution (fail-closed).
const sema::TypeRef* Emitter::dictValueTyEff(const sema::TypeRef* valTy) const {
    if (!valTy) return nullptr;
    if (valTy->nullable) return valTy;  // declared nullable: keep the declared shape
    if (valTy->kind != sema::TypeRef::Kind::Named || valTy->declaration)
        return valTy;  // not a bare type parameter: unchanged
    const sema::TypeRef* r = resolveTypeParamRef(valTy);
    if (!r || !r->declaration || r->nullable) return valTy;
    return r;
}

// fix #10586 (§14.1 / §7.2 / §4.8, v0.361): the dictionary's VALUE type
// as the INSTANTIATION sees it — the ONE type the value's CARRIER
// decision reads (the §7.2 tagged `{i8 hasValue; T}` lift, the boxing
// that follows it, and the carrier's own payload shape).
//
// Inside a MONOMORPHIZED generic body the dictionary's declared V is
// still the DECLARATION's PLACEHOLDER — and a NULLABLE placeholder
// (`T?`) names no value type of its own, so `isNullableValueTy(T?)` is
// FALSE: the §7.2 carrier test did not fire, the value was stored RAW
// (a bare `int` inttoptr'd into the slot the tagged carrier occupies),
// and the dictionary's value disposer — chosen for the SAME unresolved
// type — freed that bogus pointer as if it were a heap box.
// MEASURED (issue #10586): SEGV.
//
// §14.1 fixes the member's shape at the INSTANTIATION, not at the
// generic declaration, so the placeholder is resolved through the ACTIVE
// binding — #568's `nullableTypeParamConcrete`, which KEEPS the `?`
// (plain `resolveTypeParamRef` drops it, and the carrier needs it). The
// RESOLVED type is also what `nullableValueStructTy` /
// `wrapNullableValue` must read: the placeholder names no payload type
// of its own, so the carrier it asked for was the i32 placeholder struct
// rather than the instantiated one (`{i8, i64}` at `T = long`).
//
// This is the SAME resolution the dictionary-LITERAL path reads since
// #10128 (a literal's `["k": v]` value). A CONCRETE V (a non-generic
// dictionary) and any type outside an active substitution are returned
// unchanged, so every non-generic dictionary is byte-identical.
//
// NOT `dictValueTyEff` (above): that one keeps a DECLARED NULLABLE V
// unchanged on purpose, because the box's TAKE half and its RELEASE half
// must AGREE on the per-V string walking (#9197). The CARRIER decision
// is a different question — it asks which SHAPE the value has at the
// instantiation — so it gets its own resolution.
//
// Returns false (and leaves `out` untouched) for a CONCRETE V and outside
// an active substitution, so the caller keeps reading the DECLARED type
// and every non-generic dictionary is byte-identical.
bool Emitter::dictValueCarrierTy(const sema::TypeRef* valTy, sema::TypeRef& out) {
    if (!valTy || !valTy->nullable) return false;
    if (isNullableValueTy(valTy)) return false;  // a concrete carrier already
    return nullableTypeParamConcrete(valTy, out);
}

bool Emitter::isStringTypeRefNonNull(const sema::TypeRef* rt) {
    return rt && !rt->nullable &&
           rt->kind == sema::TypeRef::Kind::Primitive &&
           rt->primitive == sema::PrimitiveType::String;
}

// fix #9069 (§27.5 / §28.9, v0.359): is the resolved TypeRef `rt` the
// `string` primitive — the NULLABLE `string?` form INCLUDED? A `string?` is
// the SAME runtime-managed reference with a null state (§28.9), and every
// refcount helper (bz_string_retain / bz_string_release) is null-safe, so
// wherever a reference is TAKEN or DROPPED the two forms need the same
// treatment. isStringTypeRefNonNull above is the same question with the
// nullable form EXCLUDED — right where the nullability decides something
// else (a `var s: string;` slot's zero-initialisation), wrong where it
// only decides whether the value is a runtime-managed string at all.
bool Emitter::isStringTypeRef(const sema::TypeRef* rt) {
    return rt && rt->kind == sema::TypeRef::Kind::Primitive &&
           rt->primitive == sema::PrimitiveType::String;
}

// fix #568: is `name` a BUILTIN type name that lowerTypeRef recognizes (a
// collection / interface / task / FFI / value builtin / exception), as
// opposed to a user-chosen generic type PARAMETER? A bare single-part Named
// TypeRef with no declaration is either a type parameter (`T`) or one of
// these reserved builtins; the #568 nullable-type-param lowering must only
// intercept the former (a builtin nullable like `Subscription?` keeps its own
// ptr/value lowering through the switch below). Exception types are
// recognized via builtinVtable_, so this is a member (not static).
//
// SCOPE (fix #2757; the wording before #2743 — "Mirrors the name sets the
// lowerTypeRef Named-case branches enumerate" — was aspirational and had
// gone false, which is the whole defect). This predicate now holds NO name
// list of its own: the reserved-name set lives once, in the data-only
// registry — `common::isReservedBuiltinTypeName` in
// src/common/BuiltinRegistry.cpp, where the heap-pointer table and the
// non-heap Named-case table are both snapshot-pinned. #2757 was the THIRD
// drift of a
// hand-maintained duplicate of that set (after #1390 and #1406, the two
// defects whose fix created the registry): the copy here carried 59 names
// where the registry carried 65, so `isBuiltinTypeRefName("Stopwatch")`
// answered false and a plain `Stopwatch?` took the {i8,i32} placeholder,
// passing a `bz_stopwatch_t*` as `i32` to bz_stopwatch_is_running
// (IR-verify failure on a legal program). #2743 patched that by consulting
// the registry IN ADDITION TO the local list; deleting the list is what
// stops it drifting again — in either direction, since a name dropped from
// the registry no longer stays alive here. (The per-name provenance the
// deleted list carried — #620 Shared/Weak, #600 Channel/ChannelSender,
// #651 IGrouping, #647 Mutex/Lock/Semaphore/SemaphoreToken/Atomic/
// AtomicInteger, #974 TaskCompletionSource, #545 Buffer — is preserved in
// this file's git history; every one of those names is in the registry's
// heap table, so the entries themselves are not lost.)
//
// ⚠ THIS PREDICATE HAS THREE CONSUMERS, not one: lowerTypeRef's #568
// nullable-type-param branch, isBareTypeParamRef, and the generic-argument
// inference binding in LlvmBackend_Calls2.cpp (`if (cn.empty() ||
// !isBuiltinTypeRefName(cn)) return;`). Widening the registry set therefore
// widens what INFERENCE binds, not only what lowering intercepts — weigh
// all three when editing the registry tables.
bool Emitter::isBuiltinTypeRefName(std::string_view name) const {
    // #2757 / §7.1 / §14.1: the one reserved-name set (see the registry
    // header for why the test must be negative and why completeness is
    // load-bearing).
    if (common::isReservedBuiltinTypeName(name)) return true;
    // narrow #7792 (stdlib §2.1 / §7.4, v0.355): the built-in `TextWriter`
    // is a value — the i32 standard-stream descriptor — with its own
    // lowerTypeRef / nullableValueStructTy arms (isBuiltinTextWriterTypeRef
    // is the family predicate). It is in NEITHER registry table: the
    // non-heap table carries sema meaning this unit has not ruled on
    // (§17.7's closed-constructor arms, the Ownership `Borrowed` state of
    // a value-builtin construction, the value-builtin → primitive
    // conversion diagnostic), and the heap table would make it a `ptr`.
    // Without this row the declaration-less single-part name read as a
    // BARE TYPE PARAMETER to every consumer of this predicate:
    // isUnboundTemplateArg said `new Box<TextWriter?>(...)` was an
    // all-unbound template instantiation, so lowerNew installed no
    // substitution and allocated / constructed the ERASED `{ptr, i8, i32}`
    // while every read of `b.v` GEP'd the specialized
    // `{ptr, i8, {i8, i32}}` (an 8-byte read at offset 12 — ASan
    // heap-buffer-overflow, the stream written through descriptor 0).
    // The same name-keyed row the §7.9 field-default rule already carries
    // (DefiniteAssignment.cpp / Ownership.cpp, `n == "TextWriter"`).
    if (name == "TextWriter") return true;
    // fix #9787 (stdlib §7.1, v0.360): the abstract `Stream` is a heap
    // object reference (lowerTypeRef's Named case answers `ptr`, #1394), so
    // `Stream?` is a nullable REFERENCE, a plain pointer (§7.1). It is in
    // neither registry table, so the declaration-less single-part name read
    // as a BARE TYPE PARAMETER and `Stream?` took the `{i8, i32}`
    // placeholder, losing the pointer and dropping every store through a
    // narrowed `Stream?` receiver.
    if (name == "Stream") return true;
    // fix #9797 (stdlib §7.4 / §3.2, v0.360): `TextReader` and `Encoding`
    // are in neither registry table, so `TextReader?` / `Encoding?` read as
    // a bare nullable TYPE PARAMETER (the #9787 twin). Named here, as
    // `Stream` and `TextWriter` are; isNullableI32BuiltinTy gives each its
    // nullable carrier.
    if (name == "TextReader" || name == "Encoding") return true;
    // §31.4: a built-in exception type (Exception / a subtype). Kept local
    // because `builtinVtable_` is a live per-module map, not a duplicated
    // name list — it cannot drift from a table it does not copy.
    return builtinVtable_.find(std::string(name)) != builtinVtable_.end();
}

// #2603 / §28.9 / issue #401: the BORROWING list interfaces — IList<T> and
// IReadOnlyList<T>. Both are array-backed (same bz_array_t* as Array<T>) and
// borrowing (the holder does not own the elements, except the runtime-
// managed string +1 co-ownership), so an `owned` field of either static type
// routes through the IDENTICAL collection-disposal path as `owned Array<T>`:
// bz_array_free with the element disposer from elementPolicyFor (and the
// string-element-release thunk for a string element). IOwningList<T> is
// EXCLUDED here — it is the OWNING variant (its elements are owned by the
// holder) and is covered by isOwningListInterfaceName below (#2606).
bool Emitter::isBorrowingListInterfaceName(const sema::TypeRef* rt) {
    bool owning = false;
    return isListInterfaceName(rt, &owning) && !owning;
}

// #2606 / §28.11 / stdlib §4.5 / issue #401: the OWNING list interface —
// IOwningList<T>. It is array-backed (same bz_array_t* as OwningArray<T> —
// the only implementer per stdlib §4.5) AND owning: its elements are owned
// by the holder and disposed on the collection's Dispose (stdlib §4.5
// "Disposing an OwningArray<T> automatically disposes every element"). So an
// `owned` field of this static type routes through the collection-disposal
// path with collIsOwning=TRUE — bz_array_free frees the backing and the
// class-element disposer from elementPolicyFor(elem, owning=true) disposes
// each element, IDENTICAL to `owned OwningArray<T>`. (String elements are
// rejected at instantiation for owning collections per stdlib §4.4, so the
// borrowing-family string-element-release gate never applies here.) The
// `isOwningPrefixedName("IOwningList")` check used at the collIsOwning
// derivation sites returns FALSE (the prefix is "Owning", but the head
// starts with "I"), so this helper is also consulted there to mark the
// family owning.
bool Emitter::isOwningListInterfaceName(const sema::TypeRef* rt) {
    bool owning = false;
    return isListInterfaceName(rt, &owning) && owning;
}

// fix #2773 (rows A3/A4) / §8.3 / §8.4: does a value of `ty` carry the
// §8.3 OBJECT HEADER — the vtable whose fixed slots kEqualsSlot /
// kGetHashCodeSlot hold its `Equals`/`GetHashCode` pair?
//
// That is the property `lowerObjectEquals` / `lowerObjectGetHashCode`
// need, and it is the property a hash container needs in order to key on
// a REFERENCE. It is emphatically NOT implied by "lowers to `ptr`", which
// is why this is a named predicate rather than an `isPointerTy()` test at
// each site: a closure (§27.5), a `Shared<T>`/`Weak<T>` handle, an
// `IGrouping`, a `Subscription` and a nested builtin collection other than
// `Array<T>` are all pointer-shaped with NO vtable at offset 0 (since fix
// #6776, §8.2 v0.340, `Array<T>`, `StringBuilder` and `Mutex` DO carry a
// runtime-owned vtable word there), so dispatching slot 4/5 on
// one of them would be an indirect call through whatever bytes happen to
// sit there. `string` is excluded here too — it has its own header and its
// own §4.6 content equality; `lowerObjectEquals` still copes with a string
// arriving dynamically through an `Object`, which is why `Object` IS
// admitted.
//
// ── KNOWN FALSE POSITIVE, DELIBERATELY LEFT (fix #6207) ──
//
// (1) WHICH TYPE ANSWERS THIS FALSELY. `Range<T>`. `SemaContext::builtinClassSym`
//     (SemaContext.hpp) stamps EVERY builtin class name — `Range` included —
//     with `ts->kind = ast::TypeDeclKind::Class`, and marks the value builtins
//     (`Range` among them) `isValueBuiltin = true` WITHOUT changing that kind.
//     A `Range<T>` TypeRef KEEPS that declaration (TypeResolution_Names.cpp
//     re-attaches `ctx_.builtinClassSym("Range")`; most other value builtins
//     resolve with `declaration = nullptr`), so the `TypeDeclKind::Class` test
//     below admits it — even though a range's `{i64,i64,i64,i8}` storage has NO
//     vtable at word 0. `Start` is word 0, so a `Range` dispatched as a
//     reference is a fully-initialised integer read as a vtable pointer.
//
// (2) THIS IS DELIBERATE. #6207 fixed the dictionary-KEY path by giving
//     `buildValueHashTrampoline` / `buildValueEqTrampoline` (LlvmBackend_Calls3.cpp)
//     a `Range<T>` arm ahead of their `hasObjectHeaderEquality` dispatch, which
//     calls the `emitRangeStorageHash` / `emitRangeStorageEquals` pair #4126
//     introduced. Those two trampolines are the consumers for which the answer
//     "yes" is CORRECT: a key's stored identity is the §8.3 hash/equality pair,
//     which the arm supplies. The arms must stay ahead of this predicate, so the
//     predicate's own answer was left alone rather than narrowed.
//
// (3) MEASURED CONSEQUENCE OF NARROWING IT. A prior attempt at #6207 added a
//     `!ty->declaration->isValueBuiltin` carve-out and was REJECTED for a
//     SILENT-ACCEPTANCE INVERSION, because this predicate is load-bearing
//     beyond the trampolines. `collectionElemIsClass` (LlvmBackend_Disposal.cpp)
//     IS this predicate, reached through a different name, and the carve-out
//     flips it false for `Range`. Then `materializeArrayBackedSetLiteral`'s
//     opening `if (!collectionElemIsClass(setTy, 0)) return nullptr;`
//     (LlvmBackend_Setup.cpp) bails on a `Set<Range<int>>` literal, and
//     `lowerLocalDecl`'s #559 guard — the one whose code comment reads
//     "materialization failed; safe no-op", whose body is a bare `return;`
//     for a `Set`/`OwningSet` declared type (LlvmBackend_Setup.cpp) — then
//     DROPS the local's storage WITH NO DIAGNOSTIC OF ITS OWN. MEASURED: `var s: Set<Range<int>> := [1..5, 7..9];`
//     followed by a read of `s.Count` went from a compile-time rejection
//     carrying a located `#1070` diagnostic to an executable that exits 0 and
//     PRINTS NOTHING. That is the top defect class (a rejection deleted), and
//     it is why the false positive is recorded here instead of removed. The
//     #4642 incident documented in the comment block on
//     `collectionElemIsClass` (LlvmBackend_Disposal.cpp) is the same hazard one
//     level down and is the prior art for it.
//
// SCOPE OF THE CLAIM, so a later reader does not over-generalise it: the ~12
// non-comment call sites of this predicate are NOT all exercised by `Range`.
// What the carve-out measured was the SET-LITERAL path above. The sorted
// containers reject a `Range` earlier and on a different gate — stdlib
// §4.17/§4.18's `CompareTo` constraint (spec §14.2).
//
// `Array<Range<int>>` is NOT exempt from this predicate. An earlier revision
// of this note claimed the opposite — that the predicate is never consulted
// on this receiver's element — and that was MEASURED FALSE.
// `tryLowerCollectionInstanceCall` (LlvmBackend_Calls.cpp)
// builds `arrElemIsClass` as
// `… || hasObjectHeaderEquality(arrElemRef)` with
// `arrElemRef = recvTy->genericArgs[0]` — the receiver's ELEMENT — and
// consumes it at 13 sites (13 = every non-comment `arrElemIsClass` use in
// that file, excluding its own definition), including the
// `IndexOf`/`Contains` per-element
// `emitRemoveElementEquality` calls. That arm is reached by an `Array<T>`
// receiver (`!arrIsOwning` there is the `Array`-only gate), so the predicate
// IS asked about `Range<int>` on this path.
//
// It is not a live hazard there, and that was checked rather than assumed:
// an `Array<Range<int>>` with `Add` + `IndexOf` prints `2` and `1` and exits
// 0. But read that as "this consumer's BEHAVIOUR does not change", not as
// "this consumer is out of scope" — the carve-out's effect AT THIS SITE was
// not separately measured. Do not read "narrowing is safe for the other
// consumers" as measured; only the set-literal materialiser was.
bool Emitter::hasObjectHeaderEquality(const sema::TypeRef* ty) const {
    if (!ty) return false;
    if (ty->kind == sema::TypeRef::Kind::Primitive)
        return ty->primitive == sema::PrimitiveType::Object;
    return ty->kind == sema::TypeRef::Kind::Named && ty->declaration &&
           (ty->declaration->kind == ast::TypeDeclKind::Class ||
            ty->declaration->kind == ast::TypeDeclKind::Interface);
}

// fix #567 / §14.1: resolve a bare type-parameter TypeRef (a single-part
// Named with no `declaration`, e.g. `K` / `T`) to its CONCRETE substituted
// sema type via the active monomorphization binding (`subst_.semaTypes()`).
// Inside a monomorphized generic body the genericArgs of a collection type
// (`Dictionary<K, int>` / `Set<T>`) still carry the placeholder parameter;
// returning it unresolved makes hash-backed-collection dispatch select the
// string-key fast path instead of the concrete key/element's hash/eq
// (malformed IR / segfault — issue #567). Any non-type-parameter ref, or a
// type param with no active binding, is returned unchanged. Mirrors the same
// param-name lookup recordMemberTypeResolved / lowerNew's `new T()` path use.
// #1414 stage 4: const-qualified (pure reads of subst_.semaTypes()) so the
// `const` isFreshOwnedClassProducer wrapper can inject it as the shared
// ownership-facts core's TypeParamResolver hook.
// §2.8.2/§11.8 (#2359 bug 2c): a bare type-parameter TypeRef resolved
// through an IMPORTED constraint interface (e.g. `T.Zero()`'s return,
// or a constraint-static-operator operand, when the interface itself
// came from a dependency artifact) carries no `astNode` at all — same
// gap as bugs 2a/2b/2d (ModuleLoader's metadata-built TypeRef has only
// `importedName`). The old `astNode`-only guard left the param
// unresolved for exactly this shape, so the redirect below in
// lowerBinary saw `concrete == lt` (unsubstituted) and fell through to
// the primitive/placeholder intrinsic path — emitting a raw pointer
// `add` on two class-typed operands (malformed IR). Read the name via
// the shared alias-transparent `TypeRef::headName()` (falls back to
// `importedName`) instead, matching the fix shape used at the sema
// sites.
const sema::TypeRef* Emitter::resolveTypeParamRef(const sema::TypeRef* ty) const {
    if (!ty || ty->kind != sema::TypeRef::Kind::Named || ty->declaration ||
        subst_.semaTypes().empty() || ty->headName().empty())
        return ty;
    auto it = substSemaFind(ty);  // fix #8174 (§14.1)
    if (it != subst_.semaTypes().end() && it->second) return it->second;
    return ty;
}

// fix #568 / §14.1 / §7.1: given a NULLABLE bare type-parameter ref `ty`
// (`T?`), resolve `T` to its concrete substituted sema type and write a
// NULLABLE COPY of it into `out` (so isNullableValueTy / nullableValueStructTy
// see the concrete value type with the `?` still applied). Returns true when
// the parameter resolves; false otherwise (`out` left unset). Reuses the #567
// resolveTypeParamRef param-name lookup. `out` is a value the caller owns so
// the synthesized nullable variant lives only as long as the lowering call —
// we never mutate the cached concrete TypeRef (its non-nullable form must be
// preserved for the non-nullable `T`-typed sites).
bool Emitter::nullableTypeParamConcrete(const sema::TypeRef* ty, sema::TypeRef& out) {
    const sema::TypeRef* c = resolveTypeParamRef(ty);
    if (!c || c == ty) return false;  // unresolved param: nothing to do
    out = *c;
    out.nullable = true;
    return true;
}

// fix #3501 (§4.7 "The unit type" / §7.10 "Generics and nullability" /
// §14.1, v0.283): make the CALLEE's UNIT bindings visible to the §4.7
// argument rescue, without disturbing the substitution the argument
// EXPRESSIONS are lowered under.
//
// A constructor's argument expressions belong to the ENCLOSING scope, so
// `lowerNew` (#597) and `emitChainCall` deliberately lower them with the
// enclosing scope's substitution active, not the constructed class's. The
// §4.7 unit rescue runs in that same loop but asks a DIFFERENT question —
// "what type does the FORMAL have?" — and answers it through
// `resolveTypeParamRef` / `nullableTypeParamConcrete`, both of which read
// `subst_.semaTypes()`. For a formal whose declared type is the callee
// class's own type parameter monomorphized to `()` or `()?` (§7.10 lists
// "the unit type" among the substitutions `where T: value` admits), the
// binding that answers is exactly the one that swap removed: the formal
// stayed a bare `Named T`, neither the `Kind::Unit` nor the
// `isNullableUnitTy` test matched, and codegen reported the #1386 ICE on a
// program §4.7 and §7.10 both make well-formed.
//
// Only `subst_.semaTypes()` is touched — `subst_.llvmTypes()` (param name →
// LLVM type) is not read by either resolver, and leaving it alone keeps
// `subst_.llvmTypes().empty()`, which several sites branch on (notably
// `emitChainCall`'s #617 base-substitution block), answering exactly as
// before.
//
// Two gates, both taken from #3137's method-level pre-pass
// (LlvmBackend_Calls2.cpp), which solves the same problem for an EXPLICIT
// call-site type argument:
//   * UNIT-SHAPED bindings only. Installing a non-unit binding here would
//     resolve a `T?` formal early and strip the nullability the
//     `GetVal<int>(null, 42)` path (#885/#886) depends on keeping until
//     `applyMethodGenericSubst` runs.
//   * Names the enclosing substitution does NOT already bind. An enclosing
//     generic scope that happens to spell its own parameter with the same
//     name owns that name for the argument expressions; overwriting it
//     would lower them under the wrong `T`. Such a case keeps today's
//     behaviour — the loud #1386 ICE, not a silently different value.
void Emitter::carryCalleeUnitSubst(
    const std::unordered_map<std::string_view, const sema::TypeRef*>&
        calleeSema) {
    for (const auto& [name, ty] : calleeSema) {
        if (!ty || ty->kind != sema::TypeRef::Kind::Unit) continue;
        if (subst_.semaTypes().count(name)) continue;
        subst_.unscopedWrite().semaTypes[name] = ty;
    }
}

// fix #2743 / §14.1 / §7.1: is `t` a BARE GENERIC TYPE-PARAMETER reference
// (`T`) — a single-part Named ref with no declaration that is not one of the
// reserved builtin names? `nullableTypeParamConcrete` reports success for a
// substitution that maps one type parameter onto ANOTHER, still-unbound one
// (`T → U`, which happens when a specialization of an inner generic is built
// lazily from inside an OUTER generic's unspecialized template body). Such a
// resolution is NOT concrete, so callers that branch on
// `isNullableValueTy(resolved)` must not treat a false answer as "resolved to
// a reference type" — it is the unresolved/template case, and the placeholder
// lowering applies. Recognizes both TypeRef shapes a parameter reaches
// codegen in: the parsed `astNode` form and the cross-module `importedName`
// form (see resolveTypeParamRef / lowerTypeRef's Named case, #428).
//
// ⚠ This is a NEGATIVE name test, so its correctness depends on
// `isBuiltinTypeRefName` naming EVERY type the Named case lowers specially.
// A builtin missing from that set is classified here as a type parameter,
// and a concrete `Stopwatch` bound to `T` then takes the {i8,i32}
// placeholder where it must be a `ptr`. The test is necessarily negative —
// a type PARAMETER is defined by the absence of a declaration, so there is
// no positive registry of parameter names to test against; the hardening is
// therefore to keep the builtin set un-duplicable, not to invert the test.
// It had drifted by 17 registry names plus the Named-case deltas when this
// predicate was added (#2743); #2757 deleted the duplicate outright, so
// `isBuiltinTypeRefName` now derives entirely from
// common::isReservedBuiltinTypeName. Any new Named-case branch must extend
// the registry table (and its snapshot row) in the same commit.
// fix #8174 (§14.1, v0.355): may this declaration-less spelling be looked
// up in the active substitution BY NAME? A name that is not a built-in's
// can only be a type parameter. A name that IS one (`class Box<Guid>`)
// is the parameter only when the resolver bound THIS TypeRef to it
// (`TypeRef::isResolvedTypeParam`, recorded per (spelling, scope) by
// #6530); otherwise it is the built-in, written in a declaration where
// no such parameter is in scope (`Holder.G: Guid` read inside `Box`),
// and Box's binding `Guid -> int` must not retype it.
//
// A TypeRef with no `astNode` (module metadata, `importedName`) carries no
// resolver record, so the name stays the only evidence and the lookup is
// allowed — the behaviour before this fix.
bool Emitter::mayNameBoundTypeParam(const sema::TypeRef* t) const {
    return t && (!t->astNode || !isBuiltinTypeRefName(t->headName()) ||
                 t->isResolvedTypeParam());
}

std::unordered_map<std::string_view, const sema::TypeRef*>::const_iterator
Emitter::substSemaFind(const sema::TypeRef* t) const {
    return mayNameBoundTypeParam(t)
               ? subst_.semaTypes().find(t->headName())
               : subst_.semaTypes().end();
}

std::unordered_map<std::string_view, llvm::Type*>::const_iterator
Emitter::substLlFind(const sema::TypeRef* t) const {
    return mayNameBoundTypeParam(t) ? subst_.llvmTypes().find(t->headName())
                                    : subst_.llvmTypes().end();
}

bool Emitter::stringUnderActiveSubst(const sema::TypeRef* t) const {
    auto isStr = [](const sema::TypeRef* x) {
        return x && x->kind == sema::TypeRef::Kind::Primitive &&
               x->primitive == sema::PrimitiveType::String;
    };
    if (isStr(t)) return true;
    if (!isBareTypeParamRef(t)) return false;
    auto it = substSemaFind(t);
    return it != subst_.semaTypes().end() && isStr(it->second);
}

// fix #10493 (§14.1 / §14.2 / §7.5 rule 2, stdlib §2.18, v0.361): the
// ERASED TEMPLATE's reading of a NULLABLE bare type parameter `T?` — the
// `int?` the template's `{i8, i32}` placeholder carrier stands for. The
// active monomorphization resolves such a receiver to its concrete type
// (`resolveTypeParamRef`); the template has NO substitution, yet it is
// LIVE for the one binding that crosses a module boundary (`int`, see the
// #6933 / #5035 comments), so its `e?.ToString(..)` must lower as the
// `T = int` specialization does. Only a parameter of the method being
// emitted whose bounds are sound at i32 qualifies
// (`genericParamSoundAtI32ForPlaceholder`); otherwise nullptr.
sema::TypeRef* Emitter::templatePlaceholderNullableIntFor(
    const sema::TypeRef* t) {
    if (!t || !t->nullable) return nullptr;
    sema::TypeRef* p = templatePlaceholderIntFor(t);
    if (!p) return nullptr;
    sema::TypeRef* n = ctx_.makeTypeRef(*p);
    n->nullable = true;
    return n;
}

// fix #10477 (§14.1 / §14.2 / §27.6, v0.361): the ERASED TEMPLATE's
// reading of a bare type parameter `T` — the `int` the template's i32
// placeholder stands for. The NON-NULLABLE twin of
// `templatePlaceholderNullableIntFor` (fix #10493) and the SAME authority
// for the erased template's placeholder primitive: the erased body has NO
// active substitution, so the only question a value-shaped receiver can
// ask is "which primitive does this template's placeholder stand for",
// and `genericParamSoundAtI32ForPlaceholder` (the ONE resolver for that,
// also read by the direct call's primitive path) is its answer.
//
// The erased template is LIVE for the binding that crosses a module
// boundary (§14.1 / §11.8 — the exported `bz$M.Program$D` body), so a
// §27.6 reference formed in it must lower as the `T = int` specialization
// does — otherwise the exported body dispatches the placeholder as an
// object. Only a parameter of the method being emitted whose bounds are
// sound at i32 qualifies; otherwise nullptr.
sema::TypeRef* Emitter::templatePlaceholderIntFor(const sema::TypeRef* t) {
    if (!emittingGenericTemplateBody_ || !subst_.semaTypes().empty())
        return nullptr;
    if (!isBareTypeParamRef(t)) return nullptr;
    if (!templateGenericParamNames_.count(t->headName())) return nullptr;
    return genericParamSoundAtI32ForPlaceholder(
        ctx_, currentMethod_, t->headName());
}

bool Emitter::isBareTypeParamRef(const sema::TypeRef* t) const {
    if (!t || t->kind != sema::TypeRef::Kind::Named || t->declaration)
        return false;
    const bool astShape = t->astNode && t->astNode->name &&
                          t->astNode->name->parts.size() == 1;
    const bool importedShape = t->astNode == nullptr &&
                               !t->importedName.empty();
    if (!astShape && !importedShape) return false;
    if (!t->genericArgs.empty()) return false;  // `Foo<X>`, not a bare param
    return !isBuiltinTypeRefName(t->headName());
}

// fix #8946 / #9007 (§14.1, §27.5, §28.9, v0.359): THE ONE predicate that
// decides whether a lambda result typed by a bare type parameter takes the
// +1 string / closure MINT in this instantiation, shared by the mint
// (lowerLambda) and by every consumer that must agree with it
// (isPlusOneStringProducer's closure-call arm, isLambdaClosureReturnCall,
// collectStringReleaseEligible's copy arm). A producer/consumer
// disagreement is a leak (consumer misses a mint) or an over-release
// (consumer releases an unminted reference). Returns the concrete type the
// result substitutes to when, and only when, `t` is a bare `T` (NON-
// nullable, except that a DECLARED `T?` qualifies at a `string` /
// `string?` binding, fix #9120 below), `T` is bound here, is not a type
// parameter of the lambda's own callee, and its binding is a `string` or a
// function type. Otherwise nullptr. The generic-method reference thunk
// (makeGenericMethodThunk, fix #9721) reads it too, for its `string` mint.
// A lookup only, so const predicates may call it.
//
// fix #9118 (§14.1, §27.5, §28.9, v0.359): the binding may be a NULLABLE
// `string` (`T = string?`). A `string?` is the SAME runtime-managed
// reference as a `string` with a null state (§28.9) and `bz_string_retain`
// / `bz_string_release` are null-safe, so the two forms need the SAME
// mint — the decision belongs to the INSTANTIATED type, not to the
// nullability of the binding. The exclusion this widens was the
// producer/consumer disagreement of issue #9118: the lambda's own mint
// (this predicate, read by `lowerLambda` and by the block-bodied
// `emitReturn` twin through `currentLambdaReturnSemaTy_`) declined the
// nullable binding, so `lambda(): T => p` at `T = string?` returned a +0
// borrow, while the CALL SITE — which sees the instantiated `string?` —
// classified the closure call as a +1 producer
// (`isPlusOneStringProducer`'s closure-call arm) and RELEASED a reference
// the lambda never minted:
//     M<T>(p: T): () -> T { return lambda(): T => p; }
//     M<string?>($"fr-{j}")   ->  "refcount over-release (string)", rc 134
// The non-nullable `string` binding (the #8946 twin) and every other kind
// (an `int` binding takes no mint) are unchanged. A NULLABLE FUNCTION
// binding stays excluded: the closure mint's consumer
// (`isLambdaClosureReturnCall`) requires a non-nullable function type, so
// admitting one here would make the producer mint without its release.
//
// fix #9120 staging regression (§7.1, §14.1, §28.9, v0.360): a DECLARED
// `T?` result whose `T` binds to `string` / `string?` is minted too. At
// that binding `T?` is the same nullable `string` reference (§7.1), and
// the CALL SITE outside the generic sees only the instantiated
// `() -> string?` and releases its result like any `string?` closure
// result (isPlusOneStringProducer's closure-call arm, #2196 "nullable OR
// non-nullable"), so a +0 borrow from `lambda(): T? => p` was dropped
// twice ("refcount over-release (string)"). The over-release was masked
// only while the §17.13 discard `_ := r;` disarmed the bound local's
// release; fix #9538 made that discard a read, which exposed it. The
// consumers inside the generic read the same predicate, so a declared
// `T?` at a `string` binding now takes exactly the verdicts the
// non-nullable `T` twin takes there (fix #8946). A declared `T?` over any
// other binding (a value type's tagged carrier, a nullable function)
// stays unminted, exactly as before.
const sema::TypeRef* Emitter::mintedBareTypeParamResult(const sema::TypeRef* t) const {
    if (!t || subst_.semaTypes().empty() ||
        !isBareTypeParamRef(t) ||
        lambdaCalleeOwnTParams_.count(t->headName()))
        return nullptr;
    auto it = subst_.semaTypes().find(t->headName());
    if (it == subst_.semaTypes().end() || !it->second)
        return nullptr;
    const sema::TypeRef* sub = it->second;
    const bool isString =
        sub->kind == sema::TypeRef::Kind::Primitive &&
        sub->primitive == sema::PrimitiveType::String;
    if (isString) return sub;  // the NULLABLE form included (fix #9118)
    if (t->nullable) return nullptr;  // only a `string` binding (above)
    if (sub->nullable) return nullptr;
    return sub->kind == sema::TypeRef::Kind::Function ? sub : nullptr;
}

// fix #5242 / fix #3143 (§14.1, v0.313): THE one "is this generic argument
// a still-unbound template parameter?" predicate behind the `allUnbound`
// erasure decision. A generic record/choice/class instantiation whose args
// are ALL unbound (`new Box<T>` inside the template body of `Make<T>`) is
// laid out as the ERASED template struct, everything else is specialized.
// lowerNew (LlvmBackend_Exprs2.cpp) and lowerTypeRef's generic-record and
// generic-choice branches (LlvmBackend_Layout.cpp) MUST answer the same way
// for the same TypeRef (#3143: a value built as `%record.Box` stored through
// a `%record.Box$spec0` signature, or vice versa, fails IR verification), so
// all three call this rather than open-coding the test.
//
// An unbound parameter is a single-part, declaration-less Named ref with no
// generic args of its own (#787: `Array<int>` is concrete) that the active
// substitution does not bind. A BUILTIN class (`Stopwatch`,
// `StringBuilder`, `CancellationTokenSource`) has that same shape — it has
// NO `TypeSymbol` declaration — so before #5242 `Box<Stopwatch>` was
// classified unbound at every site, erased to the T→i32 placeholder
// layout, and its 8-byte builtin pointer was stored into / read from a
// 4-byte slot (ASan stack/heap-buffer-overflow). `isBuiltinTypeRefName` is
// the same reserved-name exclusion `isBareTypeParamRef` applies.
bool Emitter::isUnboundTemplateArg(const sema::TypeRef* arg) const {
    if (!arg || arg->kind != sema::TypeRef::Kind::Named ||
        arg->declaration || !arg->astNode || !arg->astNode->name ||
        arg->astNode->name->parts.size() != 1 ||
        !arg->genericArgs.empty() ||
        subst_.llvmTypes().count(arg->headName()))
        return false;
    return !isBuiltinTypeRefName(arg->headName());
}

// fix #3770 / #3768 (stdlib §4.8 / §28.9, v0.286): the ONE predicate for
// "this dictionary V is stored BOXED as a struct" (malloc'd, one heap
// block per value, holding the value's own LLVM struct bytes) rather than
// encoded inline into the pointer-sized slot (a scalar via ptrtoint, or a
// raw pointer for string/class — a borrow, never boxed).
//
// Before #3770/#3768, THREE separate call sites each re-derived this
// decision with their OWN narrower spelling — `decodeDictValueAt`
// (LlvmBackend_Stmts.cpp) had already been unified onto
// `valLlvm->isStructTy()` by fix #3758, but
// `dictValueBoxFreer` (LlvmBackend_Disposal.cpp — the DISPOSAL side) still
// tested `valIsRecord || valIsNullableVal`, and `lowerDictValuesFor`
// (LlvmBackend_Stmts.cpp, `for var v in d.Values`) carried a THIRD,
// independent inline copy of the same narrow test. Both excluded a
// struct-lowering V that is neither a record nor a nullable value type —
// i.e. a `choice` (value-like OR one that merely holds a class-typed
// BORROW field: choiceStruct lowers every classification to a bare LLVM
// struct, §35.4/§35.1) — so a `Dictionary<K, Choice>` leaked every
// entry's box on disposal (#3770) and `for var v in d.Values` crashed the
// IR verifier (`Trunc only produces integer`, #3768) exactly as the
// decode side did before #3758.
//
// All three sites now read THIS predicate instead of re-deriving their
// own, so they cannot drift apart again. `isStructTy()` is a strict
// superset of every predicate it replaces here (a record's and a nullable
// value type's LLVM lowering both already imply `isStructTy()`), so this
// widens what each site ADMITS without narrowing anything any of them
// already handled — see each call site's own comment for its
// object-parity measurement.
//
// fix #10092 (spec §15.1 / §3.2, stdlib §4.8, v0.361): the predicate is
// now "is this V an AGGREGATE too wide for the pointer-sized slot", not
// "is it a struct". An INLINE ARRAY `[N]T` is a value type (§3.2: "Records,
// enums, choices, primitives, inline arrays (`[N]T` ...) and the unit type
// are value types") and stdlib §4.8's `Dictionary<K, V>` admits any V — but
// an inline array lowers to the LLVM ARRAY type `[2 x ptr]`, NOT a struct,
// so the struct-only test read it as a SCALAR that fits in the slot: the
// store emitted `zext [2 x ptr] → i64 → inttoptr` and the load
// `ptrtoint → trunc → [2 x ptr]`, and the IR verifier rejected both
// ("ZExt only operates on integer", "Trunc only produces integer") —
// MEASURED on r30-c1, issue #10092's repro
// (`Dictionary<int, [2]string>`, 200 iterations).
//
// `llvm::Type::isAggregateType()` is exactly "a struct OR an array" — the
// two aggregate lowerings a value type can have (a record / nullable value
// type / choice lowers to a struct; an inline array lowers to an array) —
// and both are too wide for the slot, so both are heap-boxed. Every other
// V keeps its old answer: a scalar (int, bool, enum, decimal's parts) is
// not an aggregate; a string / class pointer is not an aggregate. So the
// widening ADDS exactly the inline-array V and narrows nothing.
//
// The predicate's NAME is historical (it was struct-only when #3770 wrote
// it); it is left alone so the ONE decision keeps ONE spelling in the
// sites that read it — the widening is what changed, not the name.
bool Emitter::dictValueIsBoxedStruct(llvm::Type* valLlvm) {
    return valLlvm && valLlvm->isAggregateType();
}

}  // namespace bezel::codegen
