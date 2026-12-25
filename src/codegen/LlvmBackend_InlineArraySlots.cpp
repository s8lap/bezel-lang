#include "codegen/LlvmBackend_impl.hpp"
#include "codegen/ExprQueries.hpp"
#include "codegen/RefCounting.hpp"
#include "codegen/SymbolQueries.hpp"

#include <algorithm>

// #9543 (§37.8 *Held while referenced*, §15.1, §41.1, v0.375): the slots of
// an inline array of strings. The rule and its four parts are stated at the
// declarations (LlvmBackend_impl.hpp, `holdsStringSlots`). Everything in this
// file is decided by the TYPE of the array and by the POSITION of the value
// (stored, or only read); nothing asks how a source expression was spelled.

namespace bezel::codegen {

bool Emitter::holdsStringSlots(const sema::TypeRef* arrTy) const {
    // A value declared at a bare type parameter (`x: X` at `X := [2]string`)
    // is the same value: both sides of a call must read one answer.
    arrTy = resolveTypeParamRef(arrTy);
    return arrTy && !arrTy->nullable &&
           arrTy->kind == sema::TypeRef::Kind::InlineArray &&
           !arrTy->arrayOwned && instantiatedAsStringHere(arrTy->arrayElement);
}

bool Emitter::readsStringSlot(const ast::Expr* e) const {
    auto* ix = dynamic_cast<const ast::IndexExpr*>(e);
    return ix && ix->target && holdsStringSlots(ctx_.exprType(*ix->target));
}

// The slots of the VALUE `arr`, when it is the `[N x ptr]` such an array
// lowers to (§7.1: a nullable reference has no wrapper).
static unsigned stringSlotCount(llvm::Value* arr, llvm::Type* ptrTy) {
    auto* at = arr ? llvm::dyn_cast<llvm::ArrayType>(arr->getType()) : nullptr;
    return at && at->getElementType() == ptrTy
               ? static_cast<unsigned>(at->getNumElements())
               : 0u;
}

void Emitter::retainStringSlots(llvm::Value* arr) {
    for (unsigned i = 0, n = stringSlotCount(arr, ptrTy()); i < n; ++i)
        refs_->emitRetainValue(builder_.CreateExtractValue(arr, {i}, "ia.slot"),
                               RcKind::String, nullptr, fullExprLoc_);
}

// §37.6 K8.1 (v0.375): a temporary lives to the end of the full expression
// that produced it. The queue is the one a `string` temporary already uses,
// so the exception edge and a held boundary are its own.
void Emitter::releaseStringSlotsAtFullExprEnd(llvm::Value* arr) {
    for (unsigned i = 0, n = stringSlotCount(arr, ptrTy()); i < n; ++i)
        deferExtStringReceiverReleaseToK8(
            builder_.CreateExtractValue(arr, {i}, "ia.slot.tmp"));
}

// The expressions whose value already carries one reference per slot when it
// reaches `inlineArrayValueLeaving`. The answer is the PRODUCER's contract:
//   * a conditional: its arms each left `lowerExpr` on their own;
//   * a read through a written accessor, and a call of a method this
//     compiler lowers (declared here, or imported under the same producer
//     revision, §2.8.3): the callee's `return` lowered the returned
//     expression through `lowerExpr`. The accessor that the compiler makes
//     for an auto-property copies the slots out and takes nothing, and a
//     property called through a slot may reach that one;
//   * a call through a function value: every function value is such a body
//     (a lambda, or the thunk of a method reference, whose own call is one
//     of these producers).
// A member the compiler or the runtime implements (`Peek`, `First`,
// `ElementAt`, `UnwrapOr`, ...) copies the slots out and takes nothing, and
// so may any producer not named here: its value is then read like a place,
// which takes the references (one too many if it did carry them: a leak,
// never a release of a reference the value lacks).
bool Emitter::carriesOwnSlots(const ast::Expr& e) const {
    if (dynamic_cast<const ast::ConditionalExpr*>(&e)) return true;
    if (expr_queries::goesThroughWrittenAccessor(e, ctx_)) return true;
    // fix #8255 / #11318 (§25 / §15.1 / §37.8, v0.377): the OPERATOR spelling
    // of the call arm below.
    //
    // §25: "Operators are declared as `public static` methods using the
    // `operator` keyword." So `b - i` over a type that declares `operator -`
    // CALLS a method — a method whose body this compiler lowered, exactly as
    // a `M(x)` call does — and its result carries the +1 per slot that the
    // callee minted.
    //
    // Before this, an operator use was not a call, so `carriesOwnSlots`
    // answered false and the value was read as a PLACE: the caller RETAINED
    // the slots on top of the callee's +1 and released only its own, so the
    // callee's reference was never released — one leaked string per slot per
    // evaluation (MEASURED: `var x := (b - i);` over
    // `operator -(a: Bag, n: int): [2]string` leaked 7290 B in 400
    // allocations over 200 evaluations — the runtime string in slot 0 — while
    // the same body as a static method was clean).
    if (auto* opMs = sema::userOperatorSymbol(ctx_, &e))
        // SEAM-ACCESSOR: the operator twin of the sanctioned read below: "a
        // body this compiler lowered" is the question, and an operator's body
        // is a method's body (§25) — so it is asked the same way, the AST
        // first and the import wire bit second.
        return dynamic_cast<const ast::OperatorDecl*>(opMs->decl) != nullptr ||
               ctx_.isImported(opMs);
    auto* call = dynamic_cast<const ast::CallExpr*>(&e);
    if (!call || !call->callee) return false;
    const sema::Symbol* sym = ctx_.exprSymbol(*call->callee);
    if (auto* ms = dynamic_cast<const sema::MethodSymbol*>(sym))
        // SEAM-ACCESSOR: "a body this compiler lowered" is the question; an
        // imported method is answered by its symbol.
        return dynamic_cast<const ast::MethodDecl*>(ms->decl) != nullptr ||
               ctx_.isImported(ms);
    // No symbol on a member callee: a built-in member.
    if (!sym &&
        (dynamic_cast<const ast::MemberAccessExpr*>(call->callee.get()) ||
         dynamic_cast<const ast::NullCondMemberExpr*>(call->callee.get())))
        return false;
    return protoFnType(resolveTypeParamRef(ctx_.exprType(*call->callee)));
}

llvm::Value* Emitter::inlineArrayValueLeaving(const ast::Expr& e,
                                              llvm::Value* v) {
    if (!v || diverged_) return v;
    if (v->getType() == ptrTy()) {
        // §41.1 (v0.375), indexer-get of a shared-reference slot: "reference
        // out". The reader gets a reference of its own, so a later store to
        // the slot releases only the slot's.
        if (readsStringSlot(&e))
            refs_->emitRetainValue(v, RcKind::String, nullptr, fullExprLoc_);
        return v;
    }
    if (!stringSlotCount(v, ptrTy()) || !holdsStringSlots(ctx_.exprType(e)))
        return v;
    const bool lent =
        std::find(lentArrayOperands_.begin(), lentArrayOperands_.end(), &e) !=
        lentArrayOperands_.end();
    if (carriesOwnSlots(e)) {
        if (lent) releaseStringSlotsAtFullExprEnd(v);
        return v;
    }
    // A read of a place. Only a local can be lent as it is: nothing that
    // runs during the read can reach its slots (§7.4 *Stable locals*). The
    // slots of a field or of an element can be stored to by the very callee
    // that reads the copy, so that copy holds its references to the end of
    // the full expression.
    const sema::Symbol* sym = ctx_.exprSymbol(e);
    const bool local = dynamic_cast<const sema::LocalSymbol*>(sym) ||
                       dynamic_cast<const sema::ParameterSymbol*>(sym);
    if (lent && local) return v;
    retainStringSlots(v);
    if (lent) releaseStringSlotsAtFullExprEnd(v);
    return v;
}

// A callee whose activation may outlive the call keeps its arguments in a
// frame (§29.4, §30.1, v0.375), so it stores them: read off the declared
// return type, the only thing a caller of a virtual, interface or imported
// method can read. The built-in task types (`isTaskTypeName`) and the
// iterator interfaces (the shared classifier of §29.3's announced set) only:
// a user type has a declaration, whatever its name.
static bool returnsIteratorFrame(const sema::TypeRef* ret) {
    return ret && ret->kind == sema::TypeRef::Kind::Named &&
           !(ret->declaration && ret->declaration->decl) &&
           common::isIterableInterfaceHead(ret->headName());
}

void Emitter::noteLentArrayOperands(const ast::Expr& e) {
    auto lend = [&](const ast::Expr* x) {
        if (x) lentArrayOperands_.push_back(x);
    };
    // A by-value parameter of a method that runs to completion inside the
    // call: the callee reads the argument, and whatever it keeps it copies
    // out of its own parameter, which takes the copy's references there.
    // Only a method this compilation declares is known to do so (an interface
    // or abstract member's implementers are such methods too): a library
    // member that stores its argument (`Add`) adopts it instead.
    auto onlyReadsArguments = [&](const sema::MethodSymbol* ms) {
        // SEAM-ACCESSOR: the question IS "declared in this compilation": an
        // imported or library member answers no, and its argument adopts.
        const auto* decl = ms ? ms->decl : nullptr;
        return (dynamic_cast<const ast::MethodDecl*>(decl) ||
                dynamic_cast<const ast::OperatorDecl*>(decl)) &&
               !isAsyncMethod(const_cast<sema::MethodSymbol*>(ms)) &&
               !isTaskTypeName(sema::methodReturnResolvedType(*ms, ctx_)) &&
               !returnsIteratorFrame(sema::methodReturnResolvedType(*ms, ctx_));
    };
    if (auto* ix = dynamic_cast<const ast::IndexExpr*>(&e)) {
        lend(ix->target.get());  // §15.1.2: the indexer reads one slot
        return;
    }
    if (auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(&e)) {
        if (ma->member == "Length") lend(ma->target.get());
        return;
    }
    if (auto* bin = dynamic_cast<const ast::BinaryExpr*>(&e)) {
        // §15.1.2: equality compares slot by slot; `in` is `Contains`. The
        // operands of a user operator are the arguments of a call (§25).
        if (bin->op == "=" || bin->op == "<>" || bin->op == "in" ||
            onlyReadsArguments(dynamic_cast<const sema::MethodSymbol*>(
                ctx_.exprSymbol(e)))) {
            lend(bin->left.get());
            lend(bin->right.get());
        }
        return;
    }
    if (auto* is = dynamic_cast<const ast::InterpolatedStringExpr*>(&e)) {
        for (const auto& part : is->parts) lend(part.expr.get());
        return;
    }
    if (auto* ne = dynamic_cast<const ast::NewExpr*>(&e)) {
        // A WRITTEN constructor is such a body (§22.9); a positional primary
        // constructor or a record's stores its arguments, which adopt.
        const sema::TypeRef* ct = ctx_.exprType(e);
        if (!ct || !ct->declaration) return;
        const symbol_queries::ConstructorChoice ctor =
            expr_queries::calledConstructor(*ne, ct, ctx_);
        if (!ctor.decl) return;
        for (std::size_t i = 0;
             i < ne->args.size() && i < ctor.decl->params.size(); ++i) {
            const auto& a = ne->args[i];
            if (!a.name.empty()) return;
            if (ctor.decl->params[i].modifier.empty() && a.modifier.empty())
                lend(a.value.get());
        }
        return;
    }
    auto* call = dynamic_cast<const ast::CallExpr*>(&e);
    if (!call || !call->callee) return;
    // §15.1.2: the members every inline array has read their receiver.
    if (auto* ma =
            dynamic_cast<const ast::MemberAccessExpr*>(call->callee.get())) {
        const sema::TypeRef* rt =
            ma->target ? ctx_.exprType(*ma->target) : nullptr;
        if (rt && rt->kind == sema::TypeRef::Kind::InlineArray) {
            if (ma->member == "Contains" || ma->member == "ToArray" ||
                ma->member == "Equals" || ma->member == "GetHashCode" ||
                ma->member == "ToString")
                lend(ma->target.get());
            return;
        }
    }
    auto* ms = dynamic_cast<const sema::MethodSymbol*>(
        ctx_.exprSymbol(*call->callee));
    if (!onlyReadsArguments(ms)) return;
    for (std::size_t i = 0; i < call->args.size() && i < ms->params.size();
         ++i) {
        const auto& a = call->args[i];
        if (!a.name.empty()) return;  // named: positions no longer line up
        auto* ps = dynamic_cast<const sema::ParameterSymbol*>(ms->params[i]);
        if (ps && ps->modifier.empty() && a.modifier.empty())
            lend(a.value.get());
    }
}

void Emitter::takeStringSlotReference(llvm::Value* s, const ast::Expr* src) {
    if (!s || s->getType() != ptrTy()) return;
    // A value that already carries a reference for its consumer hands it to
    // the slot; a literal has no count. The answer is the one every other
    // `string` store reads (#9543 phase S replaces it there and here).
    if (src && (dynamic_cast<const ast::StringLiteralExpr*>(src) ||
                dynamic_cast<const ast::NullLiteralExpr*>(src) ||
                isPlusOneStringProducer(src)))
        return;
    refs_->emitRetainValue(s, RcKind::String, nullptr, fullExprLoc_);
}

llvm::Value* Emitter::inlineArraySlotValue(llvm::Value* v,
                                           const sema::TypeRef* elemTy,
                                           const ast::Expr* elemExpr) {
    v = coerceArrayElementToElementType(v, elemTy, elemExpr);
    if (v && instantiatedAsStringHere(elemTy))
        takeStringSlotReference(v, elemExpr);
    return v;
}

llvm::Value* Emitter::inlineArrayLiteralLeaving(const ast::Expr* lit,
                                                llvm::Value* arr,
                                                const sema::TypeRef* arrTy) {
    if (arr && lit && holdsStringSlots(arrTy) &&
        std::find(lentArrayOperands_.begin(), lentArrayOperands_.end(), lit) !=
            lentArrayOperands_.end())
        releaseStringSlotsAtFullExprEnd(arr);
    return arr;
}

void Emitter::registerInlineArrayRelease(llvm::AllocaInst* slot,
                                        const sema::TypeRef* arrTy) {
    if (!slot || !arrTy || disposeStack_.empty()) return;
    // The slot of a captured local holds its cell, not the array.
    if (!llvm::isa<llvm::ArrayType>(slot->getAllocatedType())) return;
    Disposal d{slot, nullptr};
    d.inlineArrayStringFields = true;
    d.inlineArrayElemType = arrTy;
    disposeStack_.back().push_back(d);
}

// A by-value parameter is a local of the body (§22.3, v0.375): it takes its
// own references where the parameters are bound (`bind`: `bindParameters`,
// which every method, constructor and specialisation body passes through,
// block or arrow), and the body's root scope releases them once it is open
// (`!bind`). The two halves are apart because no scope exists yet at the
// bind; a body whose root scope never registers the release keeps the
// references (a leak), never the reverse. So the body may store into the
// parameter like into any local.
//
// The one use of a parameter that keeps its value without reading it through
// `lowerExpr` is a CAPTURE (§27.5): the cell copies the slots, so it takes
// references of its own (`seedStringSlotsOf`). That makes every body sound
// whatever bound its parameters: a body expanded in place (a generic arrow
// method, an inlined accessor) binds them elsewhere.
void Emitter::ownStringSlotsOf(const sema::Symbol* sym, llvm::AllocaInst* slot,
                               bool bind) {
    if (!sym || !slot || emittingDisposerBody_) return;
    auto* ps = dynamic_cast<const sema::ParameterSymbol*>(sym);
    if (!ps || !ps->modifier.empty()) return;
    const sema::TypeRef* pt = ps->resolvedDeclType;
    if (!pt && ps->declType) pt = ctx_.resolvedType(*ps->declType);
    auto* at = llvm::dyn_cast<llvm::ArrayType>(slot->getAllocatedType());
    if (!at || at->getElementType() != ptrTy() || !holdsStringSlots(pt))
        return;
    if (bind) {
        retainStringSlots(builder_.CreateLoad(at, slot, "ia.param"));
        return;
    }
    // A frame body's parameters live in the frame, which does not release
    // them yet. A parameter that was captured since lives in its cell, which
    // holds the references from then on (a leak as well): the slot bound
    // here no longer names the parameter.
    auto cur = paramSlots_.find(const_cast<sema::Symbol*>(sym));
    if (smStateStruct_ || cur == paramSlots_.end() || cur->second != slot)
        return;
    registerInlineArrayRelease(slot, pt);
    // §22.16 (v0.377): a compiled `ensures` clause reads the parameter after
    // this scope's end, so the epilogue releases the elements, and the scope
    // only on an unwind (EnsuresCellRelease).
    if (hasEnsuresClause(currentMethod_) && ensuresFn_ == currentFn_ &&
        !disposeStack_.empty()) {
        disposeStack_.back().back().releaseOnUnwindOnly = true;
        ensuresCellReleases_.push_back({currentFn_, slot, CellDrop::Free, pt});
    }
}

// §27.5, §37.8 (v0.377): the cell of a captured variable copies the elements of
// `slot`, so each of the two holds a reference of its own per element, whoever
// bound the slot. The cell takes its references where it is made
// (emitCellSeedRetain), so once per cell, on whichever path makes it: the
// capture, a second capture, or the statement before the capture
// (makeCellsAhead). The slot's own release stays where it was registered
// (rebindDisposalSlot), so an exit on a path that made no cell gives them back.
void Emitter::seedStringSlotsOf(const sema::Symbol* sym,
                                llvm::AllocaInst* slot) {
    if (!slot || !llvm::isa<llvm::ArrayType>(slot->getAllocatedType())) return;
    const sema::TypeRef* ty = releasedStringSlotsType(slot);
    if (!ty) {
        if (auto* ps = dynamic_cast<const sema::ParameterSymbol*>(sym)) {
            ty = ps->resolvedDeclType;
            if (!ty && ps->declType) ty = ctx_.resolvedType(*ps->declType);
        } else if (auto* ls = dynamic_cast<const sema::LocalSymbol*>(sym)) {
            ty = ls->declType;
        }
    }
    if (holdsStringSlots(ty))
        cellSeedRetainSlots_[slot] = CellSeedKind::StringSlots;
}

unsigned Emitter::cellStringSlots(const llvm::AllocaInst* holder) const {
    auto own = cellVarSyncSlot_.find(const_cast<llvm::AllocaInst*>(holder));
    if (own == cellVarSyncSlot_.end() || !own->second) return 0;
    auto seed = cellSeedRetainSlots_.find(own->second);
    if (seed == cellSeedRetainSlots_.end() ||
        seed->second != CellSeedKind::StringSlots)
        return 0;
    return static_cast<unsigned>(
        llvm::cast<llvm::ArrayType>(own->second->getAllocatedType())
            ->getNumElements());
}

const sema::TypeRef* Emitter::releasedStringSlotsType(
        const llvm::AllocaInst* slot) const {
    for (const auto& scope : disposeStack_)
        for (const Disposal& d : scope)
            if (d.slot == slot && d.inlineArrayStringFields &&
                holdsStringSlots(d.inlineArrayElemType))
                return d.inlineArrayElemType;
    return nullptr;
}

// The release of every slot of the array at `addr`, each nulled after it so a
// second pass releases nothing. Not the component plan's walk: the plan
// reads an element as written, and `[N]T` at `T := string` is such an array.
bool Emitter::releaseStringSlotsAt(llvm::Value* addr,
                                   const sema::TypeRef* arrTy) {
    if (!addr || !holdsStringSlots(arrTy)) return false;
    auto* at = llvm::dyn_cast<llvm::ArrayType>(
        lowerTypeRef(resolveTypeParamRef(arrTy)));
    if (!at || at->getElementType() != ptrTy()) return false;
    for (unsigned i = 0, n = static_cast<unsigned>(at->getNumElements());
         i < n; ++i) {
        llvm::Value* slot = builder_.CreateGEP(
            at, addr, {builder_.getInt32(0), builder_.getInt32(i)},
            "ia.slot.addr");
        refs_->emitReleaseValue(
            builder_.CreateLoad(ptrTy(), slot, "ia.slot.end"), RcKind::String,
            nullptr, fullExprLoc_);
        builder_.CreateStore(llvm::ConstantPointerNull::get(ptrTy()), slot);
    }
    return true;
}

// The holders whose end releases their slots: a local with its scope-end
// release registered, and an instance field of a class, whose disposer
// releases it (`releaseStringSlotFields`). Every other holder (a captured or
// frame-resident local, a parameter, a `ref` location, a record component)
// keeps what a store displaces: a leak there, never a release of a reference
// the holder lacks.
bool Emitter::placeReleasesSlots(const ast::Expr& place,
                                 llvm::Value* addr) const {
    if (!addr) return false;
    const llvm::Value* base = addr;
    while (auto* gep = llvm::dyn_cast<llvm::GEPOperator>(base))
        base = gep->getPointerOperand();
    // The release registered for an array whose OWN slots are the counted
    // ones: the registration of an array of records or choices
    // (`registerInlineArrayRelease` serves both) releases string leaves a
    // record copy never took, so a slot inside such an element is not one.
    for (const auto& scope : disposeStack_)
        for (const Disposal& d : scope)
            if (d.inlineArrayStringFields && d.slot == base)
                return holdsStringSlots(d.inlineArrayElemType);
    const sema::Symbol* sym = ctx_.exprSymbol(place);
    auto* member = dynamic_cast<const sema::MemberSymbol*>(sym);
    // `fieldIndex_` holds instance storage only: a static is never disposed.
    return member && member->parent &&
           member->parent->kind == ast::TypeDeclKind::Class &&
           fieldIndex_.find(sym) != fieldIndex_.end();
}

void Emitter::releaseStringSlotFields(const sema::TypeSymbol* ts) {
    if (!ts || !currentThis_) return;
    llvm::StructType* st = classStruct(ts);
    for (const sema::Symbol* m : ts->members) {
        if (!dynamic_cast<const sema::FieldSymbol*>(m) &&
            !sema::isAutoPropertyStorageSymbol(m, ctx_))
            continue;
        auto fi = fieldIndex_.find(m);
        if (fi == fieldIndex_.end()) continue;
        const sema::TypeRef* ft = resolveTypeParamRef(recordMemberType(m));
        if (!holdsStringSlots(ft)) continue;
        auto* at = llvm::dyn_cast<llvm::ArrayType>(
            st->getElementType(fi->second));
        if (!at || at->getElementType() != ptrTy()) continue;
        releaseStringSlotsAt(
            builder_.CreateStructGEP(st, currentThis_, fi->second, "iaf.addr"),
            ft);
    }
}

void Emitter::storeStringSlot(const ast::Expr& array, llvm::Value* slotAddr,
                              llvm::Value* rhs, const ast::Expr* valueExpr) {
    takeStringSlotReference(rhs, valueExpr);
    llvm::Value* displaced = placeReleasesSlots(array, slotAddr)
        ? builder_.CreateLoad(ptrTy(), slotAddr, "ia.slot.old")
        : nullptr;
    builder_.CreateStore(rhs, slotAddr);
    if (displaced)
        refs_->emitReleaseValue(displaced, RcKind::String, nullptr,
                                fullExprLoc_);
}

void Emitter::releaseDisplacedStringSlots(const ast::Expr& target,
                                          llvm::Value* addr,
                                          llvm::Type* slotTy) {
    if (!addr || !slotTy || !holdsStringSlots(ctx_.exprType(target)) ||
        !placeReleasesSlots(target, addr))
        return;
    // The new value holds its own references already (it left `lowerExpr`,
    // or its literal slots took theirs), so `v := v` releases a reference
    // the copy matched.
    llvm::Value* old = builder_.CreateLoad(slotTy, addr, "ia.old");
    for (unsigned i = 0, n = stringSlotCount(old, ptrTy()); i < n; ++i)
        refs_->emitReleaseValue(
            builder_.CreateExtractValue(old, {i}, "ia.slot.old"),
            RcKind::String, nullptr, fullExprLoc_);
}

}  // namespace bezel::codegen
