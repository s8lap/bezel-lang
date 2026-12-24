// Emitter: the constant tables that dispatch at run time.
// Belongs here: vtables, interface tables, type descriptors, and the vtables,
// descriptors and thunks of boxed values.

#include "codegen/LlvmBackend_impl.hpp"
#include "codegen/EnumeratorDispatch.hpp"
#include "codegen/BuiltinFaceDispatch.hpp"
#include "codegen/RefCounting.hpp"
#include "codegen/TypeIdentity.hpp"
#include "codegen/TypeInstantiator.hpp"
#include "codegen/WitnessResolver.hpp"
#include "sema/EnumerableElem.hpp"  // sema::userEnumerableElemType: is a boxed value a source (§29.2)
#include "sema/GenericParams.hpp"  // fix #3143: the ONE both-sources generic-param walk (§14.1/§12.9/§2.5)

#include "sema/TypeResolution.hpp"  // #2069: sema::typeArgRuntimeReified (strict oracle)

namespace bezel::codegen {

// #1945 / §8.6: forward declaration — defined later in this file. The box-key
// name for a boxable value-builtin (DateTime/…) by spelling; used by
// descriptorForPatternName above its definition.
static const char* valueBuiltinBoxNameStr(std::string_view n);

// The type arguments of the instantiation of `ts` that `subst` describes, in
// declaration order. Empty when one is missing.
static std::vector<sema::TypeRef*> typeArgsUnder(
    const sema::TypeSymbol* ts,
    const std::unordered_map<std::string_view, const sema::TypeRef*>& subst) {
    std::vector<sema::TypeRef*> args;
    for (std::string_view name : sema::genericParamNames(ts)) {
        auto it = subst.find(name);
        if (it == subst.end() || !it->second) return {};
        args.push_back(const_cast<sema::TypeRef*>(it->second));
    }
    return args;
}

void Emitter::buildVtable(const sema::TypeSymbol* t) {
    if (vtableMethods_.count(t)) return;
    std::vector<VSlot> slots;
    std::unordered_map<std::string, unsigned> nameSlot;
    if (const sema::TypeSymbol* base = symbol_queries::baseClassOf(t)) {
        buildVtable(base);
        slots = vtableMethods_[base];
        nameSlot = vtableNameSlot_[base];
    }
    // fix #6075 (§12.1 / §14.1 / §27.8, v0.338): for a derived class of a GENERIC
    // base (`Dv: G<int>`), the base's virtual members are keyed by their declared
    // type parameters (`[i: T]`, `Foo(x: Array<T>)`), so a derived override
    // spelled with the argument (`[i: int]`, `Foo(x: Array<int>)`) found no key
    // and appended a new slot, and a base-typed call dispatched the base body.
    // Re-key each ancestor's virtual members with the type arguments of every
    // base reference on the way up to `t` substituted (at any depth of the
    // parameter type, through a multi-level chain), and alias that key to the
    // member's own slot, so the override reuses it.
    {
        const std::vector<WitnessResolver::SlotChainLevel> levels = witnesses_->slotChainLevels(t);
        for (std::size_t k = 1; k < levels.size(); ++k) {
            const sema::TypeSymbol* anc = levels[k].type;
            const SlotSubst& subst = levels[k].subst;
            bool anyNames = false;
            for (const auto& f : subst.frames) anyNames |= !f.names.empty();
            if (!anyNames) continue;
            for (sema::Symbol* m : anc->members) {
                if (auto* ms = dynamic_cast<sema::MethodSymbol*>(m)) {
                    if (symbol_queries::isStaticMethod(ms) || !isVirtual(ms)) continue;
                    const std::string plain = methodSlotKey(ms);
                    const std::string sub = methodSlotKey(ms, &subst);
                    if (sub == plain) continue;
                    if (auto it = nameSlot.find(plain); it != nameSlot.end())
                        nameSlot.emplace(sub, it->second);
                    continue;
                }
                auto* ps = dynamic_cast<sema::PropertySymbol*>(m);
                if (!ps || !isVirtualIndexer(ps)) continue;
                const std::string plain = indexerSlotKey(ps);
                const std::string sub = indexerSlotKey(ps, &subst);
                if (sub == plain) continue;
                if (auto it = nameSlot.find(plain); it != nameSlot.end())
                    nameSlot.emplace(sub, it->second);
                if (auto it = nameSlot.find(plain + "$set"); it != nameSlot.end())
                    nameSlot.emplace(sub + "$set", it->second);
            }
        }
    }
    // Vtable (CG35-itable + §8.6 #417 + §9.6 #946): [0]=td$C, [1]=itmap$C,
    // [2]=Dispose, [3]=ToString, [4]=Equals(Object?), [5]=GetHashCode,
    // [6..]=virtual members. So a virtual member's slot is its position in
    // `slots` + kVirtualMethodsBase (the three Object methods ToString/Equals/
    // GetHashCode occupy fixed slots 3/4/5, like Dispose occupies fixed slot 2).
    // See declareVtables Pass D for the slot fill.
    //
    // #481 / §12.1 / §12.5 / §23: virtual METHODS and virtual PROPERTY accessors
    // are enumerated together in member declaration order, each getting its own
    // slot. An `override` (method or property accessor) reuses the base member's
    // slot, matched by name (a setter uses "name$set" so get/set are distinct).
    // For a method-only class the layout is exactly the pre-#481 one (a property
    // just appends/interleaves additional slots); the IR verifier + the existing
    // virtual/interface dispatch tests guard against a perturbed method index.
    const unsigned base = kVirtualMethodsBase;
    auto assignSlot = [&](const std::string& key, VSlot vs) -> unsigned {
        auto it = nameSlot.find(key);
        if (it != nameSlot.end()) {       // override: reuse base slot
            slots[it->second - base] = vs;
            return it->second;
        }
        unsigned slot = static_cast<unsigned>(slots.size()) + base;
        slots.push_back(vs);
        nameSlot[key] = slot;
        return slot;
    };
    for (sema::Symbol* m : t->members) {
        if (auto* ms = dynamic_cast<sema::MethodSymbol*>(m)) {
            if (symbol_queries::isStaticMethod(ms) || !isVirtual(ms)) continue;
            // #1085 / #5122: key the vtable slot by name + arity + the
            // parameter-type spellings, not the bare name. Two virtual
            // OVERLOADS sharing a name (`F(x)` / `F(x, y)`) were keyed
            // identically under the bare-name scheme, so the second
            // collapsed onto the first's slot (last-writer-wins) and every
            // call to the earlier overload dispatched to the wrong body.
            // Arity (added by #1085) closed the arity-distinct case but
            // NOT the same-arity-different-param-types case: `M(Foo)` and
            // `M(int)` both keyed `M#1`, so the second still overwrote the
            // first's slot and a base-typed-receiver call to the EARLIER
            // overload reached the LATER overload's body (issue #5122 probe
            // D: `b.M(new Foo())` returned 20 from `M(int)` instead of 10
            // from `M(Foo)`). `methodSlotKey` extends the key with each
            // param's type spelling (mirrors `indexerSlotKey` for #1080).
            // The arity prefix stays — the rest of the vtable/itable
            // machinery is arity-based (interface-impl and abstract-impl
            // matching are arity-based) and a same-arity base/derived
            // override of the same param types keeps the SAME key so the
            // override correctly reuses the base slot. The `#` separator
            // can't appear in an identifier or the property `$set` suffix,
            // so a method `F#0` never collides with a property `F` / setter
            // `F$set`. Dispatch is unchanged — it is keyed by MethodSymbol*
            // (vtableSlot_[ms]), which now receives a distinct slot per
            // overload.
            vtableSlot_[ms] = assignSlot(methodSlotKey(ms),
                                         VSlot{ms, nullptr, false});
            continue;
        }
        if (auto* ps = dynamic_cast<sema::PropertySymbol*>(m)) {
            // #1080: a virtual indexer also gets a slot. Its key is the
            // index-signature key (so overloaded indexers `[i:int]`/`[s:bool]`
            // get distinct slots while a base/derived override of the same
            // signature aligns). The slot fill (declareVtables Pass D) uses the
            // INDEXER accessor builder (its signature carries the index params),
            // and lowerIndexerGet/Set dispatch through it.
            bool vIdx = isVirtualIndexer(ps);
            if (!isVirtualProperty(ps) && !vIdx) continue;
            std::string key = vIdx ? indexerSlotKey(ps) : std::string(ps->name);
            propGetSlot_[ps] = assignSlot(key, VSlot{nullptr, ps, false});
            if (propertyHasSetter(ps))
                propSetSlot_[ps] = assignSlot(key + "$set",
                                              VSlot{nullptr, ps, true});
        }
    }
    vtableMethods_[t] = std::move(slots);
    vtableNameSlot_[t] = std::move(nameSlot);
}


// fix #1139 / §11.2 nullability-widening: generate an adapter thunk for an
// itable slot where the implementing method declares T? for a parameter that
// the interface declares as T.  The thunk has the interface's ABI and wraps
// each widened argument (T → {i8 1, T}) before forwarding to the impl body.
// Cached; returns nullptr when no ABI mismatch exists (direct fn ptr suffices).
llvm::Function* Emitter::ensureNullableWideningThunk(
    const sema::MethodSymbol* ifaceMs,
    const sema::MethodSymbol* implMs,
    const std::vector<const sema::TypeRef*>* instArgs,
    llvm::Function* targetImplFn)
{
    // Fetch the implementation's compiled LLVM function — the TEMPLATE body
    // by default, or the PER-INSTANTIATION body the specialized itab names
    // (fix #10812: the template body's `this` GEP offsets are computed
    // against the TEMPLATE struct, §14.1's erased layout, so a thunk over it
    // would read the wrong fields of a generic class whose field types
    // depend on the type argument).
    llvm::Function* implFn = targetImplFn;
    if (!implFn) {
        auto fIt = methodFns_.find(const_cast<sema::MethodSymbol*>(implMs));
        if (fIt == methodFns_.end()) return nullptr;
        implFn = fIt->second;
    }
    if (!implFn) return nullptr;

    // Get both function types and compare.
    llvm::FunctionType* ifaceTy = methodFnType(ifaceMs);
    if (!ifaceTy) return nullptr;
    llvm::FunctionType* implTy = implFn->getFunctionType();

    // No mismatch → use the direct function pointer (no thunk needed).
    if (ifaceTy == implTy) return nullptr;
    if (ifaceTy->getNumParams() != implTy->getNumParams()) return nullptr;
    bool needsThunk = false;
    for (unsigned i = 0; i < ifaceTy->getNumParams(); ++i)
        if (ifaceTy->getParamType(i) != implTy->getParamType(i))
            { needsThunk = true; break; }
    if (!needsThunk) return nullptr;

    // fix #4918 (§13 / §14.1 / §7.10, v0.307): `class K: IId<int?>` with
    // `Id(v: int?): int?` implements `IId<T>.Id(v: T): T` EXACTLY at
    // `T := int?` — no nullability widening. The interface type above is the
    // ERASED template (`T` → the i32 placeholder), so a bare-`T` formal whose
    // substitution is a nullable VALUE type showed up as `i32` vs `{i8, i32}`
    // and the check below (impl param is `T?`) took it for a §11.2 widening:
    // the thunk returned the impl's `{i8, i32}` from an `i32` function —
    // malformed IR. Resolve the interface's type parameters through the
    // implementing class's OWN base clause for that interface
    // (`baseTypeRefs`, parallel to `baseTypes`); when EVERY mismatching
    // parameter is such an erased `T` whose substitution lowers to exactly
    // the impl's carrier, this is the §14.1 generic-erasure case the
    // call-site rebuild in emitMethodCall already handles, so no thunk is
    // emitted. fix #10456 (§11.1 / §11.2, v0.361) extends the resolution to
    // a DERIVED generic interface (`D: IDer<int?>`, `IDer<U>: IGet<U>`),
    // where the argument reaches the base interface through the derived
    // interface's own substitution. fix #10613 (§11.1 / §11.2, v0.361)
    // resolves the arguments per INSTANTIATION: a class that reaches the
    // same interface at TWO concrete instantiations (`D: IDer<int?>,
    // IDer<string?>`) has one witness per instantiation, and each witness
    // must be read through its OWN substitution (the nullable carrier for
    // `int?`, a pointer for `string?`). Anything not proven (no clause at
    // all, an open argument, a mixed mismatch) keeps the widening logic
    // below unchanged.
    //
    // fix #10812 (§11.2 *Generic members* / §12.1, v0.363): the candidate
    // list is collected OUT of the #4918 block, because the INSTANTIATED
    // signature (#10812, below) is computed from the SAME list.
    //
    // The interface's type ARGUMENTS at the instantiation THIS witness
    // belongs to. A witness implements ONE instantiation's obligation,
    // so the erased `T` resolves through that instantiation's
    // arguments — never through another one the same class also lists.
    // The candidates, most specific first:
    //   * `instArgs` — the caller names the instantiation (the
    //     per-instantiation table of #5115 knows its own substitution);
    //   * the DIRECT clause (`K: IId<int?>`);
    //   * the CHAIN walk (`D: IDer<int?>`, `IDer<U>: IGet<U>`), which
    //     yields every concrete instantiation the class reaches the
    //     interface at.
    // Each candidate is proved ON ITS OWN below: the carrier check
    // (`nullableValueStructTy(sub) == implTy->getParamType(ci)`) rejects
    // the candidates that do not belong to this witness, so the
    // substitution that applies is the witness's own.
    std::vector<std::string_view> ifaceParams;
    std::vector<std::vector<const sema::TypeRef*>> candidates;
    if (implMs->parent && ifaceMs->parent &&
        !ifaceMs->parent->genericParams.empty()) {
        const sema::TypeSymbol* implCls = implMs->parent;
        ifaceParams = sema::genericParamNames(ifaceMs->parent);
        if (instArgs && ifaceParams.size() == instArgs->size())
            candidates.push_back(*instArgs);
        for (std::size_t bi = 0; bi < implCls->baseTypes.size(); ++bi)
            if (implCls->baseTypes[bi] == ifaceMs->parent) {
                const sema::TypeRef* iref =
                    bi < implCls->baseTypeRefs.size()
                        ? implCls->baseTypeRefs[bi] : nullptr;
                if (iref && ifaceParams.size() == iref->genericArgs.size())
                    candidates.emplace_back(iref->genericArgs.begin(),
                                            iref->genericArgs.end());
                break;
            }
        for (const auto& inst : types_->concreteGenericBases(implCls))
            if (inst.first == ifaceMs->parent &&
                ifaceParams.size() == inst.second.size())
                candidates.push_back(inst.second);
        for (const std::vector<const sema::TypeRef*>& ifaceArgs : candidates) {
            bool allErasedNullableSubst = true;
            for (unsigned ci = 1;
                 ci < ifaceTy->getNumParams() && allErasedNullableSubst; ++ci) {
                if (ifaceTy->getParamType(ci) == implTy->getParamType(ci))
                    continue;
                unsigned pIdx = ci - 1;
                const sema::TypeRef* ipr = nullptr;
                if (pIdx < ifaceMs->params.size()) {
                    auto* ps = dynamic_cast<sema::ParameterSymbol*>(
                                   ifaceMs->params[pIdx]);
                    if (ps) ipr = ps->resolvedDeclType
                                      ? ps->resolvedDeclType
                                      : (ps->declType
                                             ? ctx_.resolvedType(*ps->declType)
                                             : nullptr);
                }
                const sema::TypeRef* sub = nullptr;
                if (ipr && isBareTypeParamRef(ipr) && !ipr->nullable) {
                    for (std::size_t gi = 0; gi < ifaceParams.size(); ++gi)
                        if (ifaceParams[gi] == ipr->headName()) {
                            sub = ifaceArgs[gi];
                            break;
                        }
                }
                if (!sub || isBareTypeParamRef(sub) || !isNullableValueTy(sub) ||
                    nullableValueStructTy(sub) != implTy->getParamType(ci))
                    allErasedNullableSubst = false;
            }
            if (allErasedNullableSubst) return nullptr;
        }
    }

    // The implementation's DECLARED parameter type at `pIdx` (0-based, the
    // receiver excluded): the symbol-side resolved type first, the AST type
    // when the symbol side carries none.
    auto implParamTypeAt = [&](std::size_t pIdx) -> sema::TypeRef* {
        if (pIdx >= implMs->params.size()) return nullptr;
        auto* ps = dynamic_cast<sema::ParameterSymbol*>(implMs->params[pIdx]);
        if (ps)
            return ps->resolvedDeclType
                       ? ps->resolvedDeclType
                       : (ps->declType ? ctx_.resolvedType(*ps->declType)
                                       : nullptr);
        // SEAM-ACCESSOR: symbol-side ps->resolvedDeclType /
        // ps->declType is consulted first (just above); this AST
        // cast is only the local-path fallback when neither is set. #3152
        auto* md = dynamic_cast<const ast::MethodDecl*>(implMs->decl);
        if (md && pIdx < md->params.size() && md->params[pIdx].type)
            return ctx_.resolvedType(*md->params[pIdx].type);
        return nullptr;
    };

    // #1183 / §11.2 / §12.1: only emit a thunk for NULLABLE-WIDENING
    // mismatches (impl declares T? where iface declares T, e.g. {i8,T}
    // vs T). For GENERIC-T erasure mismatches (iface has i32 as the T
    // placeholder, impl has the substituted concrete T — e.g. a record
    // struct or ptr for string) the call-site fix in emitMethodCall
    // rebuilds the concrete call type from the actual argument types.
    // A thunk here would emit a malformed forwarding call (passing an
    // i32 thunk-arg to a concrete-T parameter). Skip the thunk whenever
    // any mismatch is not a nullable-value widening.
    for (unsigned ci = 1; ci < ifaceTy->getNumParams(); ++ci) {
        if (ifaceTy->getParamType(ci) == implTy->getParamType(ci)) continue;
        unsigned pIdx = ci - 1;
        sema::TypeRef* pr = implParamTypeAt(pIdx);
        // If the mismatch is not a nullable-value widening (impl param is
        // not T?), a thunk cannot be correctly generated — return nullptr
        // so the itable slot holds the direct concrete function.
        if (!pr || !isNullableValueTy(pr)) return nullptr;
    }

    // fix #10812 / §11.2 *Generic members* / §12.1 / §14.1 (v0.363): the
    // signature this witness is CALLED with is the INSTANTIATED one — the
    // interface's type parameters substituted with the arguments the
    // implementing class reaches the interface at (§11.2: "The interface's
    // substitution maps each of the interface's type parameters to the
    // implementing type's argument"), and the call site types the call from
    // the ACTUAL argument types (fix #1183). `methodFnType(ifaceMs)` above
    // is the ERASED signature (the `i32` placeholder) for a GENERIC
    // interface, so a thunk built against it boxed the PLACEHOLDER into the
    // CONCRETE carrier of the widened parameter:
    //     insertvalue { i8, %record.R } { i8 1, %record.R undef }, i32 %1, 1
    // — malformed IR ("Invalid InsertValueInst operands!") that the AOT
    // verifier rejected, so the program never compiled. (The vtable-side
    // twin is #10796, fixed in 2efa1a9a5.)
    //
    // Read the INSTANTIATED signature and build the thunk with it, but only
    // where it PROVES the forwarding well-typed: every widened parameter's
    // carrier payload IS the instantiated parameter type (so the boxing
    // inserts a value of the right type), and the two functions agree on
    // the return type (§12.1: "Return types must still match exactly").
    // Otherwise keep the erased signature, so no shape that compiled before
    // compiles differently.
    llvm::FunctionType* thunkTy = ifaceTy;
    for (const std::vector<const sema::TypeRef*>& ifaceArgs : candidates) {
        if (ifaceArgs.size() != ifaceParams.size()) continue;
        // The interface method's signature at this instantiation: the same
        // `methodFnType` the CALL SITE uses, lowered with the interface's
        // type parameters bound to the instantiation's arguments (the
        // substitution the per-instantiation bodies are built under — the
        // same pattern as boxRecordEqualsThunkFor's #2176 substitution).
        llvm::FunctionType* instTy = nullptr;
        {
            auto savedLLVM = genericSubst_;
            auto savedSema = genericSubstSemaTy_;
            genericSubst_.clear();
            genericSubstSemaTy_.clear();
            bool ok = true;
            for (std::size_t gi = 0; gi < ifaceParams.size(); ++gi) {
                if (!ifaceArgs[gi]) { ok = false; break; }
                genericSubst_[ifaceParams[gi]] = lowerTypeRef(ifaceArgs[gi]);
                genericSubstSemaTy_[ifaceParams[gi]] = ifaceArgs[gi];
            }
            if (ok) instTy = methodFnType(ifaceMs);
            genericSubst_ = std::move(savedLLVM);
            genericSubstSemaTy_ = std::move(savedSema);
        }
        if (!instTy) continue;
        if (instTy->getNumParams() != implTy->getNumParams()) continue;
        if (instTy->getReturnType() != implTy->getReturnType()) continue;
        bool wellTyped = true;
        for (unsigned ci = 1; ci < instTy->getNumParams() && wellTyped; ++ci) {
            if (instTy->getParamType(ci) == implTy->getParamType(ci)) continue;
            // A widened parameter: the implementation's carrier payload must
            // BE the instantiated parameter type, or the boxing would
            // insert a value of the wrong type (§7.2's tagged carrier).
            sema::TypeRef* pr = implParamTypeAt(ci - 1);
            llvm::StructType* carrier =
                pr && isNullableValueTy(pr) ? nullableValueStructTy(pr)
                                            : nullptr;
            if (!carrier || carrier->getElementType(1) !=
                               instTy->getParamType(ci))
                wellTyped = false;
        }
        if (wellTyped) { thunkTy = instTy; break; }
    }

    // Cache lookup. The forwarded-to body is part of the key (fix #10812):
    // the shared itab's thunk forwards to the template body, the specialized
    // itab's to the per-instantiation body — different callees, different
    // receivers' layouts, one thunk each.
    auto key = std::make_tuple(ifaceMs, implMs, targetImplFn);
    if (auto it = nullableWideningThunks_.find(key);
        it != nullableWideningThunks_.end())
        return it->second;

    // Emit the thunk with the interface's signature.
    std::string name = std::string("bz$nw$") +
                       (targetImplFn ? "spec$" : "") +
                       std::string(implMs->parent ? implMs->parent->name : "") +
                       "$" + std::string(implMs->name);
    auto* thunk = llvm::Function::Create(
        thunkTy, llvm::GlobalValue::InternalLinkage, name, module_.get());
    nullableWideningThunks_[key] = thunk;

    // Save/restore builder state (same pattern as emitEventAccessor).
    llvm::Function* savedFn = currentFn_;
    llvm::BasicBlock* savedBB = builder_.GetInsertBlock();
    currentFn_ = thunk;
    auto* entry = llvm::BasicBlock::Create(llvm_, "entry", thunk);
    builder_.SetInsertPoint(entry);

    // Build the argument list for the impl call, wrapping widened params.
    std::vector<llvm::Value*> implArgs;
    unsigned paramIdx = 0;
    for (llvm::Argument& arg : thunk->args()) {
        llvm::Type* ifaceArgTy = thunkTy->getParamType(paramIdx);
        llvm::Type* implArgTy  = implTy ->getParamType(paramIdx);
        if (implArgTy == ifaceArgTy || paramIdx == 0) {
            // Receiver (ptr) or type-identical param: pass through unchanged.
            implArgs.push_back(&arg);
        } else {
            // §11.2 rule-1 widening: impl expects T? ({i8,T}), iface passed T.
            // Build {hasValue=1, value=arg} using the impl param's resolved type.
            unsigned pIdx = paramIdx - 1;  // 0-based, excluding receiver
            // The symbol-side resolved type first, the AST type when the
            // symbol side carries none (resolvedDeclType is populated lazily
            // per call-site, so it can be absent at itable-build time).
            sema::TypeRef* implParamRef = implParamTypeAt(pIdx);
            llvm::Value* wrapped = nullptr;
            if (implParamRef && isNullableValueTy(implParamRef))
                wrapped = wrapNullableValue(implParamRef, &arg);
            else
                wrapped = &arg;  // fallback (§11.2-valid programs never reach here)
            implArgs.push_back(wrapped);
        }
        ++paramIdx;
    }

    // per §11.2 (#1613): a void-returning interface method still reaches
    // this thunk when a param is nullability-widened — CreateCall must not
    // name a void-typed Value (the LLVM verifier rejects "Instruction has a
    // name, but provides a void value!"). Mirrors ensureVtableWideningThunk's
    // isVoidRet guard (#1592, §12.1).
    bool isVoidRet = thunkTy->getReturnType()->isVoidTy();
    llvm::Value* result = builder_.CreateCall(
        implTy, implFn, implArgs, isVoidRet ? llvm::Twine() : "nw.ret");
    if (isVoidRet)
        builder_.CreateRetVoid();
    else
        builder_.CreateRet(result);

    currentFn_ = savedFn;
    if (savedBB) builder_.SetInsertPoint(savedBB);
    return thunk;
}


// fix #10815 (§11.2 rule 1, v0.363): an ITABLE slot's ABI is the INTERFACE's
// obligation ABI — the ABI the dispatch site types its call against.
// `ensureNullableWideningThunk` (the shared itable's own bridge) states the
// contract: "The thunk has the interface's ABI and wraps each widened
// argument (T -> {i8 1, T}) before forwarding to the impl body."
//
// A per-CLASS-instantiation itable (specializedVtableFor's block (b)) installs
// a SPECIALIZED implementation body in the slot — the erased template body has
// the wrong layout for this instantiation, which is why the specialized body
// is built at all. That body's own ABI is the IMPLEMENTATION's, which for a
// §11.2 widened parameter is the tagged {i8 hasValue, T} carrier, NOT the
// interface's. Installing it verbatim left the specialized slot's ABI
// different from the shared slot's (and from the call site's), so the
// dispatch passed the NARROW argument where the callee read the WIDE carrier:
// the implementation ran with the argument read from the WRONG BYTES (§11.2
// rule 1: the implementation "accepts more inputs than the interface promises
// to pass" — it must still receive the caller's VALUE).
//
// The bridge presents the SLOT's ABI and boxes each widened argument before
// forwarding to the specialized body — the same adaptation
// ensureNullableWideningThunk performs, but over the specialized body.
//
// Narrow by construction: the bridge is built only when the difference is
// EXACTLY the nullability widening — every mismatching parameter is the
// tagged carrier whose payload IS the slot's own parameter type. Any other
// difference keeps the slot's current content: the §14.1 erasure mismatch
// (the specialized body's parameter type is the substituted payload while the
// slot's is the erased placeholder) is handled by the call site, which
// retypes the call from the argument types (emitMethodCall's interface arm).
//
// A free function, not an Emitter member: `LlvmBackend_impl.hpp` is included
// by EVERY codegen translation unit, and this fix must not turn every
// worktree's build into a full rebuild (lane contract item 20). The Emitter
// state it needs is passed in; `currentFn` is passed BY REFERENCE so the
// bridge's save/restore of the insertion point is the same one the member
// functions do.
static llvm::Function* buildItableSlotAbiBridge(
        llvm::LLVMContext& llvmCtx, llvm::Module& module,
        llvm::IRBuilder<>& builder, llvm::Function*& currentFn,
        llvm::FunctionType* slotTy, llvm::Function* specFn,
        const std::string& name, const std::vector<bool>& implDeclaresNullable) {
    if (!slotTy || !specFn) return nullptr;
    llvm::FunctionType* specTy = specFn->getFunctionType();
    if (slotTy == specTy) return nullptr;  // the same ABI: nothing to bridge
    if (slotTy->getNumParams() != specTy->getNumParams()) return nullptr;
    if (slotTy->getReturnType() != specTy->getReturnType()) return nullptr;
    for (unsigned i = 1; i < slotTy->getNumParams(); ++i) {
        if (slotTy->getParamType(i) == specTy->getParamType(i)) continue;
        // fix-forward of 45a0ae805 (#10815; §11.2 rule 1, §14.1, §7.10,
        // v0.363): a §11.2 widening exists only where the IMPLEMENTATION
        // DECLARES the parameter `T?`. A bare-`T` formal of a generic class
        // instantiated at a nullable value type (`Holder<int?>: IId<int?>`,
        // `IsNull(v: T)`, #4900) also shows the carrier-vs-placeholder
        // mismatch (`{i8, i32}` against the erased `i32` slot), but that is
        // the §14.1 erasure mismatch the call site already handles (it passes
        // the carrier, wrapArgForNullableValueFormal): boxing it as
        // `{1, arg}` read the caller's carrier as a payload and made a null
        // argument "present". The same guard ensureNullableWideningThunk
        // applies (the impl param's DECLARED type is a nullable value type).
        if (i - 1 >= implDeclaresNullable.size() ||
            !implDeclaresNullable[i - 1])
            return nullptr;
        // The implementation's parameter must be the tagged carrier whose
        // payload IS the slot's own (narrow) parameter type.
        auto* carrier =
            llvm::dyn_cast<llvm::StructType>(specTy->getParamType(i));
        if (!carrier || carrier->getNumElements() != 2) return nullptr;
        if (!carrier->getElementType(0)->isIntegerTy()) return nullptr;
        if (carrier->getElementType(1) != slotTy->getParamType(i))
            return nullptr;
    }
    auto* thunk = llvm::Function::Create(
        slotTy, llvm::GlobalValue::InternalLinkage, name, &module);
    // Save/restore builder state (the same pattern as
    // ensureNullableWideningThunk / ensureVtableWideningThunk — this runs
    // while the specialized vtable is being built, before any method body).
    llvm::Function* savedFn = currentFn;
    llvm::BasicBlock* savedBB = builder.GetInsertBlock();
    currentFn = thunk;
    auto* entry = llvm::BasicBlock::Create(llvmCtx, "entry", thunk);
    builder.SetInsertPoint(entry);
    std::vector<llvm::Value*> implArgs;
    unsigned paramIdx = 0;
    for (llvm::Argument& arg : thunk->args()) {
        llvm::Type* slotArgTy = slotTy->getParamType(paramIdx);
        llvm::Type* specArgTy = specTy->getParamType(paramIdx);
        if (paramIdx == 0 || slotArgTy == specArgTy) {
            // The receiver, or a position this implementation did not widen:
            // pass through unchanged.
            implArgs.push_back(&arg);
        } else {
            // Box: {hasValue = 1, payload}. The slot's parameter is the
            // interface's non-nullable declaration, so the value is always
            // present — the same reasoning ensureNullableWideningThunk's own
            // thunk uses.
            auto* carrier = llvm::cast<llvm::StructType>(specArgTy);
            llvm::Value* res = builder.CreateInsertValue(
                llvm::UndefValue::get(carrier),
                llvm::ConstantInt::get(carrier->getElementType(0), 1), {0u});
            implArgs.push_back(builder.CreateInsertValue(res, &arg, {1u}));
        }
        ++paramIdx;
    }
    // A void-returning method must not be given a name (the IR verifier
    // rejects a named void value) — the same guard as
    // ensureNullableWideningThunk's.
    bool isVoidRet = specTy->getReturnType()->isVoidTy();
    llvm::Value* result = builder.CreateCall(
        specTy, specFn, implArgs, isVoidRet ? llvm::Twine() : "nw.ret");
    if (isVoidRet)
        builder.CreateRetVoid();
    else
        builder.CreateRet(result);
    currentFn = savedFn;
    if (savedBB) builder.SetInsertPoint(savedBB);
    return thunk;
}


// fix #10816 (§11.2 rule 1, v0.363): per parameter, whether the
// IMPLEMENTATION DECLARES a nullable value type (`x: int?`) — the only shape
// buildItableSlotAbiBridge may box. Read from the DECLARATION, never from the
// substitution, exactly as ensureNullableWideningThunk reads it: a bare `T` at
// `T := int?` is the §14.1 erasure mismatch, not a §11.2 widening.
//
// A free function, for the same reason buildItableSlotAbiBridge is one
// (LlvmBackend_impl.hpp is included by EVERY codegen translation unit, and
// this fix must not turn every worktree's build into a full rebuild — lane
// contract item 20): the Emitter's state it needs is passed in. The
// "is this a nullable value type" predicate is passed as a callable because
// `isNullableValueTy` is a private Emitter member.
static std::vector<bool> itableImplDeclaresNullable(
        const sema::SemaContext& ctx, const sema::MethodSymbol* impl,
        const std::function<bool(const sema::TypeRef*)>& isNullableValueTy) {
    std::vector<bool> out;
    if (!impl) return out;
    for (sema::Symbol* p : impl->params) {
        const sema::TypeRef* pr = nullptr;
        if (auto* ps = dynamic_cast<sema::ParameterSymbol*>(p))
            pr = ps->resolvedDeclType
                     ? ps->resolvedDeclType
                     : (ps->declType ? ctx.resolvedType(*ps->declType)
                                     : nullptr);
        out.push_back(pr && isNullableValueTy(pr));
    }
    return out;
}


// fix #10815 (§11.2 rule 1, v0.363): the FUNCTION TYPE an itable slot's
// constant presents — the shared slot holds either the implementation's own
// body or the §11.2 widening thunk (which has the INTERFACE's ABI). Null when
// the slot holds no function at all (an unimplemented member) or a value that
// is not a function pointer.
static llvm::FunctionType* itableSlotFnType(llvm::Constant* slot) {
    if (!slot) return nullptr;
    if (auto* fn = llvm::dyn_cast<llvm::Function>(slot))
        return fn->getFunctionType();
    if (auto* ce = llvm::dyn_cast<llvm::ConstantExpr>(slot))
        if (ce->isCast())
            if (auto* fn =
                    llvm::dyn_cast<llvm::Function>(ce->getOperand(0)))
                return fn->getFunctionType();
    return nullptr;
}


// #1592 / §12.1: find the INTRODUCING (non-override) virtual declaration for
// `ms` by walking the base-class chain while the same vtable slot continues
// to be present on the ancestor. buildVtable copies + overwrites the base's
// slot array for every subclass, so a slot is present at index i in every
// class from its introducing declarer downward — walking up stops at the
// first ancestor missing it. Returns `ms` itself when no slot info is
// available (e.g. a non-virtual/static method, which emitMethodCall never
// reaches this from anyway) or `ms` already is the introducing declaration.
const sema::MethodSymbol* Emitter::introducingVirtualMethod(
        const sema::MethodSymbol* ms) {
    if (!ms || !ms->parent) return ms;
    auto slotIt = vtableSlot_.find(ms);
    if (slotIt == vtableSlot_.end() || slotIt->second < kVirtualMethodsBase)
        return ms;
    unsigned idx = slotIt->second - kVirtualMethodsBase;
    const sema::TypeSymbol* introClass = ms->parent;
    for (const sema::TypeSymbol* cur = ms->parent; cur; ) {
        const sema::TypeSymbol* base = symbol_queries::baseClassOf(cur);
        if (!base) break;
        auto vmIt = vtableMethods_.find(base);
        if (vmIt == vtableMethods_.end() || idx >= vmIt->second.size() ||
            !vmIt->second[idx].method)
            break;
        introClass = base;
        cur = base;
    }
    auto vmIt = vtableMethods_.find(introClass);
    if (vmIt == vtableMethods_.end() || idx >= vmIt->second.size() ||
        !vmIt->second[idx].method)
        return ms;
    return vmIt->second[idx].method;
}

// #1592: which 0-based parameter positions does ANY contributor anywhere in
// rootMs's whole virtual-slot family widen (base `T` → some override's `T?`,
// a VALUE type)? Scans every class in the program that is rootMs->parent or
// a (transitive) subclass of it — the same whole-program subclass scan
// emitVirtualGenericDispatch already performs (LlvmBackend_Calls2.cpp) — and
// for each finds that class's own installed contributor for this slot (by
// name+arity, via vtableNameSlot_/vtableMethods_), comparing its declared
// parameter types against rootMs's own. Memoized per rootMs: a hierarchy scan
// runs at most once per distinct virtual-slot family.
const std::vector<bool>& Emitter::widenedParamPositions(
        const sema::MethodSymbol* rootMs) {
    static const std::vector<bool> kEmpty;
    if (!rootMs || !rootMs->parent) return kEmpty;
    auto cached = vtableFamilyWidenedParams_.find(rootMs);
    if (cached != vtableFamilyWidenedParams_.end()) return cached->second;
    std::vector<bool>& result = vtableFamilyWidenedParams_[rootMs];
    result.assign(rootMs->params.size(), false);

    auto isSubclassOf = [&](const sema::TypeSymbol* c,
                            const sema::TypeSymbol* anc) {
        for (const sema::TypeSymbol* t = c; t; t = symbol_queries::baseClassOf(t))
            if (t == anc) return true;
        return false;
    };
    // fix #5122 follow-up (§12.1, v0.313): the slot key stored in
    // vtableNameSlot_ is now methodSlotKey(rootMs) (name + arity + each
    // param's type spelling), not the bare name+arity #5122 replaced. A
    // stale name+arity key here never matches an entry in vtableNameSlot_
    // (every stored key now carries the type-spelling suffix), so this scan
    // silently found NO contributor for any slot family, `result` stayed
    // all-false, and a value-typed nullable-widening override (`int` ->
    // `int?`) dispatched through a base-typed reference called the WIDENED
    // body with the NARROW (un-widened) ABI — the exact #1592 corruption
    // this function exists to prevent (confirmed empirically: printed 1
    // instead of 7, tests/codegen/virtual_dispatch_test.cpp
    // override_valuetype_widen_dispatched_via_base_typed_reference).
    // methodSlotKey(rootMs) reproduces the SAME key buildVtable used to
    // install rootMs's own slot, so the lookup below finds it again.
    std::string key = methodSlotKey(rootMs);
    for (const auto& sym : ctx_.symbols()) {
        auto* ts = dynamic_cast<const sema::TypeSymbol*>(sym.get());
        if (!ts || ts->kind != ast::TypeDeclKind::Class) continue;
        if (!isSubclassOf(ts, rootMs->parent)) continue;
        auto nsIt = vtableNameSlot_.find(ts);
        if (nsIt == vtableNameSlot_.end()) continue;
        auto slotIt = nsIt->second.find(key);
        if (slotIt == nsIt->second.end() ||
            slotIt->second < kVirtualMethodsBase)
            continue;
        unsigned idx = slotIt->second - kVirtualMethodsBase;
        auto vmIt = vtableMethods_.find(ts);
        if (vmIt == vtableMethods_.end() || idx >= vmIt->second.size())
            continue;
        const sema::MethodSymbol* leaf = vmIt->second[idx].method;
        if (!leaf) continue;
        for (std::size_t pi = 0; pi < leaf->params.size() &&
                                  pi < result.size(); ++pi) {
            sema::TypeRef* lpt = paramTypeOf(leaf->params[pi]);
            sema::TypeRef* rpt = paramTypeOf(rootMs->params[pi]);
            if (lpt && isNullableValueTy(lpt) &&
                !(rpt && isNullableValueTy(rpt)))
                result[pi] = true;
        }
    }
    return result;
}

// #1592: rootMs's own declared function type with each widened position's
// parameter type replaced by the tagged nullable-value struct. Identical to
// methodFnType(rootMs) when `widened` is all-false (or empty).
llvm::FunctionType* Emitter::uniformVtableFnType(
        const sema::MethodSymbol* rootMs, const std::vector<bool>& widened) {
    llvm::FunctionType* base = methodFnType(rootMs);
    if (!base) return nullptr;
    std::vector<llvm::Type*> paramTys(base->param_begin(), base->param_end());
    for (std::size_t pi = 0; pi < widened.size(); ++pi) {
        if (!widened[pi]) continue;
        std::size_t ai = pi + 1;  // skip the receiver slot
        if (ai >= paramTys.size()) continue;
        sema::TypeRef* pt = paramTypeOf(rootMs->params[pi]);
        if (!pt) continue;
        sema::TypeRef nn = *pt;
        nn.nullable = true;
        paramTys[ai] = nullableValueStructTy(&nn);
    }
    return llvm::FunctionType::get(base->getReturnType(), paramTys,
                                   /*isVarArg=*/false);
}

// #1592 / §12.1: adapter thunk that presents rootMs's whole family's uniform
// (possibly-widened) ABI for a contributor (`leafMs`) whose OWN compiled body
// is still the narrow, un-widened form — the un-overridden base body, or a
// sibling override that never widened. Mirrors ensureNullableWideningThunk
// above (adapts an ABI mismatch by boxing/unboxing at a thunk boundary) but
// for the vtable side and in the OPPOSITE direction: here the thunk's OWN
// signature is the WIDE uniform ABI, and it UNBOXES each widened argument
// before forwarding to the leaf's real narrow-ABI body.
//
// Unboxing needs no runtime null check because of WHERE this thunk is
// reachable from. This thunk is only ever installed for a contributor whose
// OWN declared parameter is still narrow at the widened position — i.e. a
// class that is NOT at or below the point in the hierarchy where widening
// was introduced. By Liskov substitution, no variable whose STATIC type
// already sees the widened `T?` parameter can ever hold a runtime object
// that dispatches to this contributor (such a static type's own class is
// necessarily at or below the widening point, hence so is any object it can
// reference, and that object's OWN contributor — installed directly, not via
// this thunk — is the one reached instead). So every call that reaches this
// thunk resolved through a narrow (`T`-declaring) static type, which
// `emitMethodCall`'s uniform-ABI dispatch (LlvmBackend_Calls2.cpp) can only
// ever have populated with a definite (non-null) boxed value — the boxed
// struct this thunk unboxes always has hasValue=true.
llvm::Function* Emitter::ensureVtableWideningThunk(
        const sema::MethodSymbol* rootMs, const sema::MethodSymbol* leafMs,
        const std::vector<bool>& widened) {
    if (!rootMs || !leafMs) return nullptr;
    // #1766 / §12.1 / §14: this thunk exists SOLELY to unbox widened
    // nullable-value parameters (#1592) — its body forwards every argument,
    // unboxing only the positions this slot's virtual family actually widened.
    // If NO position is widened it has nothing to adapt, and the only way it
    // could still be reached is an UNRELATED signature difference it cannot
    // legitimately bridge: a generic base method returning the type parameter
    // `T` lowers its vtable-slot return type to the erased `i32` placeholder
    // (methodFnType over the un-instantiated `Base<T>`), while a
    // reference-typed override (`T` = string, a class, ...) returns `ptr`.
    // Emitting a pass-through thunk there produced malformed IR (`ret ptr`
    // from an `i32`-typed function): the AOT verifier rejected it; the JIT,
    // which skips the verifier, silently ran it. Bail so the vtable slot holds
    // the override fn directly (the slot is an opaque `ptr`; the virtual call
    // site substitutes `T` and types the call on its own).
    bool anyWidened = false;
    for (bool w : widened)
        if (w) { anyWidened = true; break; }
    if (!anyWidened) return nullptr;
    auto cacheIt = vtableWideningThunks_.find(leafMs);
    if (cacheIt != vtableWideningThunks_.end()) return cacheIt->second;

    auto fIt = methodFns_.find(const_cast<sema::MethodSymbol*>(leafMs));
    if (fIt == methodFns_.end() || !fIt->second) return nullptr;
    llvm::Function* implFn = fIt->second;
    llvm::FunctionType* implTy = implFn->getFunctionType();
    llvm::FunctionType* uniformTy = uniformVtableFnType(rootMs, widened);
    if (!uniformTy || uniformTy == implTy) return nullptr;  // no thunk needed
    if (uniformTy->getNumParams() != implTy->getNumParams()) return nullptr;
    // fix #10796 / §12.1 / §14.1 (v0.363): this thunk's body UNBOXES each
    // widened argument — it extracts the payload of the uniform (boxed) struct
    // and forwards the BARE value to the leaf's own body, then returns the
    // leaf's result unchanged. That forwarding is well-typed only when the two
    // ABIs differ EXACTLY by that boxing: the uniform parameter must be a
    // nullable-value struct whose payload IS the leaf's parameter type, and the
    // two functions must agree on the RETURN type.
    //
    // It is NEITHER when the leaf's own parameter is already the boxed (wide)
    // form with a DIFFERENT payload. The uniform ABI is derived from the ROOT
    // declaration (the introducing member), whose parameter type in a GENERIC
    // root is the erased type parameter (the `i32` placeholder), while the
    // leaf — an override in a derived generic class over a CONCRETE type
    // argument (`class E<U>: VB<R>` with `override M(x: R?)`) — compiles
    // against the concrete type. Extracting the erased `i32` payload and
    // passing it where the concrete `{ i8, %record.R }` is expected emitted
    // malformed IR ("Call parameter type does not match function signature!")
    // and the AOT verifier rejected the WHOLE module, so the program never
    // compiled. The interface-side twin (ensureNullableWideningThunk, #1183 /
    // §11.2) declines the same shape: "A thunk here would emit a malformed
    // forwarding call (passing an i32 thunk-arg to a concrete-T parameter).
    // Skip the thunk whenever any mismatch is not a nullable-value widening."
    // Decline it here too: the vtable slot is an opaque `ptr`, so the slot
    // holds the leaf's OWN function and the virtual call site types the call
    // on its own (the generic dispatch path, emitVirtualGenericDispatch,
    // reaches the CONCRETE per-instantiation body, which agrees with this
    // contributor's ABI).
    if (uniformTy->getReturnType() != implTy->getReturnType()) return nullptr;
    for (unsigned ai = 1; ai < uniformTy->getNumParams(); ++ai) {
        llvm::Type* uniformArgTy = uniformTy->getParamType(ai);
        llvm::Type* implArgTy = implTy->getParamType(ai);
        if (uniformArgTy == implArgTy) continue;
        auto* boxed = llvm::dyn_cast<llvm::StructType>(uniformArgTy);
        if (!boxed || boxed->getNumElements() != 2) return nullptr;
        if (boxed->getElementType(1) != implArgTy) return nullptr;
    }

    std::string name = "bz$vw$" +
                       std::string(leafMs->parent ? leafMs->parent->name : "") +
                       "$" + std::string(leafMs->name);
    auto* thunk = llvm::Function::Create(
        uniformTy, llvm::GlobalValue::InternalLinkage, name, module_.get());
    vtableWideningThunks_[leafMs] = thunk;

    // Save/restore builder state (same pattern as ensureNullableWideningThunk
    // / emitEventAccessor — this may run during declareVtables, before method
    // bodies are emitted).
    llvm::Function* savedFn = currentFn_;
    llvm::BasicBlock* savedBB = builder_.GetInsertBlock();
    currentFn_ = thunk;
    auto* entry = llvm::BasicBlock::Create(llvm_, "entry", thunk);
    builder_.SetInsertPoint(entry);

    std::vector<llvm::Value*> implArgs;
    unsigned paramIdx = 0;
    for (llvm::Argument& arg : thunk->args()) {
        llvm::Type* uniformArgTy = uniformTy->getParamType(paramIdx);
        llvm::Type* implArgTy = implTy->getParamType(paramIdx);
        if (uniformArgTy == implArgTy || paramIdx == 0) {
            // Receiver (ptr), or a position not widened for this leaf: pass
            // through unchanged.
            implArgs.push_back(&arg);
        } else {
            // Unbox: the uniform (family-wide) ABI passes the tagged
            // {i8 hasValue, T} struct here; leafMs's own narrow body wants
            // the bare T. Always safe — see the function comment above.
            implArgs.push_back(
                builder_.CreateExtractValue(&arg, {1u}, "vw.val"));
        }
        ++paramIdx;
    }
    // A void-returning call must not be given a name (the IR verifier
    // rejects a named void value), so only name it when there's a real
    // return value to forward.
    bool isVoidRet = implTy->getReturnType()->isVoidTy();
    llvm::Value* result = builder_.CreateCall(
        implTy, implFn, implArgs, isVoidRet ? llvm::Twine() : "vw.ret");
    if (isVoidRet)
        builder_.CreateRetVoid();
    else
        builder_.CreateRet(result);

    currentFn_ = savedFn;
    if (savedBB) builder_.SetInsertPoint(savedBB);
    return thunk;
}


// fix #4952 (§4.6 "string" / §28.3 "Unbound owned temporaries" / §28.9,
// v0.307): see the declaration comment (LlvmBackend_impl.hpp) for the full
// rationale. Builds/memoizes (keyed by the raw accessor `fn`, already unique
// per (property, spec-tag) via ensurePropertyAccessorFn/buildSpecializedAccessorFn's
// own memoization) a thin forwarding thunk that retains the getter's return
// value before handing it back, so every DYNAMIC caller sees a guaranteed +1 —
// mirroring isUserMethodStringReturnCall's treatment of virtual/interface
// METHOD calls, which trusts the compiled body unconditionally rather than
// re-deriving producer-vs-borrow from a (possibly absent, possibly different)
// static declaration.
//
// fix #5320 (§28.9 / §23.2, v0.313): every vtable/itable slot-fill site now
// passes `allowNullableResult=true`, so `string?` virtual/interface property
// getters are also normalized. Without this, `isPlusOneStringProducer`'s
// fast path returned `false` for a nullable dynamic read, so no release fired
// and the fresh string leaked. bz_string_retain is null-safe, so a null return
// is a no-op; the non-nullable `string` path is unchanged.
llvm::Function* Emitter::ensureVirtualStringGetterOwnershipThunk(
        const sema::PropertySymbol* impl, llvm::Function* fn,
        bool allowNullableResult) {
    if (!fn || !impl) return fn;
    // fix #5342 (§2.5 / §23.2 / §14.1 / §28.9, v0.313): the nullable-capable
    // mode is a DIFFERENT normalization of the same accessor (it wraps a
    // `string?` getter the non-nullable mode declines outright), so it needs
    // its own memo table — sharing one would hand a `true`-mode caller the
    // `false`-mode thunk, or vice versa, for the same raw accessor. Both modes
    // build the identical body (a bare forward plus one null-safe retain), so
    // the code below is shared; only the declared-type gate and the cache key
    // differ. Every pre-existing vtable/itable call site uses the default
    // `false` and therefore the original table, unchanged.
    auto& cache = allowNullableResult ? virtualStringGetterNullableOwnershipThunks_
                                      : virtualStringGetterOwnershipThunks_;
    auto cacheIt = cache.find(fn);
    if (cacheIt != cache.end())
        return cacheIt->second;

    if (impl->isIndexer) return fn;  // indexer: out of scope here
    // SEAM-ACCESSOR: both-sources — `pd` is null for an imported `impl`
    // (ModuleLoader never reconstructs a body-less imported PropertyDecl),
    // and `retTy` below explicitly falls back to `ctx_.importedMemberType`
    // in that case, per the #4952 follow-up comment (imported-symbol seam
    // audit #3152). `pd && pd->isIndexer` is a redundant local-only
    // belt-and-suspenders check: `impl->isIndexer` above already answers
    // correctly for both a local and an imported symbol.
    auto* pd = dynamic_cast<const ast::PropertyDecl*>(impl->decl);
    if (pd && pd->isIndexer) return fn;

    // fix #4952 follow-up (§2.8.3 rule 4 seam, same family as umbrella
    // #3152): `impl` may be an IMPORTED PropertySymbol — an interface/
    // virtual property whose actually-installed override lives in a
    // dependency module, reached via classPropertyByName walking an
    // imported base, or via a generic-instantiation re-specialization of
    // an imported template. `impl->decl` is then null (ModuleLoader never
    // reconstructs a body-less imported PropertyDecl), so `pd->type` is
    // unavailable; fall back to the SAME importedMemberType side table
    // every other imported-member-type read in this file already
    // consults (ctx_.importedMemberType, SemaContext.hpp) instead of
    // bailing unwrapped. Bailing here would be UNSOUND, not merely
    // conservative: this thunk's caller (isPlusOneStringProducer's
    // dynamicSlot fast path, just above) classifies EVERY dynamically-
    // slotted non-nullable-string property read as a +1 and WILL release
    // it, so handing back an unwrapped raw accessor whose actual (here
    // uninspectable) body is a genuine borrow would be released one
    // reference too many on every call — the dangerous over-release/UAF
    // direction this project's discipline forbids, not the safe leak
    // direction. Always retaining below (never skipping the wrap, since
    // an imported body's producer-vs-borrow status cannot be proven the
    // way a local `pd` body's can via computedGetterOf/blockGetterOf) is
    // always safe: at worst an already-+1 imported producer gets
    // over-retained, which only leaks one reference — it can never free a
    // still-live object.
    const sema::TypeRef* retTy =
        pd ? (pd->type ? ctx_.resolvedType(*pd->type) : nullptr)
           : ctx_.importedMemberType(impl);
    const bool declaredString =
        retTy && retTy->kind == sema::TypeRef::Kind::Primitive &&
        retTy->primitive == sema::PrimitiveType::String;
    // fix #10459 (§23.2 / §28.3 clause 1 / §28.9, v0.361): a getter whose
    // block body was normalized at every exit (`ensurePropertyAccessorFn`,
    // `exitNormalizedSlotGetters_`) already hands back +1.
    if (exitNormalizedSlotGetters_.count(fn)) return fn;
    if (declaredString) {
        if (retTy->nullable && !allowNullableResult) return fn;
        // "Already +1" is decided the SAME way `isPlusOneStringProducer`'s
        // own property arm decides a DIRECT read of this body: an
        // expression body, or a block that is exactly one `return <expr>;`
        // (`slotGetterBodyYieldsPlusOneString`). The helper keys off
        // `impl->decl` and answers "no" for an imported `impl` (no AST body
        // to inspect), so an imported getter always falls through to "wrap"
        // — the safe default established just above. Wrapping a body that
        // already hands back a fresh +1 would leak one reference on every
        // dynamic call, so such a getter is installed raw.
        if (slotGetterBodyYieldsPlusOneString(impl)) return fn;
    } else {
        // fix #10459 (§23.2 / §28.3 clause 1 / §28.9, v0.361): the callee
        // half of the read-face rule for a getter DECLARED `T`. The dynamic
        // read is judged on its own type under the reader's substitution
        // (`IHas<string>.P` is a `string`, so the reader transfers +1); the
        // slot must therefore hold +1 whenever the getter's result is a
        // `string` under the substitution its body was lowered under. That
        // judgement was recorded when the body was emitted
        // (`substStringSlotGetters_`) — this function runs at slot-fill
        // time, when that substitution may already have been restored.
        // This gate used to read the DECLARED type, so a `T` getter filled
        // the slot with its body's raw value, and every dynamic read of a
        // borrow-bodied one released a reference nobody had taken (MEASURED
        // on r30-c1: `g.P` through `IHas<string>` over `property P: T =>
        // _v;` aborted with a refcount over-release).
        auto recIt = substStringSlotGetters_.find(fn);
        if (recIt == substStringSlotGetters_.end()) return fn;
        if (recIt->second.nullable && !allowNullableResult) return fn;
        if (recIt->second.bodyYieldsPlusOne) return fn;
    }

    std::string name = "bz$vsg$" +
                       std::string(impl->parent ? impl->parent->name : "") +
                       "$" + std::string(impl->name) +
                       (allowNullableResult ? "$n" : "");
    llvm::FunctionType* fnTy = fn->getFunctionType();
    auto* thunk = llvm::Function::Create(
        fnTy, llvm::GlobalValue::InternalLinkage, name, module_.get());
    // fix #5342: the `$n` suffix above keeps the two modes' InternalLinkage
    // symbols distinct for a property both modes wrap; the mode-specific cache
    // above is what guarantees a given caller always gets the normalization its
    // own classification half expects.
    cache[fn] = thunk;

    // Save/restore builder state (same pattern as ensureVtableWideningThunk —
    // this may run during declareVtables/specializedVtableFor, before every
    // method body is emitted).
    llvm::Function* savedFn2 = currentFn_;
    llvm::BasicBlock* savedBB2 = builder_.GetInsertBlock();
    currentFn_ = thunk;
    auto* entry = llvm::BasicBlock::Create(llvm_, "entry", thunk);
    builder_.SetInsertPoint(entry);

    std::vector<llvm::Value*> args;
    args.reserve(thunk->arg_size());
    for (llvm::Argument& a : thunk->args()) args.push_back(&a);
    llvm::Value* result = builder_.CreateCall(fnTy, fn, args, "vsg.ret");
    // #422: bz_string_retain is null/sentinel-safe, so this is correct even
    // when the borrow-bodied getter's read returns a null string reference.
    refs_->emitStringRetain(result);
    builder_.CreateRet(result);

    currentFn_ = savedFn2;
    if (savedBB2) builder_.SetInsertPoint(savedBB2);
    return thunk;
}


// §24 (#477 B7): emit a per-class event accessor `ptr get(ptr this)` that
// returns the object's backing EventSource<T> (the event's instance field).
// Cached per EventSymbol. Self-contained: saves/restores the builder so it may
// run during declareVtables (before method bodies are emitted).
llvm::Function* Emitter::emitEventAccessor(const sema::TypeSymbol* cls,
                                           const sema::EventSymbol* es) {
    if (auto it = eventAccessorFns_.find(es); it != eventAccessorFns_.end())
        return it->second;
    auto idxIt = fieldIndex_.find(es);
    if (idxIt == fieldIndex_.end()) return nullptr;  // no backing slot

    auto* fnTy = llvm::FunctionType::get(ptrTy(), {ptrTy()}, false);
    std::string name = "bz$" + std::string(cls->name) + "$" +
                       std::string(es->name) + "$evtget";
    auto* fn = llvm::Function::Create(
        fnTy, llvm::GlobalValue::InternalLinkage, name, module_.get());
    eventAccessorFns_[es] = fn;

    // Save/restore the per-function emitter state (mirrors other synthesized
    // function bodies, e.g. emitInstanceInitFunction).
    llvm::Function* savedFn = currentFn_;
    auto* savedInsert = builder_.GetInsertBlock();

    currentFn_ = fn;
    auto* entry = llvm::BasicBlock::Create(llvm_, "entry", fn);
    builder_.SetInsertPoint(entry);
    llvm::Value* thisArg = &*fn->args().begin();
    llvm::StructType* st = classStruct(cls);
    llvm::Value* slot = builder_.CreateStructGEP(st, thisArg, idxIt->second);
    llvm::Value* src = builder_.CreateLoad(ptrTy(), slot, "evt.src");
    builder_.CreateRet(src);

    currentFn_ = savedFn;
    if (savedInsert) builder_.SetInsertPoint(savedInsert);
    return fn;
}


// fix #3483 / #7417 (§28.12, v0.350; the #3493 ruling): the itmap key of the
// built-in `IAsyncDisposable` dispatch entry (see the header comment). Its
// address is the identity `bz_itable_lookup` compares, so it is LinkOnceODR
// under one fixed name — fix #2776's linkage for a compiler-provided interface
// descriptor (§2.8.4 rule 5: one runtime identity per process) — and every
// module that builds an itmap or performs the lookup agrees on it. It is only
// ever compared, never read, so its contents are a placeholder.
llvm::GlobalVariable* Emitter::asyncDisposableItabKey() {
    static constexpr const char* kName = "td$bz$IAsyncDisposable";
    if (llvm::GlobalVariable* gv = module_->getNamedGlobal(kName)) return gv;
    auto* arrTy = llvm::ArrayType::get(ptrTy(), 1);
    return new llvm::GlobalVariable(
        *module_, arrTy, /*isConstant=*/true,
        llvm::GlobalValue::LinkOnceODRLinkage,
        llvm::ConstantArray::get(
            arrTy, {llvm::ConstantPointerNull::get(ptrTy())}),
        kName);
}


// narrow #3483 / fix #7531 (§28.12 and §14.2 rule 1, v0.350): see the header
// comment. The interface member is `method DisposeAsync(): Task;` (§28.12), and
// §11.2 matches an implementing member by name, arity, type-parameter count,
// parameter types and an EXACTLY equal return type. The return type is read
// where the method lives: the resolved `ast::MethodDecl` return for a local
// body, `importedReturnType` for an imported one (there is no `MethodDecl`).
bool Emitter::isAsyncDisposableDisposeAsyncSignature(
        sema::MethodSymbol* ms) const {
    if (!ms || ms->name != "DisposeAsync" || symbol_queries::isStaticMethod(ms)) return false;
    if (!ms->params.empty() || !ms->genericParams.empty()) return false;
    const sema::TypeRef* rt = nullptr;
    if (ctx_.isImported(ms)) {
        rt = ctx_.importedReturnType(ms);
    } else {
        // SEAM-ACCESSOR: local-path cast; the imported case returned above.
        auto* md = dynamic_cast<const ast::MethodDecl*>(ms->decl);
        if (!md || !md->returnType) return false;
        rt = ctx_.resolvedType(*md->returnType);
    }
    // Exactly the built-in `Task`: named, non-nullable, no type arguments
    // (`Task<T>` is a different named type), and the built-in — either no
    // declaration at all or the declaration-less builtin class symbol, as
    // `isTaskTypeName` reads it. A USER type spelled `Task` has a `decl`.
    if (!rt || rt->kind != sema::TypeRef::Kind::Named || rt->nullable ||
        !rt->genericArgs.empty())
        return false;
    if (rt->declaration)
        return !rt->declaration->decl && rt->declaration->name == "Task";
    return rt->headName() == "Task";
}

sema::MethodSymbol* Emitter::asyncDisposableDisposeAsyncOf(
        const sema::TypeSymbol* cls) const {
    if (!cls || cls->kind != ast::TypeDeclKind::Class) return nullptr;
    // §14.2 rule 1, by IDENTITY of the built-in interface (a user interface
    // that happens to be spelled `IAsyncDisposable` is another type, §2.8.3
    // rule 3): the class lists it, lists an interface extending it, or
    // inherits from a class that does — `inheritsBuiltinInterface` is the
    // cycle-guarded walk over exactly that closure. §28.12: "Only an object
    // whose class does not implement `IAsyncDisposable` takes the synchronous
    // disposal" — so a class outside this closure gets null whatever members
    // it happens to spell `DisposeAsync`.
    if (!sema::inheritsBuiltinInterface(cls, "IAsyncDisposable")) return nullptr;
    // The most-derived level first, so an `override` wins over the member it
    // overrides (the static arm then reads `vtableSlot_` for the dispatch).
    // `methodFns_` membership: the member has a body this module can call.
    for (const sema::TypeSymbol* t = cls; t; t = symbol_queries::baseClassOf(t)) {
        for (sema::Symbol* m : t->members) {
            auto* ms = dynamic_cast<sema::MethodSymbol*>(m);
            if (!ms || !isAsyncDisposableDisposeAsyncSignature(ms)) continue;
            if (!methodFns_.count(ms)) continue;
            return ms;
        }
    }
    return nullptr;
}


// fix #8256 (stdlib §1 *Extensibility*, §7.1 / §7.4, spec §12.7, v0.355): the
// COMPILER-KNOWN I/O CLASS HEADS — `Stream` (§7.1), `TextReader` and
// `TextWriter` (§7.4) — are the built-in classes stdlib §1 opens to a
// user-declared subclass.
//
// The heads have no TypeSymbol of their own (a built-in class), so they are
// recorded on the USER class's `nonSymbolBaseRefs` — the same place the
// built-in INTERFACES land (Symbol.hpp's `nonSymbolBaseRefsOf`) — and NOT on
// `baseTypes` (which carries only user bases). The walk therefore mirrors
// `sema::builtinExceptionBaseOf`: at each level of the USER base chain, read
// the declaration-less base refs and keep the ones naming an I/O head.
//
// The result is the list of I/O heads the class is an instance of (§12.7), and
// `declareVtables` appends each head's runtime descriptor to the class's own
// descriptor chain so `emitIsA` finds it.
static std::vector<std::string> builtinIoAncestorsOf(const sema::TypeSymbol* t) {
    std::vector<std::string> out;
    unsigned guard = 0;
    for (const sema::TypeSymbol* cur = t; cur && guard < 256u; ++guard) {
        for (const sema::TypeRef* br : sema::nonSymbolBaseRefsOf(cur)) {
            if (!br || br->kind != sema::TypeRef::Kind::Named || br->declaration)
                continue;
            const std::string_view h = br->headName();
            if (h == "TextWriter" || h == "TextReader" || h == "Stream")
                out.push_back(std::string(h));
        }
        const sema::TypeSymbol* next = nullptr;
        for (const sema::TypeSymbol* b : cur->baseTypes) {
            if (b && b != cur && b->kind == ast::TypeDeclKind::Class) {
                next = b;
                break;
            }
        }
        cur = next;
    }
    return out;
}


void Emitter::declareVtables() {
    // Pass 0 (CG35-itable): assign each interface method its 0-based position
    // within that interface's non-static method declaration order. This index
    // (ifaceMethodIndex_[ms]) is used to GEP into the per-(class×interface)
    // itable array at dispatch time. The old dense shared slot region
    // (ifaceMethodSlot_ / ifaceSlotCount_) is gone; each interface now has its
    // own per-pair itable, looked up at runtime via bz_itable_lookup.
    for (const auto& sym : ctx_.symbols()) {
        auto* ts = dynamic_cast<const sema::TypeSymbol*>(sym.get());
        if (!ts || ts->kind != ast::TypeDeclKind::Interface) continue;
        unsigned idx = 0;
        for (sema::Symbol* m : ts->members) {
            auto* ms = dynamic_cast<sema::MethodSymbol*>(m);
            if (ms && !symbol_queries::isStaticMethod(ms))
                ifaceMethodIndex_[ms] = idx++;
        }
        // §24 (#477 B7): interface events follow the methods in the itab,
        // each holding a per-class EventSource accessor. Indices continue from
        // the method count so method positions are unchanged. Sync events only.
        for (sema::Symbol* m : ts->members) {
            auto* es = dynamic_cast<sema::EventSymbol*>(m);
            if (!es) continue;
            // SEAM-ACCESSOR: this loop walks ctx_.symbols() only (never
            // imported -- SemaContext.hpp keeps importedSymbols_ separate), so
            // this symbol is always local and its `decl` is never null for an
            // imported one. #3152
            auto* ed = dynamic_cast<const ast::EventDecl*>(es->decl);
            if (ed && !ed->isAsync) ifaceEventIndex_[es] = idx++;
        }
        // #481 / §13 / §23: interface properties follow the events in the itab,
        // each holding a per-class accessor function (getter, then setter if the
        // interface property declares one). Indices continue from the running
        // count so method/event positions are unchanged.
        // #730 / §23.4: interface INDEXERS (`property [i: T]: U;`) participate
        // too, interleaved with named properties in declaration order. The fill
        // in Pass D walks the same member order, so positions stay consistent.
        for (sema::Symbol* m : ts->members) {
            auto* ps = dynamic_cast<sema::PropertySymbol*>(m);
            if (!ps) continue;
            ifacePropertyGetIndex_[ps] = idx++;
            if (propertyHasSetter(ps)) ifacePropertySetIndex_[ps] = idx++;
        }
        // fix #2506: record this interface's total itable fn-ptr slot count
        // (the trailing owner-kind flag is appended at exactly this index —
        // see ifaceItabSlotCount_'s header comment).
        ifaceItabSlotCount_[ts] = idx;
    }
    // §12.1 / §2.5 / §2.6 (issue #426 / #328): populate ifaceMethodIndex_ for
    // IMPORTED interfaces too. A cross-module interface call (either on an
    // imported object or through an imported interface type held by the importer)
    // reaches the dispatch path in LlvmBackend_Calls.cpp with ms->parent being an
    // imported TypeSymbol. Pass 0 above only walked ctx_.symbols() (local types),
    // so ifaceMethodIndex_.find(ms) would return end() and dispatch would silently
    // bail. Mirror the same 0-based positional scheme over the imported interface's
    // non-static members, in the order the loader reconstructed them (which mirrors
    // the exporter's declaration order — the loader preserves member order). The
    // importer thus computes the SAME index k the exporter stored in its itab$C$I,
    // letting bz_itable_lookup + GEP(itab, k) reach the correct function pointer.
    // Imported symbols live in a separate list (ctx_.importedSymbols()), so the
    // local Pass 0 loop never touched them; this is the only place they are indexed.
    //
    // fix #2401 (§12.1 / §11.2 / §23 / §2.8.2 clause 1 / §2.8.3 rule 4, v0.235):
    // this mirror originally stopped at ifaceMethodIndex_ — events and properties
    // are populated by the EXACT SAME Pass 0 loop above for local interfaces (see
    // the ifaceEventIndex_/ifacePropertyGetIndex_/ifacePropertySetIndex_ fills a
    // few lines up), continuing the SAME running `idx` after the methods, but the
    // import mirror never extended past methods. A property/event resolved through
    // an IMPORTED interface (`b: IHasName` where IHasName itself comes from an
    // `import`, as opposed to #2387's shape — a LOCAL interface satisfied by an
    // IMPORTED base class) left ifacePropertyGetIndex_/ifacePropertySetIndex_/
    // ifaceEventIndex_ with no entry for that ImportedInterface's PropertySymbol/
    // EventSymbol. §2.8.3 rule 4 requires one runtime type identity "regardless of
    // which artifact produced the value" — the imported interface here is exactly
    // such a cross-artifact-produced type, and a consumer program built against it
    // must dispatch through it identically to a same-module interface (§11.2's
    // interface-matching contract makes no artifact distinction). Unlike the
    // METHOD case (#426/#328), which fails LOUD (ifaceMethodIndex_.find sites gate
    // and bail dispatch entirely, e.g. `sharedEventHandlerAdmissible` in
    // LlvmBackend_Calls2.cpp), the
    // property/event lookup sites (lowerVirtualPropertyGet/-Set in
    // LlvmBackend_Exprs.cpp, eventSourcePtr in LlvmBackend_Calls2.cpp) each fall
    // through to OTHER fallback paths that are also unpopulated for an
    // interface-parented member (no PropertyDecl body, no computed/block getter),
    // so the read/write/subscribe silently produces a default value or no-ops
    // instead of failing to compile or crashing — the worse failure mode #2401
    // documents. Continue idx from the running count (matching Pass 0's own
    // event-then-property ordering) so the importer computes the SAME per-(class×
    // interface) itable index the exporter assigned.
    if (ctx_.hasImports()) {
        for (sema::Symbol* sym : ctx_.importedSymbols()) {
            auto* ts = dynamic_cast<sema::TypeSymbol*>(sym);
            if (!ts || ts->kind != ast::TypeDeclKind::Interface) continue;
            unsigned idx = 0;
            for (sema::Symbol* m : ts->members) {
                auto* ms = dynamic_cast<sema::MethodSymbol*>(m);
                if (ms && !symbol_queries::isStaticMethod(ms))
                    ifaceMethodIndex_[ms] = idx++;
            }
            // fix #2401: mirror ifaceEventIndex_ for imported interfaces, exactly
            // as Pass 0 does for local ones above (§24 / #477 B7).
            // fix #2421 (§24/§2.8.2): eventIsAsync, not the bare decl-
            // dependent `ed->isAsync` — an IMPORTED interface's event (decl-
            // null) was silently given NO itable index here, so eventSourcePtr's
            // ifaceEventIndex_.find(es) returned end() and Subscribe/Raise
            // through the imported interface resolved to a null source (the
            // handler never fired). This was #2421's primary repro.
            for (sema::Symbol* m : ts->members) {
                auto* es = dynamic_cast<sema::EventSymbol*>(m);
                if (!es) continue;
                if (!eventIsAsync(es)) ifaceEventIndex_[es] = idx++;
            }
            // fix #2401: mirror ifacePropertyGetIndex_/ifacePropertySetIndex_ for
            // imported interfaces, exactly as Pass 0 does for local ones above
            // (#481 / §23 / #730 / §23.4).
            for (sema::Symbol* m : ts->members) {
                auto* ps = dynamic_cast<sema::PropertySymbol*>(m);
                if (!ps) continue;
                ifacePropertyGetIndex_[ps] = idx++;
                if (propertyHasSetter(ps)) ifacePropertySetIndex_[ps] = idx++;
            }
            // fix #2506: mirror the total-slot-count capture for an IMPORTED
            // interface, so the importer reads the owner-kind flag at the SAME
            // trailing index the exporter appended it at.
            ifaceItabSlotCount_[ts] = idx;
        }
    }
    // Pass A: assign vtable slots for all classes (base-first).
    for (const auto& sym : ctx_.symbols()) {
        auto* ts = dynamic_cast<const sema::TypeSymbol*>(sym.get());
        if (ts && ts->kind == ast::TypeDeclKind::Class) buildVtable(ts);
    }
    // §2.5 / §2.6 / §12 (issue #328 item 2): assign vtable slots for IMPORTED
    // classes too, so a VIRTUAL method call on an imported object dispatches
    // through the object's vtable to the correct override (vtableSlot_ /
    // vtableMethods_ gain entries for the imported methods). buildVtable reads
    // each type's members (carrying reconstructed `virtual`/`override` modifiers,
    // §12) and base chain — both reconstructed by the loader — so it computes the
    // SAME slot numbering the exporter used, provided neither module introduces
    // interface slots into the shared region (a cross-module interface-dispatch
    // limitation superseded by the ifaceMethodIndex_ fix above; class-virtual
    // dispatch — the item-2 soundness fix — is also correct). No vtable GLOBAL is
    // emitted for an imported type (Pass D below iterates only local symbols); the
    // importer installs the EXTERNAL `vt$<Type>` via the exporter's bz$<Type>$init.
    if (ctx_.hasImports()) {
        for (sema::Symbol* sym : ctx_.importedSymbols()) {
            auto* ts = dynamic_cast<sema::TypeSymbol*>(sym);
            if (ts && ts->kind == ast::TypeDeclKind::Class) buildVtable(ts);
        }
    }
    // fix #2792 (§2.8.3 rule 4, §12.7, §4.6, §8.6/§12.7 #417; v0.240): register
    // the IMPORTED classes' vtables in `bz$vtable$table`.
    //
    // That table is the ONLY thing `bz_obj_is_string` consults, and it answers
    // "this is a string" for any object whose word 0 is NOT one of the listed
    // vtables (bezel_runtime_refcounting.cpp — a whitelist NEGATION). Pass D
    // below builds the table from `allVtables_`, which only ever received the
    // vtable globals THIS module emitted; the sentence three comments up says it
    // outright ("No vtable GLOBAL is emitted for an imported type"). So every
    // instance of an imported class was misreported as a string at every
    // discriminator site, and each site then dereferenced the object through the
    // `bz.string` layout {ptr data, i64 len, i8 width, i64 rc}.
    //
    // MEASURED consequences of that misreport (two-module builds,
    // `bezelc -c lib.bzl` then `--import lib.o`) — five silent wrong values and
    // one crash, every one of them fixed here:
    //   * `x.CompareTo(y)` through an imported `IRank: IComparable<IRank>`
    //     returned 0 instead of 4 — #2792's repro. The `strRecvPossible` diamond
    //     in emitMethodCall (LlvmBackend_Calls2.cpp) took its BOTH-STRINGS arm
    //     and returned the ordinal "length difference" of two RNodes.
    //   * `x.Equals(y)` through an imported `IIdent: IEquatable<IIdent>` returned
    //     TRUE for a user `Equals` that answers FALSE — so the defect is NOT
    //     IComparable-specific; it is general to the discriminator.
    //   * `o is Plain` on an `Object` holding an imported instance was FALSE,
    //     which §2.8.3 rule 4 forbids directly: `is` tests "match identically
    //     regardless of which artifact produced the value or performs the test".
    //   * a `case` type pattern (§19.3) over the same value took the `_` arm.
    //   * `o.ToString()` on the same value produced "" instead of the §8.5
    //     default type name.
    //   * `o.Equals(b)` / `o.GetHashCode()` on the same value SIGSEGV'd — those
    //     lowerings dereference a receiver the discriminator claimed was a
    //     string, so `bz.string`'s `data` field is read out of the vtable word.
    //
    // THE FIX declares the exporter's `vt$<Type>` (same #1488 mangling, same
    // export gate Pass D applies when it DEFINES the global — public and
    // non-generic, so the symbol is guaranteed external in the dependency
    // object) and pushes it into `allVtables_`. It is a declaration only; the
    // definition stays in the dependency artifact, which `--import` links in.
    // `vtables_` is deliberately NOT populated: that map means "a vtable this
    // module emitted", and vtableOf()'s callers rely on that.
    //
    // ⚠ EXACTLY HOW FAR THIS REACHES, measured on both sides. A vtable the
    // dependency mints with INTERNAL linkage cannot be named here at all, so a
    // value the DEPENDENCY boxed (its `bvt$box$<R>` is `d`, not `D`) is still
    // misreported — #2797, which needs a linkage/ABI decision rather than a
    // guess. And an imported GENERIC class is excluded above because its vtable
    // is per-instantiation and internal in the exporter; the importer
    // monomorphizes its own `vt$C$specN` and registers it, so the discriminator
    // is fine there — but its `is` test fails for an unrelated
    // descriptor-identity reason (#2798).
    if (ctx_.hasImports()) {
        for (sema::Symbol* sym : ctx_.importedSymbols()) {
            auto* ts = dynamic_cast<sema::TypeSymbol*>(sym);
            if (!ts || ts->kind != ast::TypeDeclKind::Class) continue;
            if (ts->visibility != ast::Visibility::Public) continue;
            if (!ts->genericParams.empty()) continue;
            std::string vtName = "vt$" + type_identity::mangledTypeName(ts);
            llvm::GlobalVariable* gv = module_->getNamedGlobal(vtName);
            if (!gv) {
                // The element count is unknown here (it is the exporter's
                // virtual-slot count) and irrelevant: the global is only ever
                // taken as an opaque address. A zero-length array declaration
                // keeps the type well-formed without asserting a size.
                gv = new llvm::GlobalVariable(
                    *module_, llvm::ArrayType::get(ptrTy(), 0),
                    /*isConstant=*/true, llvm::GlobalValue::ExternalLinkage,
                    /*init=*/nullptr, vtName);
            }
            if (std::find(allVtables_.begin(), allVtables_.end(), gv) ==
                allVtables_.end())
                allVtables_.push_back(gv);  // §8.6 #417: string discriminator
        }
    }
    // fix #2797 (§2.8.3 rule 4, §12.7, §8.6 #417; v0.240): the IMPORTED
    // record/enum half of the box-vtable problem — #2792 fixed the class
    // half, this fixes the box half (#2792's "remaining half").
    //
    // A box vtable the dependency mints for a public, non-generic record, enum
    // or choice is now emitted with ExternalLinkage and a module-qualified name
    // (setupBoxDescriptors, just below the box-vtable emission); the consumer
    // DECLARES that symbol here and pushes the resulting declaration into
    // `allVtables_`, so `bz_obj_is_string`'s whitelist contains the address of
    // the vtable the dependency actually emits and a value the dependency
    // boxed is recognized as such (its word 0 is the box vtable, which is in
    // the table; without this fix the table has no entry for it and the
    // discriminator's "not a vtable ⇒ a string" premise mis-fires).
    //
    // Same export gate as #2792's class-vtable fix above (public and
    // non-generic). A non-public or generic record/enum/choice keeps Internal
    // linkage in the exporter — referencing it here would be an undefined
    // symbol at link time — so it is skipped.
    if (ctx_.hasImports()) {
        for (sema::Symbol* sym : ctx_.importedSymbols()) {
            auto* ts = dynamic_cast<sema::TypeSymbol*>(sym);
            if (!ts) continue;
            // fix #10782 (§8.6 / §2.8.3 rule 4, v0.363): a CHOICE joins the
            // record/enum here — the exporter emits its box vtable with the
            // SAME export gate (a public, non-generic type's box vtable is
            // `bvt$box$<module>.<Type>`, ExternalLinkage — setupBoxDescriptors
            // Pass D), so the consumer can declare and use it for a box that
            // crosses into an imported callee.
            if (ts->kind != ast::TypeDeclKind::Record &&
                ts->kind != ast::TypeDeclKind::Enum &&
                ts->kind != ast::TypeDeclKind::Choice)
                continue;
            if (ts->visibility != ast::Visibility::Public) continue;
            if (!ts->genericParams.empty()) continue;
            std::string boxVtName = "bvt$box$" + type_identity::mangledTypeName(ts);
            llvm::GlobalVariable* gv = module_->getNamedGlobal(boxVtName);
            if (!gv) {
                // Element count is unknown here (it is the exporter's slot
                // count) and irrelevant: the global is only ever taken as an
                // opaque address. A zero-length array declaration keeps the
                // type well-formed without asserting a size.
                gv = new llvm::GlobalVariable(
                    *module_, llvm::ArrayType::get(ptrTy(), 0),
                    /*isConstant=*/true, llvm::GlobalValue::ExternalLinkage,
                    /*init=*/nullptr, boxVtName);
            }
            if (std::find(allVtables_.begin(), allVtables_.end(), gv) ==
                allVtables_.end())
                allVtables_.push_back(gv);  // §8.6 #417: string discriminator
        }
    }
    // fix #3358 (§2.8.3 rule 4, §8.6, v0.240): the SPAN analogue of the
    // #2797 consumer-side block above. A dependency that boxes a Span value
    // emits `bvt$spanbox$<module>.<head>` with ExternalLinkage (the
    // exporter-side change in `ensureSpanBoxVtable`); the consumer DECLARES
    // that symbol here, ExternalLinkage with no initializer (the address is
    // the only thing `bz_obj_is_string` reads), and pushes it into
    // `allVtables_` so the discriminator's whitelist contains the
    // dependency's span-box vtable address. Without this declaration the
    // table has no entry for the dependency's `bvt$spanbox$<Lib>.Span`
    // (because the dependency's mint is the only DEFINITION, in the
    // dependency's .o — this is the residual #2797 left for SPAN), and the
    // "not in table ⇒ string" premise mis-fires for every Span value
    // arriving across a module boundary.
    //
    // Gate: every imported MODULE NAME (via `importedByModule` — keyed on
    // `md.moduleName` for every loaded dependency). The discriminator
    // runtime needs every dependency's `bvt$spanbox$<dep>.<head>` in its
    // own `bz$vtable$table` because a Span value the dependency boxed
    // carries the dependency's box-vtable address in its word 0, and
    // `bz_obj_is_string`'s "not in table ⇒ string" premise mis-fires
    // without it. Iterating per-module (not per-symbol, because a
    // consumer reaching the dependency through `Object`/`IReadOnlySpan`
    // has no Span TypeSymbol in `importedSymbols`) declares the four
    // heads for every dependency name. The exporter's unconditional
    // pre-mint loop below ensures each dependency emits all four heads,
    // so every consumer-side declaration here resolves at link time.
    if (ctx_.hasImports()) {
        for (const auto& [modName, _types] : ctx_.importedByModule()) {
            for (const char* head : {"Span", "ReadOnlySpan",
                                     "ArraySpan", "ReadOnlyArraySpan"}) {
                std::string boxVtName =
                    std::string("bvt$spanbox$") + modName + "." + head;
                llvm::GlobalVariable* gv =
                    module_->getNamedGlobal(boxVtName);
                if (!gv) {
                    gv = new llvm::GlobalVariable(
                        *module_, llvm::ArrayType::get(ptrTy(), 0),
                        /*isConstant=*/true,
                        llvm::GlobalValue::ExternalLinkage,
                        /*init=*/nullptr, boxVtName);
                }
                if (std::find(allVtables_.begin(), allVtables_.end(),
                              gv) == allVtables_.end())
                    allVtables_.push_back(gv);
            }
        }
    }
    // fix #2387 (§2.8.2/§2.8.3 rule 4; v0.235): declareImportedPropertyGetters
    // populates importedPropGetterFns_, which ensurePropertyAccessorFn's
    // imported-property fallback (LlvmBackend_Assign.cpp) now consults from
    // Pass D below (the itable-building loop) so a property INHERITED from an
    // imported base class, satisfying an interface obligation, gets a real
    // function pointer in its itable slot instead of ConstantPointerNull.
    // MUST run here — after propGetSlot_ is fully populated by the buildVtable
    // loops just above (both local and imported), which
    // declareImportedPropertyGetters itself reads to skip virtual properties
    // — and BEFORE Pass D, which is the first consumer. The call used to sit
    // after this whole function returned (still fine for the ordinary,
    // non-itable property-read path, which only runs during method-body
    // lowering, well after declareVtables() completes) — but Pass D runs
    // INSIDE declareVtables(), so that later call left importedPropGetterFns_
    // empty during Pass D and the fallback never found anything (confirmed by
    // probe: the fix silently did nothing until this call moved here).
    if (ctx_.hasImports()) declareImportedPropertyGetters();
    // fix #2400 (§2.8.2/§2.8.3 rule 4, §11.2, §23; v0.235): the SETTER twin of
    // the #2387 fix immediately above — same ordering requirement, same reason.
    // declareImportedPropertySetters populates importedPropSetterFns_, which
    // ensurePropertyAccessorFn's imported-property fallback now also consults
    // for isSet=true, and which propSetSlot_ must be fully populated (by the
    // buildVtable loops just above) before this runs so the "skip virtual"
    // check inside declareImportedPropertySetters is accurate. MUST run before
    // Pass D below, its first consumer.
    if (ctx_.hasImports()) declareImportedPropertySetters();
    // fix #2885 (§22.12/§22.13/§2.8.2 clause 1/§23, v0.240): the STATIC twin of
    // the two calls above. It has no Pass D obligation of its own (§11.8 defers
    // static interface properties, so no itable slot can ever hold one), but it
    // shares their placement so every imported-accessor map is populated at one
    // point in the pass order rather than three.
    if (ctx_.hasImports()) declareImportedStaticPropertyAccessors();
    // fix #2414 (§22.10/§23.4/§2.8.2 clause 1/§2.8.3 rule 4, v0.235): the
    // INDEXER analogs of the two calls immediately above — same ordering
    // requirement (propGetSlot_/propSetSlot_ from the buildVtable loops just
    // above must be populated first so the "skip virtual" gate is accurate).
    if (ctx_.hasImports()) declareImportedIndexerGetters();
    if (ctx_.hasImports()) declareImportedIndexerSetters();
    // Pass B: declare a descriptor-array global (correctly sized, no
    // initializer yet) for every class/interface, so descriptors can
    // cross-reference each other in pass C.
    //
    // #596 / §21 / §31 / §12: built-in exception types (e.g. Exception,
    // ArgumentException) have no user TypeSymbol and are absent from
    // TypeSymbol::baseTypes (declaration == nullptr), so collectTypeAndBases
    // never reaches them.  For a user class that inherits a built-in exception
    // base (e.g. `class ErrA: Exception`), the descriptor array must also list
    // the builtin ancestor descriptors (btd$Exception, …) so emitIsA's linear
    // walk finds them when testing `e is Exception` or matching a catch arm.
    // We build a parallel map builtinChainOf to record the names, then use it
    // in Pass C to append the builtin GlobalVariable* entries.
    //
    // Build a parent map once for the builtin hierarchy so we can walk upward.
    std::unordered_map<std::string, std::string> builtinParent;
    for (const auto& [name, par] : builtinExceptionHierarchy())
        builtinParent[name] = par;

    std::unordered_map<const sema::TypeSymbol*,
                       std::vector<const sema::TypeSymbol*>> supersOf;
    // #596: builtin ancestor-chain names per user-class TypeSymbol.
    std::unordered_map<const sema::TypeSymbol*,
                       std::vector<std::string>> builtinChainOf;
    // fix #8256 (stdlib §1 *Extensibility*, §7.1 / §7.4, spec §12.7, v0.355):
    // the COMPILER-KNOWN I/O CLASS ancestors of the same user class — the
    // `TextWriter` / `TextReader` / `Stream` heads it derives from. Their
    // descriptors are appended to the class's own chain in Pass C, so
    // `o is TextWriter` over an `Object` carrier that holds such a class
    // answers at run time instead of dropping the test (#8000).
    std::unordered_map<const sema::TypeSymbol*,
                       std::vector<std::string>> builtinIoChainOf;
    // #1939 (§12.7/§12.9/§31.2.1): per-instantiation descriptors of CONCRETE
    // constructed generic ancestors (class SubExc : MyExc<string>, class C2 :
    // IM<int>), appended to the shared chain in Pass C — without them the
    // chain lists only the SHARED base descriptors while precise targets
    // (`is MyExc<string>`, a catch arm) resolve the per-instantiation global
    // (#1843), so the walk never matched: a §12.7 false negative. Counted here
    // so Pass B sizes the global before creation.
    std::unordered_map<
        const sema::TypeSymbol*,
        std::vector<std::pair<const sema::TypeSymbol*,
                              std::vector<const sema::TypeRef*>>>>
        extraInstOf;
    for (const auto& sym : ctx_.symbols()) {
        auto* ts = dynamic_cast<const sema::TypeSymbol*>(sym.get());
        if (!ts) continue;
        if (ts->kind != ast::TypeDeclKind::Class &&
            ts->kind != ast::TypeDeclKind::Interface)
            continue;
        std::vector<const sema::TypeSymbol*> supers;
        collectTypeAndBases(ts, supers);
        supersOf[ts] = supers;
        // #596 / §12 / §21 / §31: collect the full builtin ancestor chain
        // for any user class (or user-class ancestor) that directly inherits a
        // built-in exception type.  directBuiltinExceptionBase walks the AST
        // TypeDecl::baseTypes chain at each user-class level to find the first
        // built-in name; we then walk builtinParent to reach the root.
        std::vector<std::string> builtinChain;
        std::string bn = directBuiltinExceptionBase(ts);
        while (!bn.empty()) {
            builtinChain.push_back(bn);
            auto pit = builtinParent.find(bn);
            bn = (pit != builtinParent.end()) ? pit->second : std::string{};
        }
        // §31.4 / §14.2 rule 1 (v0.360, #8414): a class deriving from an
        // `IFailure`-marked library class implements the marker too ("the
        // marker is inherited and cannot be shed"), so its descriptor lists
        // `btd$IFailure` after its built-in ancestors.
        if (!builtinChain.empty() &&
            common::isBuiltinFailureMarkedException(builtinChain.front()))
            builtinChain.push_back("IFailure");
        builtinChainOf[ts] = builtinChain;
        // fix #8256: the compiler-known I/O class ancestors (§7.1 / §7.4).
        builtinIoChainOf[ts] = builtinIoAncestorsOf(ts);
        extraInstOf[ts] = types_->concreteGenericBases(ts);
        // fix #3302 (§31.4, v0.357): the descriptor carries the type's OWN
        // QUALIFIED NAME one past its null terminator — the layout the box
        // instantiation descriptor already uses (`btd$builtin$<name>` =
        // {self, null, name}; see builtinInstanceDescriptorFor in
        // LlvmBackend_Layout.cpp, and the runtime's read of it in
        // bz_array_obj_tostring). §31.4's `ToString()` rendering must contain
        // "the receiver's qualified type name", and §33.3's uncaught report
        // must print the exception's type without being "defined as a call to
        // `ToString()`" — so the name has to be readable from the object
        // alone, and the descriptor is the one per-type structure every object
        // reaches through its own vtable (vtable[0]). Hence the +1: the null
        // terminator plus the name.
        //
        // The walks that answer `o is T` (emitIsA) and the runtime's own
        // header-bearing test stop AT the null, so the appended name is
        // invisible to them.
        auto* arrTy = llvm::ArrayType::get(
            ptrTy(), supers.size() + builtinChain.size() +
                         builtinIoChainOf[ts].size() +
                         extraInstOf[ts].size() + 2);
        // §2.5 / §2.6 / §12 (issue #328 / #103): a PUBLIC, non-generic class or
        // interface's type DESCRIPTOR (`td$<Type>`) is part of its cross-module
        // surface. A LOCAL class deriving from an IMPORTED base must embed the
        // base's descriptor in its own descriptor chain (Pass C) and reference it
        // for `is`/`as`; an importer implementing/using an imported interface or
        // boxing an imported value type likewise needs the descriptor. So the
        // descriptor carries EXTERNAL linkage under the same export condition the
        // vtable (`vt$<Type>`) uses, letting the importer link against this exact
        // descriptor instead of fabricating its own (which would break `is`/`as`
        // identity and, for a missing imported-base entry, crash global emission).
        // A non-public type or a generic CLASS template (per-instantiation
        // descriptor, minted importer-side by instanceDescriptorFor) keeps
        // INTERNAL linkage, so single-module codegen and private types are
        // unchanged.
        //
        // #2379 (§11.2/§13/§2.8.2, v0.234): a public GENERIC INTERFACE is the one
        // generic-template exception — export its shared, type-ERASED descriptor
        // too. Interface dispatch (CG35-itable) keys the object's itmap by the
        // INTERFACE DECLARATION's identity, never by the type argument (the
        // itable holds the IMPLEMENTING class's already-concrete method, so T's
        // representation never reaches this key — unlike a generic CLASS's own
        // placeholder-compiled body, #783/#1943, which is why that case stays
        // excluded). Before this fix an imported generic interface's `td$<I>`
        // never got an entry here (`!genericParams.empty()` excluded it) NOR a
        // matching external declaration in the importer loop below, so BOTH
        // `bz_itable_lookup`'s call-site key (LlvmBackend_Calls2.cpp) AND the
        // [td$I, itab$C$I] pair pushed into an implementing class's own itmap
        // (declareVtables Pass D) silently found `descArray_.find(iface) ==
        // end()` and skipped emitting the dispatch entirely — the callee was
        // never invoked and the call's destination local was left reading
        // uninitialized stack memory (issue #2379's "v=-943274556" garbage,
        // not a crash, not a wrong-callee call: NO callee was called at all).
        bool exportedDesc = ts->visibility == ast::Visibility::Public &&
                            (ts->genericParams.empty() ||
                             ts->kind == ast::TypeDeclKind::Interface);
        // fix #2776 (spec §2.8.4 rule 5, §2.5, v0.240): a SYNTHESIZED BUILTIN
        // interface's descriptor is emitted by EVERY module that mentions it —
        // the symbol is compiler-provided, not owned by any one artifact — so a
        // strong definition collides at link time ("multiple definition of
        // `td$IComparable'") as soon as two linked modules both name it. That
        // became reachable when the loader started resolving an IMPORTED
        // occurrence to the same builtin symbol (the #2776 identity fix), which
        // makes the consumer emit its own copy alongside the dependency's.
        //
        // linkonce_odr is what §2.8.4 rule 5 actually asks for: "a process
        // contains exactly one copy of each module's code and, for each type …
        // exactly one static state and one RUNTIME IDENTITY, regardless of link
        // mode". Merging duplicate identical definitions is precisely that
        // guarantee; keeping N strong copies is what would violate it. The ODR
        // precondition holds by construction — the definition is generated from
        // the one synthesized TypeSymbol, so every copy is identical.
        //
        // Detected by IDENTITY against builtinInterfaceSym (#1867's convention),
        // never by name, so a USER interface that happens to be called
        // `IComparable` keeps ordinary external linkage.
        // fix #3023 (§11.2 / §14.1 / §2.8.4 rule 5, v0.240): use the non-creating
        // lookup — `builtinInterfaceSym` mints and push_backs into `symbols_`
        // on a cache miss, which can reallocate the vector and invalidate the
        // `ctx_.symbols()` iterators this loop is walking. With a user-
        // declared `interface IReadOnlySpan<T>` (a builtin-interface NAME),
        // the cache is cold at this point, so the creating form dropped 8+
        // new symbols mid-iteration and the dangling iterators silently
        // skipped the user's class C (it was collected, but the post-
        // reallocation view of `symbols_` lost it). `descArray_[C]` was
        // therefore never populated, and Pass D's
        // `elems[0] = descArray_[ts]` produced a null `llvm::Constant*` that
        // `llvm::ConstantArray::get` dereferenced → SIGSEGV.
        bool synthesizedBuiltinIface =
            ts->kind == ast::TypeDeclKind::Interface && !ts->name.empty() &&
            sema::SemaContext::isSynthesizedBuiltinInterfaceName(ts->name) &&
            ts == ctx_.builtinInterfaceSymIfCached(ts->name);
        // §31.4 (v0.360, #8414): the synthesized failure marker's identity IS
        // `btd$IFailure` (setupBuiltinExceptions), the global the marked
        // library classes' descriptors already list — one runtime identity
        // for a user class listing the marker and a library class declaring
        // it. Pass C leaves its initializer alone (setupBuiltinExceptions'
        // [self, null, name] is the one content every module emits, which a
        // LinkOnceODR global must keep identical).
        if (synthesizedBuiltinIface && ts->name == "IFailure") {
            auto bit = builtinDesc_.find("IFailure");
            if (bit != builtinDesc_.end() &&
                bit->second->getValueType() == arrTy) {
                descArray_[ts] = bit->second;
                continue;
            }
        }
        descArray_[ts] = new llvm::GlobalVariable(
            *module_, arrTy, /*isConstant=*/true,
            synthesizedBuiltinIface
                ? llvm::GlobalValue::LinkOnceODRLinkage
                : (exportedDesc ? llvm::GlobalValue::ExternalLinkage
                                : llvm::GlobalValue::InternalLinkage),
            nullptr, "td$" + type_identity::mangledTypeName(ts));
    }
    // §2.5 / §2.6 / §12 (issue #328 / #103): declare EXTERNAL descriptor globals
    // for IMPORTED public, non-generic classes/interfaces that a local type's
    // descriptor chain (Pass C) or vtable (Pass D) must reference — chiefly a
    // local class deriving from an imported base, whose descriptor must embed the
    // imported base's `td$<Base>` and whose vtable's slot 0 is its own descriptor
    // (which transitively references the base's). Without this, descArray_[base]
    // is a null map default in Pass C → a malformed ConstantArray → SIGSEGV in
    // LLVM global emission. The size matches the exporter's: [self + transitive
    // bases, null], computed from the loader-reconstructed base chain so the
    // declared type exactly matches the exporter's definition. The body lives in
    // the dependency object (exported above); here we only declare it.
    //
    // #2379: mirror the exporter loop's carve-out — a public IMPORTED generic
    // INTERFACE also gets an external declaration (its type-erased identity is
    // what CG35-itable dispatch keys on, §11.2/§13; see the exporter-side
    // comment above). A generic CLASS stays excluded (its own placeholder-ABI
    // body is the #783 concern, unrelated to this descriptor).
    if (ctx_.hasImports()) {
        for (sema::Symbol* sym : ctx_.importedSymbols()) {
            auto* ts = dynamic_cast<sema::TypeSymbol*>(sym);
            if (!ts) continue;
            if (ts->kind != ast::TypeDeclKind::Class &&
                ts->kind != ast::TypeDeclKind::Interface)
                continue;
            if (descArray_.count(ts)) continue;
            if (ts->visibility != ast::Visibility::Public ||
                (!ts->genericParams.empty() &&
                 ts->kind != ast::TypeDeclKind::Interface))
                continue;
            std::vector<const sema::TypeSymbol*> supers;
            collectTypeAndBases(ts, supers);
            // fix #3302 (§31.4, v0.357): the declared size must match the
            // EXPORTER's descriptor exactly — and the exporter's carries the
            // type's qualified name one past its null terminator (the class
            // descriptor's +1 above). So the importer declares the same +1.
            // (The exporter's body, with the name, lives in the dependency
            // object; this is a declaration only.)
            auto* arrTy = llvm::ArrayType::get(ptrTy(), supers.size() + 2);
            descArray_[ts] = new llvm::GlobalVariable(
                *module_, arrTy, /*isConstant=*/true,
                llvm::GlobalValue::ExternalLinkage, /*init=*/nullptr,
                "td$" + type_identity::mangledTypeName(ts));
        }
    }
    // Pass C: fill each descriptor with [self + transitive bases, null]. A base
    // that is imported is in descArray_ as an EXTERNAL declaration from the loop
    // above; guard with .find so a not-yet-reconstructed base does not
    // default-insert a null map entry (which yields a malformed ConstantArray and
    // crashes global emission, issue #103).
    // #596 / §21 / §31 / §12: after user-type supers, also append the builtin
    // ancestor descriptors (builtinDesc_) so emitIsA finds them when testing
    // `e is Exception` or dispatching a `catch var e: Exception` arm.
    // fix #3020 (#1608): supersOf is a POINTER-KEYED unordered_map; iterate in
    // NAME order so the descriptor globals are emitted deterministically across
    // processes/forks (pointer-keyed bucket order varies with heap layout). The
    // fill is per-ts independent, so reordering cannot affect content — only the
    // .rodata global creation order.
    std::vector<const sema::TypeSymbol*> supersKeys;
    supersKeys.reserve(supersOf.size());
    for (auto& [k, v] : supersOf) supersKeys.push_back(k);
    std::sort(supersKeys.begin(), supersKeys.end(),
              [](const sema::TypeSymbol* a, const sema::TypeSymbol* b) {
                  return a->name < b->name;
              });
    for (const sema::TypeSymbol* ts : supersKeys) {
        auto& supers = supersOf[ts];
        std::vector<llvm::Constant*> elems;
        for (const sema::TypeSymbol* s : supers) {
            auto it = descArray_.find(s);
            // fix #2981 (§12.7 "Type tests: `is`, `is not`, `as`" / §12 /
            // §2.8.3 rule 4, v0.240): A NULL MAY NEVER APPEAR MID-ARRAY. `emitIsA`
            // walks this array from index 0 and TERMINATES on the first null
            // (LlvmBackend_Layout.cpp) — null is the array's terminator, not a
            // "no descriptor" placeholder — so a missing super used to cut the
            // chain and silently discard every entry after it.
            //
            // Reachable, and measured rather than reasoned about: a LOCAL class
            // deriving from an IMPORTED GENERIC instantiation
            // (`class D120: GBase120<int>`) is exactly the shape whose super has
            // no descArray_ entry — a generic CLASS exports no shared descriptor
            // (§2.5, the exporter gate below) and the importer declares none
            // (#2379 admits only a generic INTERFACE). The emitted chain was
            //
            //     [td$D120, null, td$GBase120_int, null]
            //
            // with `td$GBase120_int` correctly minted by the extraInstOf loop
            // below and sitting at an index nothing could reach, so on a real
            // two-module build `o is GBase120<int>` answered
            //
            //     self=1  gbase=0  wrong=0        (gbase=1 is correct)
            //
            // — a §12.7 silent false on a legal program, with no crash and no
            // diagnostic at any severity.
            //
            // The fallback is the SELF descriptor, which is what the extraInstOf
            // loop 20 lines below already does for its own mint failure and for
            // this same stated reason. It is the one constant that provably
            // cannot create a FALSE match: `td$<ts>` is already element 0, so
            // repeating it re-asserts a match the walk makes anyway. Anything
            // else — the base's shared descriptor, say — would have to be
            // *correct*, and the whole premise here is that we do not have it.
            elems.push_back(it != descArray_.end()
                                ? llvm::cast<llvm::Constant>(it->second)
                                : llvm::cast<llvm::Constant>(descArray_[ts]));
        }
        // #596: append builtin exception ancestor descriptors (btd$Exception, …)
        // for any user class that inherits a built-in exception type.
        for (const std::string& bn : builtinChainOf[ts]) {
            auto bit = builtinDesc_.find(bn);
            elems.push_back(bit != builtinDesc_.end()
                                ? llvm::cast<llvm::Constant>(bit->second)
                                : llvm::ConstantPointerNull::get(ptrTy()));
        }
        // fix #8256 (stdlib §1 *Extensibility*, §7.1 / §7.4, spec §12.7,
        // v0.355): append the COMPILER-KNOWN I/O CLASS ancestor descriptors
        // (btd$TextWriter / btd$TextReader / btd$Stream) for a user class that
        // derives from one of those heads. §12.7: "`is T` tests whether a value
        // is an instance of `T`" — a `class W: TextWriter` IS an instance of
        // `TextWriter`, so `o is TextWriter` over an `Object` carrier holding
        // a `W` must answer TRUE. Before this the head had no descriptor at
        // all, so the test reached the #8000 bail, was DROPPED, and the
        // statement that held it emitted nothing.
        //
        // The fallback is the SELF descriptor, NOT a null: a null in the middle
        // of the array would TERMINATE emitIsA's walk and discard every entry
        // after it (the #2981 rule). The self descriptor is the one constant
        // that cannot create a false match (it is already element 0).
        for (const std::string& bn : builtinIoChainOf[ts]) {
            auto bit = builtinDesc_.find(bn);
            elems.push_back(bit != builtinDesc_.end()
                                ? llvm::cast<llvm::Constant>(bit->second)
                                : llvm::cast<llvm::Constant>(descArray_[ts]));
        }
        // #1939 (§12.7/§12.9/§31.2.1): append the PER-INSTANTIATION descriptors
        // of the concrete constructed generic ancestors, so a SubExc value
        // matches the precise `MyExc<string>` catch/`is` target (§12.7 — it IS
        // an instance) while still not matching a sibling `MyExc<int>` (§12.9
        // invariance: distinct per-instantiation globals). The shared base
        // element stays in the chain (indices and existing matches unchanged).
        // A mint failure falls back to the shared base descriptor (a harmless
        // duplicate) — never a null, which would truncate emitIsA's walk.
        for (const auto& [bsym, bargs] : extraInstOf[ts]) {
            llvm::GlobalVariable* pid = instanceDescriptorFor(bsym, bargs);
            llvm::Constant* el = pid ? llvm::cast<llvm::Constant>(pid) : nullptr;
            if (!el) {
                auto bit = descArray_.find(bsym);
                el = bit != descArray_.end()
                         ? llvm::cast<llvm::Constant>(bit->second)
                         : llvm::cast<llvm::Constant>(descArray_[ts]);
            }
            elems.push_back(el);
        }
        elems.push_back(llvm::ConstantPointerNull::get(ptrTy()));
        // fix #3302 (§31.4, v0.357): the type's OWN QUALIFIED NAME, one past
        // the null terminator — the layout the box instantiation descriptor
        // already uses (`btd$builtin$<name>` = {self, null, name}). §31.4's
        // `ToString()` rendering must contain "the receiver's qualified type
        // name" and §33.3's report must print the exception's type without
        // being "defined as a call to `ToString()`", so the name lives in the
        // descriptor every object reaches through its own vtable (vtable[0]).
        // The `is`/`as` walks stop at the null, so it is invisible to them.
        elems.push_back(llvm::cast<llvm::Constant>(
            lowerStringLiteral(
                std::string("\"") + spec85QualifiedTypeName(ts) + "\"", false)));
        // §31.4 (#8414 / #3302): the synthesized `IFailure` is bound to
        // `btd$IFailure`, which setupBuiltinExceptions already filled with the
        // [self, null, name] every module emits. Refilling it here would
        // render the name through `spec85QualifiedTypeName` (which knows no
        // module for an interface head), giving a LinkOnceODR global two
        // different contents across modules.
        {
            auto bit = builtinDesc_.find("IFailure");
            if (bit != builtinDesc_.end() && descArray_[ts] == bit->second &&
                bit->second->hasInitializer())
                continue;
        }
        auto* arrTy = llvm::cast<llvm::ArrayType>(
            descArray_[ts]->getValueType());
        descArray_[ts]->setInitializer(
            llvm::ConstantArray::get(arrTy, elems));
    }
    // Pass D: build per-interface itables (itab$C$I), itmaps (itmap$C), and
    // each class's vtable global. New layout (CG35-itable, §13):
    //   [0]=td$C, [1]=itmap$C, [2]=Dispose, [3..]=virtual methods.
    // The dense shared slot region (ifaceMethodSlot_/ifaceSlotCount_) is gone.
    for (const auto& sym : ctx_.symbols()) {
        auto* ts = dynamic_cast<const sema::TypeSymbol*>(sym.get());
        if (!ts || ts->kind != ast::TypeDeclKind::Class) continue;

        // fix #10244 (spec §11.2 / §14.2 rule 1, stdlib §2.14,
        // v0.361): the §11.2 agent-surface conformance check AT THE
        // IMPLEMENTING CLASS.  A class that lists `ISerializer` /
        // `IDeserializer` must carry the WHOLE §2.14 surface (§11.2: "A
        // mismatch in any position is a compile error at the implementing
        // class"), and §14.2 rule 1 admits the members as "direct (the class
        // declares the matching members), inherited (a base class declares
        // them)" — so an IMPORTED base class counts too.
        //
        // The check is made HERE, where the §2.14 surface is stated, because
        // the built-in agent interfaces carry no `TypeDecl` and sema's §14.2
        // walk over an interface's own members never sees them.
        //
        // Only a class that LISTS the interface (or inherits it through a
        // base class — §14.2 rule 1) is checked: a class that lists neither
        // is not an implementation of it and §11.2 says nothing about it.
        if (sema::inheritsBuiltinInterface(ts, "ISerializer"))
            checkAgentSurfaceConformance(ts, /*serializer=*/true);
        if (sema::inheritsBuiltinInterface(ts, "IDeserializer"))
            checkAgentSurfaceConformance(ts, /*serializer=*/false);

        // Collect the interfaces that C (transitively) implements. For each
        // interface I, build itab$C$I: an array of fn-ptrs in I's non-static
        // method declaration order. Then assemble itmap$C.
        std::vector<const sema::TypeSymbol*> supers;
        collectTypeAndBases(ts, supers);

        std::vector<llvm::Constant*> itmapElems;  // [td$I, itab$C$I, ..., null]
        for (const sema::TypeSymbol* iface : supers) {
            if (iface->kind != ast::TypeDeclKind::Interface) continue;

            // Collect iface's non-static methods in declaration order.
            std::vector<sema::MethodSymbol*> ifaceMethods;
            for (sema::Symbol* m : iface->members) {
                auto* ms = dynamic_cast<sema::MethodSymbol*>(m);
                if (ms && !symbol_queries::isStaticMethod(ms)) ifaceMethods.push_back(ms);
            }
            // §24 (#477 B7): collect iface's sync events in declaration order
            // (after the methods, matching ifaceEventIndex_'s numbering).
            // fix #2421 (§24/§2.8.2): eventIsAsync, not the bare decl-
            // dependent `ed->isAsync` — when `iface` is an IMPORTED interface
            // (a local class implementing an imported interface, the #2421
            // repro shape) its events are decl-null and were silently dropped
            // here, so the itab$C$I array was built SHORTER than
            // ifaceEventIndex_'s numbering expects (the index points past the
            // array). The build loop and the index must classify identically.
            std::vector<sema::EventSymbol*> ifaceEvents;
            for (sema::Symbol* m : iface->members) {
                auto* es = dynamic_cast<sema::EventSymbol*>(m);
                if (!es) continue;
                // fix #4202 (spec §15.4.1, v0.334): static interface members
                // may be methods or operators but not events or properties
                // (§11.8); static events are rejected by the parser, so only
                // async filtering is needed here. The empty-interface skip
                // below handles ICollectionLiteralTarget / IOwningCollectionLiteralTarget.
                if (!eventIsAsync(es))
                    ifaceEvents.push_back(es);
            }
            // #481 / §13 / §23: collect iface's properties in declaration order
            // (after the events, matching ifacePropertyGetIndex_'s numbering).
            // #730 / §23.4: include indexers — same member order as Pass 0.
            std::vector<sema::PropertySymbol*> ifaceProps;
            for (sema::Symbol* m : iface->members) {
                auto* ps = dynamic_cast<sema::PropertySymbol*>(m);
                if (ps) ifaceProps.push_back(ps);
            }
            // Skip static interfaces — interfaces that declare only static members
            // (e.g. ICollectionLiteralTarget<TSelf,T>, IOwningCollectionLiteralTarget
            // <TSelf,T>, spec §15.4.1, v0.334). Such interfaces contribute no itable
            // slots; including them in class-layout corrupts GEP offsets (#4202).
            // ifaceMethods/Events/Props contain only non-static members at this point.
            if (ifaceMethods.empty() && ifaceEvents.empty() &&
                ifaceProps.empty())
                continue;

            // Build itab$C$I: array of function pointers (C's impl of each
            // method of I, in I's declaration order). Missing impls → null.
            std::vector<llvm::Constant*> itabElems;
            for (sema::MethodSymbol* im : ifaceMethods) {
                llvm::Constant* fp = llvm::ConstantPointerNull::get(ptrTy());
                if (sema::MethodSymbol* impl = witnesses_->findInterfaceImpl(ts, im)) {
                    auto mit = methodFns_.find(impl);
                    if (mit != methodFns_.end()) {
                        // fix #1139 / §11.2: if the impl widens a parameter
                        // to T? where the interface declares T, their LLVM
                        // ABIs differ ({i8,T} vs T).  Install an adapter thunk
                        // that wraps each widened arg before forwarding.
                        if (llvm::Function* thunk =
                                ensureNullableWideningThunk(im, impl))
                            fp = llvm::cast<llvm::Constant>(thunk);
                        else
                            fp = llvm::cast<llvm::Constant>(mit->second);
                    }
                }
                itabElems.push_back(fp);
            }
            // §24 (#477 B7): append a per-class accessor for each interface
            // event. The accessor returns the implementing object's backing
            // EventSource<T> (the class's own event field). Interface-typed
            // event access dispatches here to reach the real source.
            for (sema::EventSymbol* ie : ifaceEvents) {
                llvm::Constant* fp = llvm::ConstantPointerNull::get(ptrTy());
                if (const sema::EventSymbol* impl =
                        classEventByName(ts, ie->name))
                    if (llvm::Function* acc = emitEventAccessor(ts, impl))
                        fp = llvm::cast<llvm::Constant>(acc);
                itabElems.push_back(fp);
            }
            // #481 / §13 / §23: append a per-class accessor function for each
            // interface property (getter, then setter if the interface property
            // declares one) — the same accessor shape installed in the class's
            // vtable. Interface-typed property access dispatches here to reach
            // the implementing class's get/set body.
            for (sema::PropertySymbol* ip : ifaceProps) {
                // #730 / §23.4: an interface INDEXER's slot holds the class's
                // concrete indexer accessor (`T get(ptr this, idx...)` /
                // `void set(ptr this, idx..., value)`), matched by index-param
                // type rather than name (all indexers are anonymous ".this").
                if (ip->isIndexer) {
                    // fix #2449 (§11.2/§23.4, v0.235): iimpl may now be a
                    // LOCAL or an IMPORTED (inherited-from-imported-base)
                    // candidate — indexerItableAccessor resolves the right
                    // function either way (own-body vs. cross-module ABI
                    // stub); see its own comment.
                    const sema::PropertySymbol* iimpl =
                        classIndexerImplementing(ts, ip);
                    llvm::Constant* getFp =
                        llvm::ConstantPointerNull::get(ptrTy());
                    if (llvm::Function* acc =
                            indexerItableAccessor(ts, iimpl, /*isSet=*/false))
                        getFp = llvm::cast<llvm::Constant>(acc);
                    itabElems.push_back(getFp);
                    if (propertyHasSetter(ip)) {
                        llvm::Constant* setFp =
                            llvm::ConstantPointerNull::get(ptrTy());
                        if (llvm::Function* acc = indexerItableAccessor(
                                ts, iimpl, /*isSet=*/true))
                            setFp = llvm::cast<llvm::Constant>(acc);
                        itabElems.push_back(setFp);
                    }
                    continue;
                }
                sema::PropertySymbol* impl =
                    classPropertyByName(ts, ip->name, SlotAccessor::Getter);
                llvm::Constant* getFp =
                    llvm::ConstantPointerNull::get(ptrTy());
                if (impl)
                    if (llvm::Function* acc =
                            ensurePropertyAccessorFn(ts, impl, /*isSet=*/false)) {
                        // fix #4952: normalize a dynamically-dispatched
                        // non-nullable `string` getter to +1 (see the
                        // function's declaration comment).
                        acc = ensureVirtualStringGetterOwnershipThunk(impl, acc,
                                           /*allowNullableResult=*/true);  // fix #5320
                        getFp = llvm::cast<llvm::Constant>(acc);
                    }
                itabElems.push_back(getFp);
                if (propertyHasSetter(ip)) {
                    llvm::Constant* setFp =
                        llvm::ConstantPointerNull::get(ptrTy());
                    // An override may leave out a setter it cannot see, and the
                    // base class's setter then fills the slot (§12.1, v0.376).
                    if (sema::PropertySymbol* setImpl =
                            classPropertyByName(ts, ip->name,
                                                SlotAccessor::Setter))
                        if (llvm::Function* acc = ensurePropertyAccessorFn(
                                ts, setImpl, /*isSet=*/true))
                            setFp = llvm::cast<llvm::Constant>(acc);
                    itabElems.push_back(setFp);
                }
            }
            // fix #2506 (§23.3/§28.9, v0.236): append the trailing owner-kind
            // flag — NON-NULL here because a CLASS implementor's auto-property
            // setter body always RETAINS its incoming value
            // (ensurePropertyAccessorFn's class-gated retain/release, §23.3),
            // so lowerVirtualPropertySet's itable branch MUST release a direct
            // +1 producer to balance that retain. The flag is at
            // ifaceItabSlotCount_[iface] (== itabElems.size() before this
            // append); see ifaceItabSlotCount_'s header comment for the full
            // cross-module-soundness rationale. Only compared to null at the
            // read site (never dereferenced), so the non-null sentinel value is
            // arbitrary.
            itabElems.push_back(llvm::ConstantExpr::getIntToPtr(
                llvm::ConstantInt::get(llvm::Type::getInt64Ty(llvm_), 1),
                ptrTy()));
            auto* itabArrTy = llvm::ArrayType::get(ptrTy(), itabElems.size());
            // fix #3543 (§2.8.3 rule 3, v0.286): mint-qualify the itab name
            // with `mangledTypeName` for BOTH the class and the interface (was
            // `std::string(ts->name) + "$" + std::string(iface->name)` — the
            // SIMPLE names only). Two enclosing types with the same simple
            // name (e.g. `Outer1.Ord` and `Outer2.Ord`) each implementing the
            // same simple-named interface (e.g. user-declared `IFoo`) would
            // otherwise emit identical `itab$Ord$IFoo` and collide.
            auto* itabGV = new llvm::GlobalVariable(
                *module_, itabArrTy, /*isConstant=*/true,
                llvm::GlobalValue::InternalLinkage,
                llvm::ConstantArray::get(itabArrTy, itabElems),
                "itab$" + type_identity::mangledTypeName(ts) + "$" +
                    type_identity::mangledTypeName(iface));
            itables_[{ts, iface}] = itabGV;

            // fix #5115 (§11.1 / §11.2, v0.313): a class listing a generic
            // interface at TWO OR MORE concrete instantiations
            // (`IEquatable<Point>, IEquatable<int>`) satisfies each obligation
            // with a possibly different overload, but the single itab$C$I
            // above can hold only one. Emit one itab per instantiation, keyed
            // in the itmap by that instantiation's ITAB KEY
            // (ifaceInstItabKey, LinkOnceODR so importer and exporter agree),
            // placed BEFORE the shared td$I entry. A dispatch site whose
            // receiver is statically `I<args>` looks up the instantiation key
            // first and falls back to td$I (bz_itable_lookup_inst), so every
            // single-instantiation class is unaffected. Only the method slots
            // differ; the event/property slots and the trailing owner-kind
            // flag are copied unchanged.
            //
            // fix #10561 (§11.1 / §11.2, v0.361): the key is a DEDICATED
            // global, NOT the instantiation's runtime type descriptor: the
            // descriptor is unavailable for a function-typed argument (the
            // runtime erases it for type identity — §12.7 — and the
            // descriptor key collapses every function-typed argument onto
            // one), so a class listing `IA<int>, IA<(string) -> int>` emitted
            // ONE itab and a call through `IA<(string) -> int>` ran the FIRST
            // instantiation's witness (issue #10561: a garbage value / SEGV).
            // The instantiations are therefore read with the ITAB-level
            // predicate too — a function-typed argument names an
            // instantiation of its own.
            if (!iface->genericParams.empty() && !ifaceMethods.empty()) {
                std::vector<std::pair<llvm::GlobalVariable*,
                                      std::vector<const sema::TypeRef*>>>
                    insts;
                std::unordered_set<llvm::GlobalVariable*> seenInst;
                for (auto& [bsym, bargs] : types_->concreteGenericBases(
                         ts, nullptr, /*itabRelaxed=*/true)) {
                    if (bsym != iface) continue;
                    llvm::GlobalVariable* instKey =
                        ifaceInstItabKey(iface, bargs);
                    if (!instKey) continue;
                    if (seenInst.insert(instKey).second)
                        insts.emplace_back(instKey, bargs);
                }
                if (insts.size() >= 2) {
                    unsigned instIdx = 0;
                    for (auto& [instKey, bargs] : insts) {
                        std::vector<llvm::Constant*> instElems = itabElems;
                        for (std::size_t mi = 0; mi < ifaceMethods.size(); ++mi) {
                            sema::MethodSymbol* im = ifaceMethods[mi];
                            sema::MethodSymbol* impl =
                                witnesses_->findInterfaceImplAt(ts, im, bargs);
                            if (!impl) continue;  // keep the shared pick
                            auto mit = methodFns_.find(impl);
                            if (mit == methodFns_.end()) continue;
                            // fix #10613 (§11.1 / §11.2, v0.361): this slot
                            // is the witness of THIS instantiation, so the
                            // erased `T` resolves through THIS
                            // instantiation's arguments (`bargs`) — the
                            // nullable carrier for `int?`, a pointer for
                            // `string?`. Without them the §11.2 widening
                            // check below mistook the erased `T` for a
                            // widening and emitted a thunk that returned
                            // the implementation's `{i8, i32}` carrier
                            // from an `i32` function — malformed IR
                            // ("Function return type does not match operand
                            // type of return inst!").
                            if (llvm::Function* thunk =
                                    ensureNullableWideningThunk(im, impl,
                                                                  &bargs))
                                instElems[mi] = llvm::cast<llvm::Constant>(thunk);
                            else
                                instElems[mi] =
                                    llvm::cast<llvm::Constant>(mit->second);
                        }
                        auto* instGV = new llvm::GlobalVariable(
                            *module_, itabArrTy, /*isConstant=*/true,
                            llvm::GlobalValue::InternalLinkage,
                            llvm::ConstantArray::get(itabArrTy, instElems),
                            "itab$" + type_identity::mangledTypeName(ts) + "$" +
                                type_identity::mangledTypeName(iface) + "$inst" +
                                std::to_string(instIdx++));
                        itmapElems.push_back(instKey);
                        itmapElems.push_back(
                            llvm::ConstantExpr::getPointerCast(instGV, ptrTy()));
                    }
                }
            }

            // Append td$I and itab$C$I to the itmap pair list.
            auto dit2 = descArray_.find(iface);
            if (dit2 != descArray_.end()) {
                itmapElems.push_back(
                    llvm::cast<llvm::Constant>(dit2->second));
                itmapElems.push_back(
                    llvm::ConstantExpr::getPointerCast(itabGV, ptrTy()));
            }
        }
        // fix #3483 / #7417 (§28.12, v0.350; the #3493 ruling, option 2): the
        // built-in `IAsyncDisposable` dispatch entry. §28.12: "`await using`
        // selects the logical-disposal path by the class of the object the
        // binding holds ... never by the binding's static type", through a
        // base class that does not implement it and "through any interface".
        // A slot whose static type cannot name that class (a call right-hand
        // side at an interface or base-class head) must ask the OBJECT, and
        // `IAsyncDisposable` has no TypeSymbol and so no itable of its own:
        // this pair is that itable, keyed by `asyncDisposableItabKey()`.
        //
        // POPULATION is the static arm's own predicate, asked of the run-time
        // class: `asyncDisposableDisposeAsyncOf(ts)` (a body to await —
        // registerUsingDisposal's resolution) and `disposerReclaimFns_[ts]`
        // (populated by that same lookup, non-generic classes only). Both
        // entries are keyed on the SAME class, so the awaited `DisposeAsync`
        // and the §28.12 step 2 reclamation that follows it cannot answer
        // "which class is this" differently. A generic class gets no entry
        // (its reclamation is per-instantiation) and so keeps the synchronous
        // fallback it has today.
        //
        // narrow #3483 / §14.2 rule 1 (v0.350): the member is
        // `asyncDisposableDisposeAsyncOf(ts)` — the interface's `DisposeAsync`
        // on a class that NOMINALLY implements `IAsyncDisposable` — never a
        // name match. The name-only lookup put `DisposeAsync(): int` and
        // `DisposeAsync(x: int): int` of a class that does not implement the
        // interface into this entry (the `int` was then awaited as a task:
        // SEGV), and a conforming class's wrong-arity overload declared before
        // the real member. A class outside §14.2's closure gets no entry and
        // so takes §28.12's synchronous disposal, whatever it spells
        // `DisposeAsync`.
        if (ts->genericParams.empty()) {
            auto rit = disposerReclaimFns_.find(ts);
            sema::MethodSymbol* dams = asyncDisposableDisposeAsyncOf(ts);
            auto fit = dams ? methodFns_.find(dams) : methodFns_.end();
            if (rit != disposerReclaimFns_.end() && fit != methodFns_.end()) {
                std::vector<llvm::Constant*> adElems(2);
                adElems[kAsyncDisposableItabDisposeAsync] =
                    llvm::cast<llvm::Constant>(fit->second);
                adElems[kAsyncDisposableItabReclaim] =
                    llvm::cast<llvm::Constant>(rit->second);
                auto* adTy = llvm::ArrayType::get(ptrTy(), adElems.size());
                auto* adGV = new llvm::GlobalVariable(
                    *module_, adTy, /*isConstant=*/true,
                    llvm::GlobalValue::InternalLinkage,
                    llvm::ConstantArray::get(adTy, adElems),
                    "itab$" + type_identity::mangledTypeName(ts) + "$bz$IAsyncDisposable");
                itmapElems.push_back(asyncDisposableItabKey());
                itmapElems.push_back(
                    llvm::ConstantExpr::getPointerCast(adGV, ptrTy()));
            }
        }
        // fix #10244 (spec §11.1 / §11.2, stdlib §2.14, v0.361): the
        // §2.14 AGENT interfaces' per-class itables.
        //
        // §11.2: "A class implements an interface implicitly: by declaring
        // matching public members" — and stdlib §2.15 names the agent
        // interfaces the extension point ("custom `ISerializer` /
        // `IDeserializer` formats, hand-driven §2.14 conformances").  A class
        // that implements one of them therefore carries that interface's
        // PER-CLASS ITABLE in its own itmap, under the agent's own key (the
        // `IAsyncDisposable` dispatch entry's shape).  A member call on a
        // receiver statically typed as the agent interface asks the OBJECT for
        // that itable: present ⇒ the class's own §2.14 member runs; absent ⇒
        // the receiver is a built-in format handle and the built-in binder
        // keeps the call.
        //
        // The built-in format handles carry the shared EMPTY itmap
        // (`bz_builtin_itmap`), so the lookup finds nothing there and their
        // own behaviour is untouched.
        for (int agent = 0; agent < 2; ++agent) {
            const bool serializer = (agent == 0);
            const char* iname = serializer ? "ISerializer" : "IDeserializer";
            if (!sema::inheritsBuiltinInterface(ts, iname)) continue;
            llvm::GlobalVariable* agentItab =
                buildAgentSurfaceItab(ts, serializer);
            if (!agentItab) continue;
            itmapElems.push_back(agentItabKey(serializer));
            itmapElems.push_back(
                llvm::ConstantExpr::getPointerCast(agentItab, ptrTy()));
        }
        // §11.2, stdlib §2.10 / §6.5: the built-in interfaces it lists whose
        // member it answers itself (BuiltinFaceDispatch.hpp).
        builtin_face::appendItables(
            *module_, ctx_, ts, /*args=*/{}, /*suffix=*/"",
            [&](sema::MethodSymbol* m) -> llvm::Constant* {
                auto fit = methodFns_.find(m);
                return fit == methodFns_.end() ? nullptr : fit->second;
            },
            itmapElems);
        // Null terminator.
        itmapElems.push_back(llvm::ConstantPointerNull::get(ptrTy()));
        auto* itmapArrTy = llvm::ArrayType::get(ptrTy(), itmapElems.size());
        // fix #3543 (§2.8.3 rule 3, v0.286): mint-qualify the itmap name
        // with `mangledTypeName(ts)` (was `std::string(ts->name)`) — see the
        // itab$ sibling comment above for the full rationale. The itmap is
        // also InternalLinkage today (#3536-style benign-by-accident) but
        // its $N-name + LLVM auto-unique is a debugging hazard the
        // qualification closes (#2928's reason).
        auto* itmapGV = new llvm::GlobalVariable(
            *module_, itmapArrTy, /*isConstant=*/true,
            llvm::GlobalValue::InternalLinkage,
            llvm::ConstantArray::get(itmapArrTy, itmapElems),
            "itmap$" + type_identity::mangledTypeName(ts));
        itmaps_[ts] = itmapGV;

        // Build vtable (CG35-itable + §8.6/§8.5 #417 + §9.6 #946): [0]=td$C,
        // [1]=itmap$C, [2]=Dispose, [3]=ToString, [4]=Equals, [5]=GetHashCode,
        // [6..]=virtuals.
        const auto& slots = vtableMethods_[ts];
        std::vector<llvm::Constant*> elems(kVirtualMethodsBase + slots.size(),
                                           llvm::ConstantPointerNull::get(
                                               ptrTy()));
        elems[0] = descArray_[ts];
        elems[1] = llvm::ConstantExpr::getPointerCast(itmapGV, ptrTy());
        auto dit = disposerFns_.find(ts);
        if (dit != disposerFns_.end())
            elems[2] = llvm::cast<llvm::Constant>(dit->second);
        // §8.5 / §8.6 (#417): uniform ToString at the fixed slot 3 — the user
        // override (via the class chain) or the type-name default.
        elems[kToStringSlot] = classToStringThunk(ts);
        // §9.6 (#946/#947/#948): uniform Equals(Object?) at fixed slot 4 and
        // GetHashCode at fixed slot 5 — the user override (via the class chain)
        // or the §8.3 reference-identity / identity-hash default. This makes an
        // override reachable through an Object-typed receiver.
        elems[kEqualsSlot] = classEqualsThunk(ts);
        elems[kGetHashCodeSlot] = classHashCodeThunk(ts);
        // Virtual members at [6..] (kVirtualMethodsBase + i). A method slot holds
        // the most-derived method (already resolved in slots[]); a property
        // accessor slot (#481) holds the most-derived accessor FUNCTION for that
        // property, found by name on `ts`'s chain (so a derived override fills a
        // base-introduced slot, and an abstract base's slot is filled by the
        // concrete override).
        for (std::size_t i = 0; i < slots.size(); ++i) {
            const VSlot& vs = slots[i];
            if (vs.method) {
                auto mit = methodFns_.find(vs.method);
                if (mit != methodFns_.end()) {
                    llvm::Constant* fp = llvm::cast<llvm::Constant>(mit->second);
                    // #1592 / §12.1: if ANY contributor anywhere in this
                    // slot's whole virtual hierarchy widened a value-typed
                    // parameter, the slot's ABI must be uniformly the WIDE
                    // (boxed) form so a narrow-static-typed caller and a
                    // wide-static-typed caller (emitMethodCall's uniform-ABI
                    // dispatch, LlvmBackend_Calls2.cpp) agree on one calling
                    // convention. Install an unboxing adapter thunk when
                    // `ts`'s own contribution (`vs.method`) is still narrow;
                    // returns nullptr (direct fn ptr, unchanged) when there is
                    // no widening anywhere, or `vs.method` already is the
                    // wide-ABI contributor.
                    const sema::MethodSymbol* rootMs =
                        introducingVirtualMethod(vs.method);
                    const std::vector<bool>& widened =
                        widenedParamPositions(rootMs);
                    if (llvm::Function* thunk =
                            ensureVtableWideningThunk(rootMs, vs.method, widened))
                        fp = llvm::cast<llvm::Constant>(thunk);
                    elems[kVirtualMethodsBase + i] = fp;
                }
            } else if (vs.prop) {
                // #481 / §12.5: resolve the most-derived accessor on `ts`'s
                // chain. classPropertyByName returns the override if present,
                // else the base declaration (abstract → no body → null fn).
                // #1080: classPropertyByName skips indexers, so an indexer slot
                // resolves its implementation via classIndexerMatching (by index
                // signature, so an overloaded indexer fills its own slot).
                // Each accessor is resolved by itself: an override leaves out one
                // it cannot see, and the base class's own code continues to
                // reach the base accessor (§12.1, v0.376).
                sema::PropertySymbol* impl =
                    vs.prop->isIndexer
                        ? classIndexerMatching(ts, vs.prop,
                                               slotAccessor(vs.isSet))
                        : classPropertyByName(ts, vs.prop->name,
                                              slotAccessor(vs.isSet));
                if (impl) {
                    // #1080: an indexer slot carries the INDEXER accessor (its
                    // signature has the index params), not the plain
                    // `T get(ptr this)` property accessor.
                    llvm::Function* fn =
                        vs.prop->isIndexer
                            ? (vs.isSet ? ensureIndexerSetterFn(ts, impl)
                                        : ensureIndexerGetterFn(ts, impl))
                            : ensurePropertyAccessorFn(ts, impl, vs.isSet);
                    // fix #4952: same normalization as the itable getter fill
                    // above, for a virtual (non-interface) class property's
                    // vtable slot. Getter-only (indexers are excluded by
                    // ensureVirtualStringGetterOwnershipThunk's own
                    // `impl->isIndexer` guard; passing a setter slot's `fn`
                    // here would be a no-op vs. actively wrong for a future
                    // wired setter shape, so gate on `!vs.isSet` explicitly).
                    if (fn && !vs.prop->isIndexer && !vs.isSet)
                        fn = ensureVirtualStringGetterOwnershipThunk(impl, fn,
                                           /*allowNullableResult=*/true);  // fix #5320
                    if (fn)
                        elems[kVirtualMethodsBase + i] =
                            llvm::cast<llvm::Constant>(fn);
                }
            }
        }
        auto* arrTy = llvm::ArrayType::get(ptrTy(), elems.size());
        auto* init = llvm::ConstantArray::get(arrTy, elems);
        // §2.5 / §2.6 / §12 (issue #328 item 2): a PUBLIC class's vtable is part
        // of its cross-module instance surface. An importer constructing the type
        // (or dispatching a virtual method on an instance of it) must install
        // this exact vtable, so it carries EXTERNAL linkage under the same
        // deterministic mangling (`vt$<Type>`) the imported method/ctor externs
        // already use. A non-public type (or a generic template, whose vtable is
        // per-instantiation and not part of the importable surface) keeps the old
        // INTERNAL linkage, so single-module codegen and private types are
        // unchanged — and only the genuinely-exported types widen the link
        // surface, bounding the duplicate-symbol risk to the same name-collision
        // case the existing method/ctor mangling already has.
        bool exported = ts->visibility == ast::Visibility::Public &&
                        ts->genericParams.empty();
        vtables_[ts] = new llvm::GlobalVariable(
            *module_, arrTy, /*isConstant=*/true,
            exported ? llvm::GlobalValue::ExternalLinkage
                     : llvm::GlobalValue::InternalLinkage,
            init, "vt$" + type_identity::mangledTypeName(ts));
        allVtables_.push_back(vtables_[ts]);  // §8.6 #417: string discriminator
    }
    // fix #3358 (§2.8.3 rule 4, §8.6, v0.240): the SPAN analogue of the
    // #2797 "module-owns-its-emit" rule, on the EXPORTER side. The consumer-
    // side block above (gated on `importedSymbols`) declares only the heads
    // whose span-like TypeSymbol appears in the imported-symbols list, and
    // a consumer that imports a dependency whose public surface has no
    // `Span`/`ReadOnlySpan`/`ArraySpan`/`ReadOnlyArraySpan` TypeSymbol (only
    // a method whose return type is `Object` reaching through `IReadOnlySpan`)
    // has no imported symbol to gate on — and the consumer's `bz$vtable$table`
    // then lacks the dependency's `bvt$spanbox$<dep>.<head>` address, so the
    // discriminator mis-fires ("not in table ⇒ string") for every Span value
    // the dependency boxes. The same defect that #2797 fixed for records/
    // enums (a class-typed value the dependency boxed is recognized by the
    // consumer's table) recurs for Span because the dependency emits ONLY the
    // heads its source types need (e.g. `bvt$spanbox$<Lib>.Span` for
    // `Span<int>` source, no ReadOnlySpan/ArraySpan/ReadOnlyArraySpan mints
    // — those would be dead code in the dependency's .o, but they're the
    // symbols a CONSUMER's over-eager declaration tries to resolve).
    //
    // The fix: unconditionally pre-mint all four heads at module-finalize
    // time (now, end of `declareVtables`). Each head gets a canonical
    // ExternalLinkage def under `<own-module>.<head>`; the body is the same
    // span-box vtable `ensureSpanBoxVtable` mints per-`(elemTy, head)`, with
    // `i32` as the sentinel element type (the vtable is keyed by name — not
    // elemTy — across the four heads, so a single elemTy per head is the
    // canonical choice). The dependency's `bz$vtable$table` then contains
    // all four head addresses regardless of which head its source types
    // actually use, so any consumer's per-imported-module declaration of all
    // four heads resolves at link time to the dependency's defs.
    //
    // Body correctness for unused heads: `o is Span` walks the descriptor
    // chain (`btd$spanbox`, shared LinkOnceODR — #2301's `ptd$<nm>`
    // precedent), so the discriminator's answer is correct even when the
    // vtable's own function pointers target `i32` payloads. Runtime vtable
    // functions (IndexOf / Contains / ToString / etc.) carry the `i32`
    // sentinel's signatures and would mis-handle a non-int box in a future
    // `bvt$spanbox$<own>.Span` emit — but that's a pre-existing per-`(elemTy,
    // head)` cache collision unrelated to the cross-module table fix this
    // commit addresses. The discriminator's "not in table ⇒ string" gate is
    // the load-bearing surface for the bug; the body correctness is a
    // separate (and separable) per-elemTy concern.
    //
    // Done here, at end of `declareVtables`.  ensureSpanBoxVtable's normal
    // path returns null when the IReadOnlySpan descriptor isn't in
    // `descArray_` (a module that doesn't touch the IReadOnlySpan symbol
    // has no descriptor registered), which would silently leave the four
    // heads undefined and the consumer-side declarations above unresolved
    // at link time.  The fallback below mints each head as a stub
    // ExternalLinkage def with the canonical `kBoxVTableSlots`-element
    // shape (slot [0] = `btd$spanbox`, slots [1..5] = null), no itmap or
    // itable — the discriminator's "not in table ⇒ string" gate only needs
    // the symbol's address, and the stub's null vtable slots are never
    // reached at runtime when the head is genuinely unused.
    for (const char* head : {"Span", "ReadOnlySpan",
                             "ArraySpan", "ReadOnlyArraySpan"}) {
        if (!ensureSpanBoxVtable(i32(), head)) {
            // IReadOnlySpan descriptor unavailable — emit a stub so the
            // consumer-side declarations above resolve at link time.
            // The stub body's slot [0] references the LinkOnceODR
            // `btd$spanbox` (created here if absent, otherwise reused);
            // slots [1..5] are null (the runtime's discriminator doesn't
            // call them, and the itmap slot [1] being null makes
            // interface dispatch bail — §8.6 + #970 — for this never-
            // used head).
            llvm::GlobalVariable* stubDesc =
                module_->getNamedGlobal("btd$spanbox");
            if (!stubDesc) {
                auto* descArrTy = llvm::ArrayType::get(ptrTy(), 2);
                stubDesc = new llvm::GlobalVariable(
                    *module_, descArrTy, /*isConstant=*/true,
                    llvm::GlobalValue::LinkOnceODRLinkage, nullptr,
                    "btd$spanbox");
                stubDesc->setInitializer(llvm::ConstantArray::get(
                    descArrTy, {stubDesc,
                                llvm::ConstantPointerNull::get(ptrTy())}));
            }
            std::string ownModName2;
            if (auto* mdecl = dynamic_cast<const ast::ModuleDecl*>(
                    ctx_.module()->decl)) {
                if (mdecl->name && !mdecl->name->parts.empty()) {
                    for (std::size_t i = 0; i < mdecl->name->parts.size();
                         ++i) {
                        if (i) ownModName2 += '.';
                        ownModName2 +=
                            std::string(mdecl->name->parts[i]);
                    }
                }
            }
            if (ownModName2.empty())
                ownModName2 = std::string(ctx_.module()->name);
            std::string stubVtName =
                "bvt$spanbox$" + ownModName2 + "." + head;
            if (!module_->getNamedGlobal(stubVtName)) {
                auto* stubArrTy = llvm::ArrayType::get(
                    ptrTy(), kBoxVTableSlots);
                std::vector<llvm::Constant*> stubElems(
                    kBoxVTableSlots,
                    llvm::ConstantPointerNull::get(ptrTy()));
                stubElems[0] = stubDesc;
                auto* stubGV = new llvm::GlobalVariable(
                    *module_, stubArrTy, /*isConstant=*/true,
                    llvm::GlobalValue::ExternalLinkage,
                    llvm::ConstantArray::get(stubArrTy, stubElems),
                    stubVtName);
                (void)stubGV;
            }
        }
    }
}


void Emitter::collectTypeAndBases(const sema::TypeSymbol* ts,
                         std::vector<const sema::TypeSymbol*>& out) const {
    std::vector<const sema::TypeSymbol*> frontier{ts};
    std::unordered_set<const sema::TypeSymbol*> seen{ts};
    std::size_t i = 0;
    while (i < frontier.size()) {
        const sema::TypeSymbol* t = frontier[i++];
        out.push_back(t);
        for (const sema::TypeSymbol* b : t->baseTypes) {
            if (b && seen.insert(b).second) frontier.push_back(b);
        }
    }
}


llvm::GlobalVariable* Emitter::vtableOf(const sema::TypeSymbol* t) {
    auto it = vtables_.find(t);
    return it == vtables_.end() ? nullptr : it->second;
}


// #1621: sema keeps an INDEPENDENT copy of this table —
// `bezel::common::builtinExceptionParentOf` (src/common/BuiltinRegistry.cpp)
// — consulted by `ExprTC::catchArmNcb`'s ancestor walk (§31.2.1,
// src/sema/ExprTypecheck.cpp) so a multi-type catch-arm binding of two
// SIBLING built-in exceptions (e.g. `OverflowException | ArgumentException`)
// resolves to their shared ancestor. Keep both in sync by hand when editing
// either (they aren't merged — see the cross-reference comment on
// `builtinExceptionParentOf` in BuiltinRegistry.hpp for why).
const std::vector<std::pair<const char*, const char*>>&
Emitter::builtinExceptionHierarchy() {
    static const std::vector<std::pair<const char*, const char*>> h = {
        {"Exception", ""},
        {"ArgumentException", "Exception"},
        {"ArgumentNullException", "ArgumentException"},
        // stdlib §2.5/§4.4 (v0.183, #1396): ArgumentOutOfRangeException — raised
        // by DateTime's component validation and by the negative-magnitude
        // constructor guards (capacity/size/length). Derives from
        // ArgumentException so a broad `catch var e: ArgumentException` still
        // covers it (stdlib doc, declared alongside DateTime in §2.5).
        {"ArgumentOutOfRangeException", "ArgumentException"},
        {"ArithmeticException", "Exception"},
        {"OverflowException", "ArithmeticException"},
        {"DivideByZeroException", "ArithmeticException"},
        {"InvalidOperationException", "Exception"},
        // §31.4 / issue #601: DisposedAccessException is under
        // InvalidOperationException per the spec hierarchy.
        {"DisposedAccessException", "InvalidOperationException"},
        {"NotImplementedException", "Exception"},
        {"NullReferenceException", "Exception"},
        {"IndexOutOfRangeException", "Exception"},
        // issue #388 / stdlib §4.8: Dictionary<K,V>'s indexer getter raises
        // KeyNotFoundException for an absent key. It is a stdlib type (in
        // System.Collections.Generic), but the codegen synthesizes it at the
        // indexer-read guard, so it joins the set of runtime-throwable
        // exceptions here (and so a `catch KeyNotFoundException` resolves).
        {"KeyNotFoundException", "Exception"},
        {"MatchFailureException", "Exception"},
        {"OperationCanceledException", "Exception"},
        {"TypeInitializationException", "Exception"},
        {"FormatException", "Exception"},
        {"StackOverflowException", "Exception"},
        // §30.15 (#600 phase c): ChannelClosedException — raised when Receive()
        // is called on a drained+closed Channel<T>.
        {"ChannelClosedException", "Exception"},
        // §6.9 / §30.15 v0.174 (#809): ChannelFullException — raised by the
        // synchronous Send on a FULL bounded channel (the never-blocks contract;
        // a producer that wants to wait uses SendAsync instead).
        {"ChannelFullException", "Exception"},
        // §30.14 (#600 phase c): DomainFaultedException — raised at the join
        // of a spawned domain that threw an exception. Message carries a copy
        // of the original exception's message text.
        {"DomainFaultedException", "Exception"},
        // §9.8 / issue #550: thrown by synthesised Serialize/Deserialize when
        // the binary stream is malformed (unknown fields, truncated data, etc.).
        {"SerializationException", "Exception"},
        // issue #976 / stdlib §6.1: System.Threading TimeoutException.
        {"TimeoutException", "Exception"},
        // issue #976 / stdlib §7.5: the System.IO exception family. All derive
        // from IOException, which derives from Exception. Registered so
        // `catch var ex: IOException` matches a thrown FileNotFoundException
        // (etc.) via the descriptor base-chain, and `throw new IOException(...)`
        // lowers like any other built-in exception.
        {"IOException", "Exception"},
        {"FileNotFoundException", "IOException"},
        {"DirectoryNotFoundException", "IOException"},
        {"EndOfStreamException", "IOException"},
        {"PathTooLongException", "IOException"},
        // §22.16 (v0.203, #2053): ContractViolationException — raised by the
        // always-on requires prologue (and the checked-contracts ensures/
        // invariant evaluation) when a clause evaluates false. Derives
        // directly from Exception per §22.16. Mirrored in
        // kBuiltinExceptionHierarchy (src/common/BuiltinRegistry.cpp); this
        // codegen-side copy drives the descriptor + vtable population that
        // `catch ContractViolationException` and the runtime throw go through.
        {"ContractViolationException", "Exception"},
    };
    return h;
}


// §31.4 / §33.3 (v0.315): is `name` one of the built-in EXCEPTION types — i.e.
// does it have the §31.4 exception-instance layout (message@8, CauseChain@24)?
//
// This is the gate for the two published built-in exception tables
// (builtinExcVtableTablePtr / builtinExcDescTablePtr), whose ENTIRE purpose is
// to tell the runtime which objects may be read at those offsets. It became
// necessary when #5340 put `Object` into `builtinVtable_`: that map is the set
// of built-in types that get a COMPILER-BUILT vtable, which after #5340 is
// strictly LARGER than the set of exceptions. Membership in the §31.4
// hierarchy is the fact those offsets actually depend on, so it is what the
// gate reads — a `name != "Object"` spelling would keep passing until the next
// non-exception builtin vtable arrived, and would be wrong for the same reason.
bool Emitter::isBuiltinExceptionName(const std::string& name) {
    for (const auto& [excName, par] : builtinExceptionHierarchy())
        if (name == excName) return true;
    return false;
}


void Emitter::setupBuiltinExceptions() {
    const auto& hier = builtinExceptionHierarchy();
    std::unordered_map<std::string, std::string> parent;
    for (const auto& [name, par] : hier) parent[name] = par;

    // Shared no-op Dispose (built-in exceptions own nothing).
    auto* dispTy = llvm::FunctionType::get(llvm::Type::getVoidTy(llvm_),
                                           {ptrTy()}, false);
    // #2301 (§8.6 / §2.8.3 rule 4 / §28.9): LinkOnceODR so the per-module
    // §8.6 box vtable's slot [2] (Dispose) is byte-identical in every
    // compilation unit. That, in turn, makes `pvt$<nm>` (the §8.6 box vtable)
    // itself LinkOnceODR-mergeable across --import edges — the link step merges
    // both modules' `pvt$Int` to ONE address, both modules' `bz$vtable$table`s
    // then list that single address, and `bz_obj_is_string` correctly
    // recognises a cross-module box (`is int` answers true instead of the
    // pre-fix false; see LlvmBackend_Setup.cpp's setupBoxDescriptors for the
    // matching `pvt$<nm>` LinkOnceODR change). The body is the trivial no-op
    // below, byte-identical across modules regardless of the source tree
    // state.
    builtinDisposeFn_ = llvm::Function::Create(
        dispTy, llvm::Function::LinkOnceODRLinkage, "bz$exDispose",
        module_.get());
    {
        // The SHARED no-op disposer for every VALUE-TYPE box (record / primitive
        // / span box, §8.6) — a box owns nothing its Dispose must free. Built-in
        // EXCEPTIONS used to share this no-op too, but #1033 (§31.1 / §28.9)
        // gave them their own disposer that releases the owned Message string
        // (see builtinExceptionDisposeFn_ below); boxes still use this no-op
        // because they carry no string at offset 8.
        //
        // §31.4/#811/#1389 note: the CauseChain snapshot a `(message, cause)`
        // exception holds is NOT freed by EITHER shared disposer — an exception
        // object has several disposal/reclaim paths (catch-arm dispose,
        // scope-end dispose, async fault propagation) that are not a single
        // idempotent site, so a Dispose that read/freed CauseChain@24 raced a
        // still-borrowed exception's CauseChain being read elsewhere (e.g. as a
        // `cause`'s `nested` chain when it is itself chained into a new
        // exception) — a use-after-free. CauseChain is instead reclaimed at the
        // codegen `emitDisposeAndReclaim` TERMINAL reclaim site
        // (LlvmBackend_Disposal.cpp, `bz_exc_reclaim_causechain`), which by
        // ownership discipline runs exactly once per object, strictly after
        // every live read — see that site's comment for the full reasoning.
        // (The Message/ParamName strings DO get the slot-null idempotency guard
        // below and are released once, here, in the shared disposer — safe
        // because a re-dispatch reads null; CauseChain needs the reclaim-site
        // exactly-once guarantee instead, not idempotency.)
        auto* bb = llvm::BasicBlock::Create(llvm_, "entry",
                                            builtinDisposeFn_);
        llvm::IRBuilder<> b(bb);
        b.CreateRetVoid();
    }

    // #1033 / §31.1 / §28.9: the built-in exception's OWN disposer. A built-in
    // exception OWNS its Message string (§31.4 `readonly property Message:
    // string`), and ArgumentException owns its ParamName. Per §28.9 a class
    // string field holds an INDEPENDENT +1 (retained/transferred at the store
    // site in the construction path, LlvmBackend_Exprs2.cpp), released exactly
    // once on disposal — mirroring the class string-field disposal loop
    // (LlvmBackend_Disposal.cpp). Before this, `new Exception($"...")` stored
    // the +1 interpolation result into the slot but nothing ever released it,
    // so every `throw new Exception(<fresh string>)` leaked the message (#1033).
    //
    // The release is null-safe and a no-op on a sentinel/literal
    // (bz_string_release), so a guard-thrown exception (calloc'd, null slots)
    // and a literal-message exception (sentinel) dispose cleanly. After
    // releasing, NULL the slot so a repeated dispatch (explicit .Dispose() +
    // scope-end, the §28.6 split, or the DomainFaulted wrap that disposes the
    // original then re-uses its retained message copy) finds null and skips —
    // the same #396 slot-null precedent the class string-field loop uses.
    builtinExceptionDisposeFn_ = llvm::Function::Create(
        dispTy, llvm::Function::InternalLinkage, "bz$exDisposeMsg",
        module_.get());
    {
        auto* bb = llvm::BasicBlock::Create(
            llvm_, "entry", builtinExceptionDisposeFn_);
        llvm::IRBuilder<> b(bb);
        auto* i8Ty = llvm::Type::getInt8Ty(llvm_);
        llvm::Value* excObj = builtinExceptionDisposeFn_->arg_begin();
        auto* relFn = runtime_.declare("bz_string_release",
                                       llvm::Type::getVoidTy(llvm_), {ptrTy()});
        // Release Message@kExcMsgOffset, then null the slot.
        llvm::Value* msgSlot = b.CreateGEP(
            i8Ty, excObj, b.getInt64(kExcMsgOffset), "ex.msg.slot");
        llvm::Value* msg = b.CreateLoad(ptrTy(), msgSlot, "ex.msg");
        b.CreateCall(relFn, {msg});
        b.CreateStore(llvm::ConstantPointerNull::get(ptrTy()), msgSlot);
        // Release ParamName@kExcParamOffset (ArgumentException; null for every
        // other built-in → no-op), then null the slot.
        llvm::Value* pnSlot = b.CreateGEP(
            i8Ty, excObj, b.getInt64(kExcParamOffset), "ex.param.slot");
        llvm::Value* pn = b.CreateLoad(ptrTy(), pnSlot, "ex.param");
        b.CreateCall(relFn, {pn});
        b.CreateStore(llvm::ConstantPointerNull::get(ptrTy()), pnSlot);
        // fix #10389 (§28.2 / §31.4, v0.361): SET the per-instance disposed
        // flag. §28.2: "idempotent disposal implies a per-instance disposed
        // flag", and the flag is what the member-entry guard reads (the
        // uniform built-in exception block grew one for it — kExcDisposedOffset,
        // byte 64; the same byte a user subclass's own flag occupies). Until
        // this, the built-in exception had NO flag at all, so no member access
        // on a disposed one could be caught.
        //
        // WHERE IT IS SET. Here — the exception's OWN disposer — and not at
        // the reclaim site: the flag is the LOGICAL disposal's record
        // (§28.2's "logical disposal followed by reclamation"), and this
        // disposer is dispatched by every disposal path (an explicit
        // `.Dispose()`, the scope-end release, the catch-arm dispose, the
        // async fault propagation). Setting it here also keeps it consistent
        // with the idempotency this disposer already implements (the Message
        // and ParamName slots are released-and-nulled, so a second dispatch
        // finds null and skips) — the flag write is idempotent by
        // construction (it stores 1).
        //
        // A USER subclass of a built-in exception has its OWN flag at the
        // same byte (its mirrored header puts it at struct slot 8 = byte 64),
        // and its generated Dispose sets that byte; the base disposer below
        // sets the same byte, so the two agree.
        //
        // fix-forward #10389 (§22.7 / §28.2, v0.361): a RUNTIME-OWNED instance
        // is NEVER flagged. §22.7 requires the cached TypeInitializationException
        // (and the generic-instantiation static-init fault cached the same way)
        // to be the SAME instance rethrown on every later access of the failed
        // type; it is marked runtime-owned (bz_exc_mark_runtime_owned) so no
        // handler reclaims it, but the catch-arm reclaim still dispatches THIS
        // disposer before its terminal free skips the block. Storing the flag
        // there made the shared instance read as disposed after the FIRST
        // catch, so a second catch's `e.InnerException` / `e.ToString()`
        // raised DisposedAccessException in checked mode — on a program that
        // never disposes anything, against §28.2's "identical observable
        // behavior for every program that never uses a disposed instance".
        // The test lives HERE, not in emitReclaimBlock, because this disposer
        // is also reached from runtime-side dispose paths and an explicit
        // `.Dispose()`; one guard at the flag's only writer covers them all.
        // (The Message/ParamName release above is unchanged by this fix.)
        llvm::Value* isRO = b.CreateCall(
            runtime_.declare("bz_exc_is_runtime_owned", llvm::Type::getInt8Ty(llvm_),
                             {ptrTy()}),
            {excObj}, "ex.ro");
        auto* setFlagBB = llvm::BasicBlock::Create(
            llvm_, "ex.setdisposed", builtinExceptionDisposeFn_);
        auto* doneBB = llvm::BasicBlock::Create(
            llvm_, "ex.dispose.done", builtinExceptionDisposeFn_);
        b.CreateCondBr(b.CreateICmpEQ(isRO, b.getInt8(0), "ex.notro"),
                       setFlagBB, doneBB);
        b.SetInsertPoint(setFlagBB);
        llvm::Value* dispSlot = b.CreateGEP(
            i8Ty, excObj, b.getInt64(kExcDisposedOffset), "ex.disposed.slot");
        b.CreateStore(llvm::ConstantInt::get(i8Ty, 1), dispSlot);
        b.CreateBr(doneBB);
        b.SetInsertPoint(doneBB);
        // CauseChain@kExcCauseOffset is intentionally NOT touched here — see
        // the #811/#1389 note in the no-op disposer's comment above (it is
        // reclaimed at the terminal reclaim site instead, not in this shared,
        // possibly-multiply-dispatched disposer).
        b.CreateRetVoid();
    }

    // §31.4 (v0.360, #8414): the failure marker `IFailure`'s runtime type
    // descriptor, [self, null, name] — it extends nothing. LinkOnceODR for the
    // same one-runtime-identity reason as the exception descriptors below
    // (§2.8.4 rule 5). `declareVtables` binds the synthesized `IFailure` symbol
    // to this very global (so a user class listing the marker, and an
    // `IFailure` catch arm / `is` target, share it), and Pass 2 appends it to
    // the chain of each library class the stdlib declares `IFailure`-marked
    // (`common::isBuiltinFailureMarkedException`), which is how `catch
    // IFailure` takes an `IOException` and lets an `InvalidOperationException`
    // pass.
    //
    // The trailing name is #3302's descriptor layout (the type's qualified
    // name one past the null terminator), and it is load-bearing for the
    // binding above: `declareVtables` sizes every interface descriptor with
    // that slot, and binds the synthesized symbol to this global only when
    // the two array types are EQUAL. A two-slot [self, null] here made the
    // match fail, so the synthesized `IFailure` got a second, private
    // `td$IFailure` — the identity the catch arm tested — while the library
    // classes listed `btd$IFailure`, and `catch IFailure` never took an
    // `IOException`. The marker's home module is `System` (stdlib §1).
    {
        auto* arrTy = llvm::ArrayType::get(ptrTy(), 3);
        auto* desc = new llvm::GlobalVariable(
            *module_, arrTy, /*isConstant=*/true,
            llvm::GlobalValue::LinkOnceODRLinkage, nullptr, "btd$IFailure");
        std::string_view ifMod = common::builtinTypeHomeModuleOf("IFailure");
        std::string ifRendered =
            ifMod.empty() ? std::string("IFailure")
                          : (std::string(ifMod) + ".IFailure");
        desc->setInitializer(llvm::ConstantArray::get(arrTy, {
            llvm::ConstantExpr::getPointerCast(desc, ptrTy()),
            llvm::ConstantPointerNull::get(ptrTy()),
            llvm::cast<llvm::Constant>(lowerStringLiteral(
                std::string("\"") + ifRendered + "\"", false)),
        }));
        builtinDesc_["IFailure"] = desc;
    }
    // Pass 1: declare descriptor globals (sized by ancestor-chain len).
    std::unordered_map<std::string, std::vector<std::string>> chainOf;
    for (const auto& [name, par] : hier) {
        std::vector<std::string> chain;
        for (std::string c = name; !c.empty(); c = parent[c])
            chain.push_back(c);
        // §31.4 / stdlib §1 (#8414): a marked class's descriptor also lists
        // the marker, after its class ancestors.
        if (common::isBuiltinFailureMarkedException(name))
            chain.push_back("IFailure");
        chainOf[name] = chain;
        // fix #3302 (§31.4, v0.357): the descriptor carries the type's OWN
        // QUALIFIED NAME one past its null terminator (the layout the box
        // instantiation descriptor already uses — `btd$builtin$<name>` =
        // {self, null, name}). §31.4's `ToString()` rendering must contain
        // "the receiver's qualified type name", and §33.3's uncaught report
        // must print the exception's type without being "defined as a call to
        // `ToString()`" — so the name has to be readable from the object
        // alone, and the descriptor is the one per-type structure every object
        // reaches through its own vtable (vtable[0]). Hence the +1: the null
        // terminator plus the name.
        auto* arrTy = llvm::ArrayType::get(ptrTy(), chain.size() + 2);
        // #805 / §2.5 / §31: the built-in exception type descriptor is emitted
        // with LinkOnceODR (not Internal) linkage so all modules share ONE
        // descriptor symbol per built-in exception type. emitIsA matches by
        // descriptor-POINTER equality; with per-module (internal) descriptors a
        // `catch Exception` in an importer could never match an exception thrown
        // by an imported module (distinct addresses). The built-in exception
        // hierarchy is fixed, so every module's `btd$<name>` is the same chain —
        // ODR-mergeable. The address stays significant (no unnamed_addr): isA
        // depends on a single canonical address per type.
        builtinDesc_[name] = new llvm::GlobalVariable(
            *module_, arrTy, /*isConstant=*/true,
            llvm::GlobalValue::LinkOnceODRLinkage, nullptr,
            std::string("btd$") + name);
    }
    // Pass 2: fill descriptors [self..Exception, null, name].
    for (const auto& [name, chain] : chainOf) {
        std::vector<llvm::Constant*> elems;
        for (const std::string& c : chain) elems.push_back(builtinDesc_[c]);
        elems.push_back(llvm::ConstantPointerNull::get(ptrTy()));
        // fix #3302 (§31.4, v0.357): the type's QUALIFIED NAME, one past the
        // null terminator. Every built-in exception type is in `System`
        // (stdlib §2.17's cross-reference), so `builtinClassModulePathOf` is
        // the one authority for the module path — the same rendering the
        // §8.5 class default uses (see the ToString thunk below).
        std::string_view mod = common::builtinClassModulePathOf(name);
        std::string rendered = mod.empty()
                                   ? std::string(name)
                                   : (std::string(mod) + "." + std::string(name));
        elems.push_back(llvm::cast<llvm::Constant>(
            lowerStringLiteral(std::string("\"") + rendered + "\"", false)));
        auto* arrTy = llvm::cast<llvm::ArrayType>(
            builtinDesc_[name]->getValueType());
        builtinDesc_[name]->setInitializer(
            llvm::ConstantArray::get(arrTy, elems));
    }
    // fix #8256 (stdlib §1 *Extensibility*, §7.1 / §7.4, spec §12.7, v0.355):
    // the COMPILER-KNOWN I/O CLASS HEADS get a runtime type descriptor of
    // their own, exactly as the built-in EXCEPTION heads do above.
    //
    // §1 *Extensibility* (stdlib): "A class of this library admits a
    // user-declared subclass only where its section says so: … `Stream` (§7.1),
    // `TextReader` and `TextWriter` (§7.4) …". §12.7: "`is T` tests whether a
    // value is an instance of `T`" — so a user class that derives from one of
    // those heads IS an instance of it, and the runtime must be able to say
    // so. Before this the three heads had NO descriptor at all: `o is
    // TextReader` / `o is TextWriter` / `o is Stream` over an `Object` carrier
    // reached the #8000 bail, the test was DROPPED, and the statement that
    // held it emitted nothing at all (issue #8256's rows 5 and 8).
    //
    // The descriptor is [self, null, name] — none of the three heads derives
    // from another, and the trailing name is the §31.4/#3302 layout (the
    // type's QUALIFIED NAME one past the null terminator) — and it is
    // LinkOnceODR for the same reason the exception descriptors are (§2.8.4
    // rule 5: ONE runtime identity per type, across modules).
    // `declareVtables` appends it to the chain of every user class that
    // derives from the head (see `builtinIoAncestorsOf`).
    for (const char* ioHead : {"TextWriter", "TextReader", "Stream"}) {
        if (builtinDesc_.find(ioHead) != builtinDesc_.end()) continue;
        // fix #10608 (§12.7, stdlib §2.1 / §7.4, v0.361): the CONSOLE STREAM
        // HEADS' descriptor is the RUNTIME'S, not a module-local one.
        //
        // §12.7: "`is T` tests whether a value is an instance of `T`". The
        // console stream's `Object` view is the runtime-owned SINGLETON that
        // the stream denotes (fix #10521's `bz_console_stream_object`), and
        // that object's class slot carries the runtime's `TextWriter` /
        // `TextReader` tag — so the runtime's descriptor is the one the
        // `is` walk must meet.
        //
        // ⇒ TWO DESCRIPTORS FOR ONE TYPE IS THE DEFECT. With a module-local
        // `btd$TextWriter` here, the `is` test compared the runtime's
        // `bz_textwriter_desc` against the MODULE's `btd$TextWriter` — two
        // different addresses for the SAME type — so `o is TextWriter` over
        // an `Object` carrier holding a console stream answered FALSE (the
        // walk found no match) while a user class deriving from `TextWriter`
        // answered TRUE (its chain carries the module's descriptor). ONE
        // descriptor identity per type is what §12.7's test needs, and the
        // runtime's is the one the console stream's own class slot carries.
        //
        // ⇒ The chain element for a USER class deriving from the head becomes
        // the runtime's descriptor too (the same `builtinDesc_` entry the
        // chain builder below reads), so BOTH answers stay true — and a user
        // class and the console stream are instances of the SAME head.
        //
        // `Stream` has NO runtime tag (no runtime object denotes a stream
        // instance), so it keeps the module-local descriptor below.
        if (std::string_view(ioHead) == "TextWriter" ||
            std::string_view(ioHead) == "TextReader") {
            if (llvm::GlobalVariable* rtDesc =
                    runtimeBuiltinDescriptorFor(ioHead)) {
                builtinDesc_[ioHead] = rtDesc;
                continue;
            }
        }
        auto* arrTy = llvm::ArrayType::get(ptrTy(), 3);
        auto* desc = new llvm::GlobalVariable(
            *module_, arrTy, /*isConstant=*/true,
            llvm::GlobalValue::LinkOnceODRLinkage, nullptr,
            std::string("btd$") + ioHead);
        std::string_view ioMod = common::builtinClassModulePathOf(ioHead);
        std::string ioRendered =
            ioMod.empty() ? std::string(ioHead)
                           : (std::string(ioMod) + "." + std::string(ioHead));
        desc->setInitializer(llvm::ConstantArray::get(arrTy, {
            llvm::ConstantExpr::getPointerCast(desc, ptrTy()),
            llvm::ConstantPointerNull::get(ptrTy()),
            llvm::cast<llvm::Constant>(lowerStringLiteral(
                std::string("\"") + ioRendered + "\"", false)),
        }));
        builtinDesc_[ioHead] = desc;
    }
    // Pass 3: vtable per built-in = [descriptor, itmap (null=empty), Dispose,
    // ToString]. Built-in exceptions implement no user interfaces, so the itmap
    // is a single-null array. Layout matches the new CG35-itable + §8.6/§8.5
    // (#417) class vtable prefix:
    //   [0]=td, [1]=itmap (null-terminated, empty), [2]=Dispose, [3]=ToString.
    // A common empty itmap (just a null ptr) is shared across all builtins.
    // Each exception's ToString is the type-name default (§8.5: a class's
    // default ToString is the type's qualified name).
    auto* emptyItmapTy = llvm::ArrayType::get(ptrTy(), 1);
    auto* emptyItmap = new llvm::GlobalVariable(
        *module_, emptyItmapTy, /*isConstant=*/true,
        llvm::GlobalValue::InternalLinkage,
        llvm::ConstantArray::get(emptyItmapTy,
                                 {llvm::ConstantPointerNull::get(ptrTy())}),
        "itmap$bz$empty");
    for (const auto& [name, par] : hier) {
        // §31.4 (v0.357): a per-exception ToString thunk `ptr(ptr this)`
        // returning the §31.4 RENDERING — the receiver's qualified type name,
        // its `Message` when it is non-empty, and every `CauseChain` entry
        // (outermost cause first). Emitted at setup time; the rendering is
        // built by the runtime helper (bz_exc_tostring), which reads the
        // §31.4 header (Message@8, CauseChain@24) and the type's qualified
        // name out of the object's own type descriptor.
        //
        // fix #3119 (spec §8.5, v0.252; stdlib §2.13 rule 1) still holds for
        // the NAME the rendering leads with: the qualified module path
        // ("System.<Name>") rather than the bare identifier. Every exception
        // in the stdlib hierarchy table is in `System` (stdlib §2.17
        // cross-reference), so the `common::builtinClassModulePathOf` lookup
        // is the single authority for it — and it is the SAME rendering the
        // descriptor's name carries (the Pass 2 fill above), so the report's
        // type and the rendering's type name cannot drift apart.
        auto* tsFnTy = llvm::FunctionType::get(ptrTy(), {ptrTy()}, false);
        auto* tsThunk = llvm::Function::Create(
            tsFnTy, llvm::Function::InternalLinkage,
            std::string("bz$extostr$") + name, module_.get());
        {
            auto* bb = llvm::BasicBlock::Create(llvm_, "entry", tsThunk);
            llvm::IRBuilder<> tb(bb);
            // bz_exc_tostring(this) returns a FRESH +1 bz_string, which is
            // exactly what this slot's contract is (§8.5's
            // `lowerObjectToString` contract: the value the slot hands back is
            // a fresh +1 the consumer discharges once). The runtime reads the
            // receiver's `SupersededChain` from its own §31.2 slot.
            auto* renderFn = runtime_.declare("bz_exc_tostring", ptrTy(), {ptrTy()});
            tb.CreateRet(tb.CreateCall(renderFn, {tsThunk->getArg(0)}));
        }
        std::vector<llvm::Constant*> v = {
            builtinDesc_[name],
            llvm::ConstantExpr::getPointerCast(emptyItmap, ptrTy()),
            builtinExceptionDisposeFn_,
            tsThunk
        };
        auto* arrTy = llvm::ArrayType::get(ptrTy(), v.size());
        builtinVtable_[name] = new llvm::GlobalVariable(
            *module_, arrTy, /*isConstant=*/true,
            llvm::GlobalValue::InternalLinkage,
            llvm::ConstantArray::get(arrTy, v),
            std::string("bvt$") + name);
        allVtables_.push_back(builtinVtable_[name]);  // §8.6 #417
    }
}


// fix #5340 (§2.8.3 / §8.1 / §8.3, v0.314): the Object type is the root
// class. It has no user TypeSymbol (PrimitiveType::Object, not Named), so it
// bypasses buildVtable. This function creates the Object descriptor and vtable
// so that `new Object()` produces a valid heap object.
//
// Descriptor layout: [Object, null] — Object is the root, no ancestors.
// Vtable layout (6 slots per §8.6):
//   [0]=td, [1]=itmap (null=empty), [2]=Dispose (no-op),
//   [3]=ToString ("System.Object"), [4]=Equals (ref equality),
//   [5]=GetHashCode (identity hash).
void Emitter::setupBuiltinObject() {
    // Descriptor: [Object, null]. Object has no base, so chain is just [Object].
    // Use LinkOnceODR like the exception descriptors so catch/throw can share it.
    auto* descArrTy = llvm::ArrayType::get(ptrTy(), 2);
    auto* objDesc = new llvm::GlobalVariable(
        *module_, descArrTy, /*isConstant=*/true,
        llvm::GlobalValue::LinkOnceODRLinkage, nullptr, "btd$Object");
    objDesc->setInitializer(llvm::ConstantArray::get(descArrTy, {
        llvm::ConstantExpr::getPointerCast(objDesc, ptrTy()),
        llvm::ConstantPointerNull::get(ptrTy())
    }));
    builtinDesc_["Object"] = objDesc;

    // Shared empty itmap (same as exceptions use).
    auto* emptyItmapTy = llvm::ArrayType::get(ptrTy(), 1);
    auto* emptyItmap = new llvm::GlobalVariable(
        *module_, emptyItmapTy, /*isConstant=*/true,
        llvm::GlobalValue::InternalLinkage,
        llvm::ConstantArray::get(emptyItmapTy,
                                 {llvm::ConstantPointerNull::get(ptrTy())}),
        "itmap$bz$empty");

    // §8.5: Object's ToString returns "System.Object" — the qualified type name.
    auto* tsFnTy = llvm::FunctionType::get(ptrTy(), {ptrTy()}, false);
    auto* objToStringThunk = llvm::Function::Create(
        tsFnTy, llvm::Function::InternalLinkage,
        "bz$extostr$Object", module_.get());
    {
        auto* bb = llvm::BasicBlock::Create(llvm_, "entry", objToStringThunk);
        llvm::IRBuilder<> tb(bb);
        std::string_view mod = common::builtinClassModulePathOf("Object");
        std::string rendered = mod.empty()
                                  ? "Object"
                                  : (std::string(mod) + ".Object");
        llvm::Value* nameStr = lowerStringLiteral(
            std::string("\"") + rendered + "\"", false);
        tb.CreateRet(nameStr);
    }

    // Equals: reference equality (boxDefaultEqualsThunk pattern).
    auto* eqFnTy = llvm::FunctionType::get(i1(), {ptrTy(), ptrTy()}, false);
    auto* objEqualsThunk = llvm::Function::Create(
        eqFnTy, llvm::Function::LinkOnceODRLinkage,
        "bz$obj$eq", module_.get());
    {
        auto* bb = llvm::BasicBlock::Create(llvm_, "entry", objEqualsThunk);
        llvm::IRBuilder<> b(bb);
        b.CreateRet(b.CreateICmpEQ(
            objEqualsThunk->getArg(0), objEqualsThunk->getArg(1)));
    }

    // GetHashCode: identity hash (boxDefaultHashCodeThunk pattern).
    auto* hashFnTy = llvm::FunctionType::get(i32(), {ptrTy()}, false);
    auto* objHashThunk = llvm::Function::Create(
        hashFnTy, llvm::Function::LinkOnceODRLinkage,
        "bz$obj$hash", module_.get());
    {
        auto* bb = llvm::BasicBlock::Create(llvm_, "entry", objHashThunk);
        llvm::IRBuilder<> b(bb);
        b.CreateRet(b.CreateCall(
            runtime_.declare("bz_obj_identity_hash", i32(), {ptrTy()}),
            {objHashThunk->getArg(0)}));
    }

    // Vtable: [td, itmap, Dispose, ToString, Equals, GetHashCode].
    std::vector<llvm::Constant*> vtableElems = {
        llvm::ConstantExpr::getPointerCast(objDesc, ptrTy()),
        llvm::ConstantExpr::getPointerCast(emptyItmap, ptrTy()),
        builtinDisposeFn_,   // no-op Dispose (correct for Object — no destructor)
        objToStringThunk,    // "System.Object" (§8.5 class default)
        objEqualsThunk,      // reference equality (§8.3)
        objHashThunk         // identity hash (§8.3)
    };
    auto* vtableArrTy = llvm::ArrayType::get(ptrTy(), vtableElems.size());
    auto* objVtable = new llvm::GlobalVariable(
        *module_, vtableArrTy, /*isConstant=*/true,
        llvm::GlobalValue::InternalLinkage,
        llvm::ConstantArray::get(vtableArrTy, vtableElems),
        "bvt$Object");
    builtinVtable_["Object"] = objVtable;
    allVtables_.push_back(objVtable);  // §8.6 #417
}


llvm::GlobalVariable* Emitter::descriptorForTypeName(const sema::TypeRef* rt,
                                            const ast::Type* tyNode) {
    if (rt && rt->declaration) {
        auto it = descArray_.find(rt->declaration);
        if (it != descArray_.end()) return it->second;
    }
    if (tyNode && tyNode->name && !tyNode->name->parts.empty()) {
        auto it = builtinDesc_.find(
            std::string(tyNode->name->parts.back()));
        if (it != builtinDesc_.end()) return it->second;
    }
    return nullptr;
}


// #473 / §19.3: resolve a NamedPattern's QualifiedName (`Dog`, `M.Dog`) to a
// type descriptor for a type-test pattern (`emitIsA`). A bare type name in a
// pattern carries no `Type` node and thus no `resolvedType` entry, so we
// resolve it by its last name part against the local type symbols (mirroring
// the sema exhaustiveness check, ExprTypecheck.cpp, and the
// DestructuringPattern record-by-name lookup).
//
// Only CLASS and INTERFACE names resolve here: §19.3 type-test patterns
// match a reference scrutinee against a class/interface hierarchy via the
// runtime type tag. Records and enums ALSO have descArray_ entries (for
// boxing, setupBoxDescriptors), but a bare record/enum name is NOT a
// reference type test — emitIsA on an unboxed value-type struct is illegal
// IR (the type-tag walk assumes a pointer). Record matching uses the
// destructuring form `Pt(...)` (DestructuringPattern); enum constants are
// matched as ConstantPattern/NamedPattern equality. So we skip Record/Enum
// here and leave those shapes to their own handlers (returning null →
// deferred). A built-in exception class used as a pattern falls back to
// builtinDesc_.
llvm::GlobalVariable* Emitter::descriptorForPatternName(
        const ast::QualifiedName* name) {
    if (!name || name->parts.empty()) return nullptr;
    std::string_view last = name->parts.back();
    // fix #2845 / §19.3 / §2.8.3 rule 4 (v0.240): an IMPORTED class's
    // TypeSymbol lives in `ctx_.importedSymbols()` — `ctx_.symbols()` is
    // local-only (`SemaContext::symbols_`), so a bare type-test
    // pattern over an imported class (`case o of Dog` with `import Lib`
    // declaring `class Dog`) never matched the local pass and the caller
    // saw the #1847 "is not supported by the backend" diagnostic. The
    // descriptor itself is already declared by the imported-types pass
    // above (the ExternalLinkage `td$<Type>` entry) — we just have to
    // look it up. Mirrors the widening the #2844 fix applied to the
    // DestructuringPattern head lookup (`patternMatches`)
    // and the established pattern in `Emitter::elementPolicyFor`
    // (LlvmBackend_Stmts.cpp) and `Emitter::wrapAsIEnumerableForTarget`
    // (LlvmBackend_Assign.cpp).
    // fix #4076 (§19.3/§27.8, v0.294): a `type` alias of a class/interface
    // used as a bare type-test pattern (`AliasOfDog`) resolves `s` to a
    // `sema::TypeAliasSymbol`, a distinct kind the `TypeSymbol` dynamic_cast
    // below does not recognize — the SAME independent-re-resolution gap
    // #4050 fixed for the DestructuringPattern head lookup a few hundred
    // lines above in Exprs2.cpp, and #4051 fixed for the call-lowering
    // dispatcher in LlvmBackend_Calls2.cpp. Left unfixed, this bare-pattern
    // form falls through every arm below to the #1847 backstop diagnostic —
    // a false reject of a program `ExprTC::checkTopLevelNamedPattern`
    // (ExprTypecheck.cpp) already accepts (it has its own `TypeAliasSymbol`
    // arm: "type-alias type test"). Resolved through the shared
    // `sema::resolveAliasToTypeSymbol` (TypeResolution.hpp) — the same free
    // function #4050/#4051 introduced — so this site shares its
    // alias-to-TypeSymbol lookup with sema and the sibling codegen sites
    // rather than hand-rolling another copy.
    // fix #8044 (§2.2 / §8.1 / §14.1, v0.353): a BARE pattern name fixes
    // arity 0 (a pattern carries no type-argument list — grammar A.7 has no
    // type arguments in a pattern — and §14.1: "the bare `Box` fixes arity
    // 0"), and §2.2's arity SELECTION picks the arity-0 candidate among the
    // types of that name: "a reference resolves to the first, in that rule's
    // order, whose arity its type-argument list fixes". The root `Object`
    // (arity 0) and a user's generic `Object<T>` (arity 1) are TWO names —
    // §8.1: "a generic `Object<T>` is a different name (§2.2)" — so a user's
    // generic must NOT take the bare `Object` pattern; the root's descriptor
    // (the one `builtinDesc_` holds) is the candidate the bare `Object`
    // selects, and the caller's root-`Object` test (#6952) applies.
    //
    // The selection spans ALL the candidate sets, in §2.7 rule 1's order
    // (the local module's declarations, then the imported ones, then the
    // §2.3 always-available built-ins): an arity>0 candidate is remembered
    // but NOT returned while an arity-0 candidate is still to be found, and
    // it is returned only when NO arity-0 candidate exists at all (the
    // pre-#8044 behavior for a name whose only candidate is generic).
    llvm::GlobalVariable* genericFallback = nullptr;
    auto considerSym = [&](const sema::Symbol* s) -> llvm::GlobalVariable* {
        if (auto* ts = dynamic_cast<const sema::TypeSymbol*>(s)) {
            if (ts->name != last) return nullptr;
            if (ts->kind != ast::TypeDeclKind::Class &&
                ts->kind != ast::TypeDeclKind::Interface)
                return nullptr;  // record/enum name — not a reference type test
            auto it = descArray_.find(ts);
            if (it == descArray_.end()) return nullptr;
            if (!ts->genericParams.empty()) {
                if (!genericFallback) genericFallback = it->second;
                return nullptr;  // arity > 0 — not a bare name's candidate
            }
            return it->second;
        }
        if (auto* aliasSym = dynamic_cast<const sema::TypeAliasSymbol*>(s)) {
            if (aliasSym->name != last) return nullptr;
            const sema::TypeSymbol* aliasedTs = sema::resolveAliasToTypeSymbol(
                ctx_, const_cast<sema::TypeAliasSymbol*>(aliasSym));
            if (!aliasedTs) return nullptr;  // #4047 declaration-order gap
            if (aliasedTs->kind != ast::TypeDeclKind::Class &&
                aliasedTs->kind != ast::TypeDeclKind::Interface)
                return nullptr;  // record/enum alias — handled by the loop below
            auto it = descArray_.find(aliasedTs);
            if (it == descArray_.end()) return nullptr;
            // A GENERIC alias's arity is its own (§14.1 / §27.8), so a bare
            // pattern name does not select it — the same §2.2 arity rule the
            // generic-class arm above applies.
            if (!aliasSym->genericParams.empty()) {
                if (!genericFallback) genericFallback = it->second;
                return nullptr;
            }
            return it->second;
        }
        return nullptr;
    };
    for (const auto& sym : ctx_.symbols()) {
        if (auto* g = considerSym(sym.get())) return g;
    }
    for (const sema::Symbol* sym : ctx_.importedSymbols()) {
        if (auto* g = considerSym(sym)) return g;
    }
    auto bit = builtinDesc_.find(std::string(last));
    if (bit != builtinDesc_.end()) return bit->second;
    // fix #6776 (§8.2 / §19.3, v0.340): `case o of StringBuilder` / `of
    // Mutex` — the runtime-owned descriptor of a tagged vtable-less built-in
    // (the callers' string guard still runs first).
    if (llvm::GlobalVariable* rb = runtimeBuiltinDescriptorFor(last)) return rb;
    // §19.3 / §8.6 (#1945): a value-builtin type-test target (DateTime/TimeSpan/
    // DateOnly/TimeOnly/Guid) resolves to its box descriptor (primBoxDesc_), so a
    // concrete `case o of DateTime` / `o is DateTime` runs a real is-a against a
    // boxed value-builtin. Value-builtin names are reserved, so no user type name
    // collides; checked after the user-symbol / builtinDesc_ lookups above.
    if (const char* vb = valueBuiltinBoxNameStr(last)) {
        auto vit = primBoxDesc_.find(vb);
        if (vit != primBoxDesc_.end()) return vit->second;
    }
    // No arity-0 candidate anywhere: the generic candidate keeps the pattern
    // (the pre-#8044 behavior).
    return genericFallback;
}

// §28.5 / §14.1 / §2.5 (#662 foundation A): build (or return the cached)
// per-instantiation vtable for an IMPORTED generic class using the currently
// active genericSubst_.  Unlike specializedVtableFor (which patches an
// existing shared `vt$<T>`), this builds a FRESH vtable from scratch because
// the exporter emits NO shared `vt$<T>` for a generic class (§2.5: only
// public non-generic types export their vtable).
//
// Layout (matches declareVtables Pass D):
//   [0] per-instantiation descriptor  (instanceDescriptorFor — the #1843 global
//       the `is`/`as`/`catch`/§19 test sites resolve; see fix #2977 below)
//   [1] per-instantiation itmap       (null-terminated, no interfaces yet)
//   [2] specialized Dispose           (via emitSpecializedDisposer)
//   [3] ToString thunk                (type-name default or methodFns_ entry)
//   [4+] virtual method slots         (methodFns_ entries where bodies exist)
//
// Also populates disposerCoreFns_[ts] (blocker-4 residue from foundation B:
// emitBaseDisposeChain needs the core fn for any derived class that inherits
// this imported generic base).
//
// Cached by the per-instantiation DESCRIPTOR when there is one, else by the
// spec-field-types vector (see the two-key note at the cache lookup below).
llvm::GlobalVariable* Emitter::buildImportedGenericVtable(
    const sema::TypeSymbol* ts, bool objectIsOfThisClass) {
    if (!ts || ts->kind != ast::TypeDeclKind::Class) return nullptr;

    // Runs `ask` with the arguments of `member`'s class in force: those of
    // this instantiation, or, for a member of an ancestor, the ones that the
    // inheritance clauses bind. False if they cannot be told.
    auto withOwnerArguments = [&](const sema::MemberSymbol* member,
                                  llvm::function_ref<bool()> ask) {
        if (member->parent == ts) return ask();
        sema::TypeRef current;
        current.kind = sema::TypeRef::Kind::Named;
        current.declaration = const_cast<sema::TypeSymbol*>(ts);
        std::unordered_map<std::string_view, llvm::Type*> subst;
        std::unordered_map<std::string_view, const sema::TypeRef*> substSema;
        if (!computeAncestorGenericSubst(&current, member->parent, subst,
                                         substSema))
            return false;
        auto savedSubst = std::exchange(genericSubst_, std::move(subst));
        auto savedSema =
            std::exchange(genericSubstSemaTy_, std::move(substSema));
        const bool answer = ask();
        genericSubst_ = std::move(savedSubst);
        genericSubstSemaTy_ = std::move(savedSema);
        return answer;
    };
    // fix #11040 (§2.8.2 clause 2, v0.366): the table `vt` has slots that are
    // null for want of a body that is right for this instantiation
    // (importedVtableSlotsWithoutBody_). A call through one stops the program,
    // so an object that keeps this table is refused where it is made, with one
    // error for each such member. An object of a derived class carries the
    // table only while its base part is set up (emitChainCall) and is not
    // refused: its own class may override the member.
    auto refuseSlotsWithoutBody =
        [&](llvm::GlobalVariable* vt) -> llvm::GlobalVariable* {
        auto without = importedVtableSlotsWithoutBody_.find(vt);
        if (!objectIsOfThisClass ||
            without == importedVtableSlotsWithoutBody_.end())
            return vt;
        const SourceLocation at = importedFieldInitDiagLoc_.line != 0
                                      ? importedFieldInitDiagLoc_
                                      : callSiteLoc_;
        for (const sema::MemberSymbol* member : without->second) {
            if (withOwnerArguments(member, [&] {
                    return rejectUnfitExportedBody(
                        at, nullptr, member, nullptr,
                        /*substitutionIsActive=*/true, /*forSlot=*/true);
                }))
                continue;
            auto* indexer = dynamic_cast<const sema::PropertySymbol*>(member);
            ctx_.diagnostics().report(
                Severity::Error, at,
                "the object made here needs " +
                    (indexer && indexer->isIndexer
                         ? std::string("the indexer")
                         : "`" + std::string(member->name) + "`") +
                    " of the imported generic class `" +
                    std::string(member->parent ? member->parent->name
                                               : ts->name) +
                    "` in its vtable, and the compiler has no body to put "
                    "there for this instantiation (\xC2\xA7""14.1 / "
                    "\xC2\xA7""2.8.3)");
        }
        return vt;
    };
    // fix #10507 (§14.1 / §2.8.2 clause 2 / §22.8 / §28.4, v0.361): an EMPTY
    // substitution is NOT a reason to build no vtable. It is what an imported
    // generic class constructed at an OPEN type parameter looks like — the
    // `#732` all-unbound rule in `lowerNew` installs no substitution for
    // `new Other.Box<T>(v)` inside a generic class's own body — and the object
    // STILL needs its vtable word (§22.8's construction sequence, and §12.1's
    // dispatch through it). Without one the object is a calloc-zero with a
    // NULL vtable, and the generated `Dispose()` (§28.4) calls through
    // NULL+0x10: a SIGSEGV.
    //
    // The layout is the PLACEHOLDER one in this case (T → i32), which is
    // exactly the layout `classStruct` gives the object with no substitution
    // active — the same layout the exporter's own template body was compiled
    // against, so the vtable minted here and the object agree.

    // fix #2977 / fix #2956 (v0.240): resolve the per-instantiation descriptor
    // FIRST, because it is also the primary CACHE KEY. See the long note at
    // section (a) for what it is and why it replaced a private `[self, null]`.
    llvm::GlobalVariable* instDesc = nullptr;
    {
        std::vector<const sema::TypeRef*> args;
        args.reserve(ts->genericParams.size());
        for (const sema::Symbol* gp : ts->genericParams) {
            auto it = genericSubstSemaTy_.find(gp->name);
            args.push_back(it != genericSubstSemaTy_.end() ? it->second
                                                           : nullptr);
        }
        if (!args.empty()) instDesc = instanceDescriptorFor(ts, args);
        auto dit = descArray_.find(ts);
        if (instDesc && dit != descArray_.end() && instDesc == dit->second)
            instDesc = nullptr;  // the shared fallback — not an identity
    }

    // Cache key: same spec-field-types vector as specializedStructs_ /
    // specializedVtables_ so each concrete instantiation gets exactly one vtable.
    std::vector<const sema::Symbol*> storage;
    collectInstanceStorage(ts, storage);
    std::vector<llvm::Type*> specFieldTys;
    specFieldTys.push_back(ptrTy());           // [0] vtable ptr
    if (hasBuiltinExceptionBase(ts)) {
        // §31.4: full built-in exception header (see classStruct) — rare for
        // generics, but the key must match specializedStructs_ exactly.
        specFieldTys.push_back(ptrTy());       // [1] Message
        specFieldTys.push_back(ptrTy());       // [2] InnerException
        specFieldTys.push_back(ptrTy());       // [3] CauseChain
        specFieldTys.push_back(ptrTy());       // [4] ParamName
        specFieldTys.push_back(ptrTy());       // [5] SupersededChain
        // fix #2337 (stdlib §2.15, v0.360): Offset @48, Line/Column @56.
        specFieldTys.push_back(llvm::Type::getInt64Ty(llvm_)); // [6]
        specFieldTys.push_back(llvm::Type::getInt64Ty(llvm_)); // [7]
    }
    specFieldTys.push_back(disposedFlagTy());  // [1 or 8] disposed flag
    for (const sema::Symbol* m : storage)
        specFieldTys.push_back(storageType(m));

    // TWO KEYS, and the descriptor one has to WIN where it exists — #1843's
    // reason, which `specializedVtableFor` already records for the local twin
    // (`specVtablesByDesc_`) and which became live here the moment slot 0 stopped
    // being a private per-vtable global.
    //
    // `specFieldTys` is a vector of LOWERED LLVM types, and every class type
    // erases to `ptr` — so `G<Dog>` and `G<Cat>` produce the SAME key and share
    // one vtable. That was harmless while slot 0 was a private `[self, null]`
    // that matched nothing; with a real identity in it, the shared vtable would
    // hand every `G<Cat>` the FIRST instantiation's descriptor, and `catIsDog`
    // would answer TRUE — a §12.7 invariance break in the FALSE-POSITIVE
    // direction, i.e. strictly worse than the false negatives #2977/#2956 are
    // about, because the `as` behind it binds a `Cat` at the `Dog` static type
    // (the #1843/#2001 type-confusion class). MEASURED, not reasoned about: an
    // intermediate version of this fix printed
    //
    //     dogIsDog=1 dogIsCat=0 catIsCat=0 catIsDog=1
    //
    // on a two-module build where 1/0/1/0 is correct. The descriptor global is
    // keyed by `descIdentityKey` (declaration identity + recursive type
    // arguments), which is exactly the discrimination the runtime `is` honours,
    // so keying by it is the property and not a wider enumeration.
    auto& specMap = specializedVtables_[ts];
    auto& descMap = specVtablesByDesc_[ts];
    if (instDesc) {
        auto dvit = descMap.find(instDesc);
        if (dvit != descMap.end()) return refuseSlotsWithoutBody(dvit->second);
    } else {
        auto sit = specMap.find(specFieldTys);
        if (sit != specMap.end()) return refuseSlotsWithoutBody(sit->second);
    }

    // Suffix for de-duplicating names (Box$spec0, Box$spec1, …). Counts BOTH
    // maps, so the two keying regimes cannot mint the same name.
    std::string suffix =
        "$spec" + std::to_string(specMap.size() + descMap.size());
    // fix #10469 (§2.8.3 rule 3, v0.361): the SPECIALIZED vtable / descriptor /
    // disposer families are named from the type's MANGLED linker name, not from
    // its SIMPLE name. Two same-named generic types (`Outer1.Box<T>` and
    // `Outer2.Box<T>`, or `LibA.Box<T>` and `LibB.Box<T>`) otherwise mint the
    // SAME `vt$Box$spec0` / `bz$Box$Dispose$spec0` / `td$Box$spec0`, and only
    // LLVM's auto-unique suffix keeps them apart — which is not benign: the
    // NAME LOOKUP below (and its counterpart in `emitSpecializedDisposer`)
    // resolves one type's core by NAME, so the second type's lookup finds the
    // FIRST type's function and disposes an object with the wrong layout.
    std::string tsMangled = type_identity::mangledTypeName(ts);

    // fix #2943 (§2.8.3 rule 4 / §12.1 / §13 / §14.1 / §2.5, v0.240): CREATE AND
    // REGISTER THE GLOBAL BEFORE EMITTING ANY BODY, which is #2906's change to
    // `specializedVtableFor` applied to this function's identical hazard.
    //
    // The cache was written only on the way OUT, while `emitSpecializedDisposer`
    // (and now the specialized interface-method bodies below) are full body
    // emissions that can re-enter this function for the SAME instantiation — a
    // destructor or an interface method that runs `new Self<T>()`. That re-entry
    // missed the cache and built a SECOND vtable for one instantiation, so
    // objects minted inside such a body carried a different global from objects
    // minted outside it, in flat contradiction of §2.8.3 rule 4's "one runtime
    // type identity per monomorphization ... regardless of which artifact
    // produced the value". Registering first makes the re-entry find THIS one.
    //
    // The placeholder initializer is a zeroinitializer and is never observed: a
    // re-entrant caller only takes the global's ADDRESS (to store in a new
    // object's word 0), and the real initializer is installed below before this
    // function returns, i.e. long before anything runs. The array TYPE is fixed
    // up front because `vtableMethods_[ts]` is filled by declareVtables Pass A
    // and is a pure lookup here.
    const auto& slots = vtableMethods_[ts];
    auto* arrTy =
        llvm::ArrayType::get(ptrTy(), kVirtualMethodsBase + slots.size());
    auto* gv = new llvm::GlobalVariable(
        *module_, arrTy, /*isConstant=*/true,
        llvm::GlobalValue::InternalLinkage,
        llvm::ConstantAggregateZero::get(arrTy),
        "vt$" + tsMangled + suffix);
    allVtables_.push_back(gv);  // §8.6 #417: string discriminator
    if (instDesc) descMap[instDesc] = gv;
    else specMap[specFieldTys] = gv;

    // --- (a) Per-instantiation descriptor ---
    //
    // fix #2977 (§2.8.3 rule 4 "Identity is one type at runtime, too" / §2.8.2
    // clause 2 / §12.7 "Type tests: `is`, `is not`, `as`" / §17.4 / §19.3) and
    // fix #2956 (§31.2.1 "Arm patterns" / §31.4 / §12), v0.240 — ONE defect,
    // measured as two.
    //
    // This block used to mint its OWN `td$<Name>$specN = [self, null]`, and the
    // comment it carried — "a minimal descriptor that lets emitIsA / type tests
    // recognize the object" — was FALSE IN BOTH HALVES. Neither half is a
    // Foundation-C-sized job; both are this call.
    //
    //  * WRONG SELF IDENTITY (#2977). `emitIsA`'s TEST site resolves the target
    //    through `perInstDescriptorForTarget` → `instanceDescriptorFor`, i.e.
    //    `td$<readable-mangle>` (#1843). That is a DIFFERENT global from the one
    //    minted here, under a different name, from a different function, with a
    //    different cache key, and nothing reconciled them — so the pointer
    //    comparison could never succeed. Measured on this fix's parent, on a
    //    two-module build of an imported `GRe14<T>` with a `GRe14<string>`
    //    receiver, where the object carries `td$GRe14$spec0` and the site
    //    compares `td$GRe14_string`:
    //
    //        outer_is=0   WRONG: 44 is correct (`g is GRe14<string>`)
    //        obj_is=0     WRONG: 44 is correct (the same test via `Object`)
    //
    //    Both spellings, so this is not a devirtualization artifact — and §2.8.3
    //    rule 4 names the operation verbatim: "`is` tests, `catch` clauses, and
    //    §19 patterns over values of the instantiation match identically
    //    regardless of which artifact produced the value or performs the test."
    //
    //  * NO ANCESTORS AT ALL (#2956). `[self, null]` lists no bases, so every
    //    test against ANY ancestor answered false — including a `catch` arm,
    //    which is dispatched by exactly this walk (§31.2.1: "A bare type:
    //    `IOException`. Matches any thrown exception that is an instance of the
    //    type"). An imported generic exception subclass was UNCATCHABLE in the
    //    importer:
    //
    //        throw new GEx8<int>(7)  →  Unhandled exception: GEx8, exit=70
    //
    //    where the identical declarations as ONE module print `caught` and exit 0
    //    (§2.8.2 clause 2: "An external instantiation behaves identically to a
    //    same-module instantiation of the same generic at the same arguments").
    //
    // `instanceDescriptorFor` supplies both halves, because a descriptor is an
    // IDENTITY CHAIN and not code: it has no ABI and no GEP, so the layout-moves
    // gate that (rightly) governs every FUNCTION slot in this vtable — #2894's
    // itable fill, #2943's method slots, #2953's Object slots — has nothing to
    // say about it. That is why #2956's own "USER ancestors need #2894's
    // treatment, including its layout-moves gate — that half is larger" does not
    // hold: the BFS over `ts->baseTypes` (ModuleLoader populates it, which #2894
    // already relies on) and the `directBuiltinExceptionBase` walk (#2950 carries
    // it across the boundary) both run importer-side already, and this is the
    // SAME global the exporter-independent test sites resolve, so §2.8.3 rule 4's
    // "one runtime type identity per monomorphization" holds by construction
    // rather than by two functions agreeing.
    //
    // The private descriptor is KEPT as the fallback, and the fallback is not
    // defensive: `instanceDescriptorFor` returns the SHARED `descArray_[ts]` when
    // an argument is not concrete (a runtime-erased type argument — #2012's
    // collapse guard), and for an imported generic CLASS there is no such entry
    // (declareVtables declares one only for a public NON-generic type, or a
    // public generic INTERFACE per #2379) — so that path yields a null here.
    // Such an instantiation keeps today's exact behaviour: a private identity
    // that matches nothing, which is the sound direction, since a shared
    // declaration-level descriptor would make `GRe14<string>` match a
    // `GRe14<int>` test (the #1843/#2001 type-confusion class).
    llvm::GlobalVariable* descGV = instDesc;  // resolved at the top (cache key)
    if (!descGV) {
        // fix #3302 (§31.4, v0.357): the private fallback carries the
        // instantiation's QUALIFIED NAME one past its null terminator too —
        // the §31.4 descriptor layout, so a name lookup never reads past a
        // descriptor that has no name.
        auto* descArrTy = llvm::ArrayType::get(ptrTy(), 3);
        auto* privDesc = new llvm::GlobalVariable(
            *module_, descArrTy, /*isConstant=*/true,
            llvm::GlobalValue::InternalLinkage, /*init=*/nullptr,
            "td$" + tsMangled + suffix);
        // Self-referential initializer: [self, null, name].
        std::vector<llvm::Constant*> descElems = {
            llvm::cast<llvm::Constant>(privDesc),
            llvm::ConstantPointerNull::get(ptrTy()),
            llvm::cast<llvm::Constant>(lowerStringLiteral(
                std::string("\"") + spec85QualifiedTypeName(ts) + "\"", false)),
        };
        privDesc->setInitializer(
            llvm::ConstantArray::get(descArrTy, descElems));
        descGV = privDesc;
    }

    // --- (b) Per-instantiation itmap ---
    //
    // fix #2894 (§2.8.3 rule 4 "one runtime type identity per monomorphization"
    // / §12.1 "Inheritance and dispatch" / §13 "Interfaces" / §11.2 / §23
    // "Properties and Indexers" / §14.1, v0.240). This was a LITERAL one-element
    // `[null]` — "no interfaces" — for EVERY imported generic instantiation,
    // whatever the class actually implements. So a `GIface<T>: IHas` constructed
    // in an importing module carried a dispatch table that answers "I implement
    // nothing": `bz_itable_lookup(itmap, td$IHas)` returned null and the very
    // next `load ptr` from it faulted. Measured on the issue's two-module repro,
    // `bezelc -c lib.bzl` + `bezelc --import lib.o app.bzl`, which compiles and
    // LINKS clean and then:
    //
    //     Segmentation fault (core dumped)     exit=139
    //     AddressSanitizer: SEGV on unknown address 0x000000000000 ... in main
    //
    // §2.8.3 rule 4 requires one runtime type identity per monomorphization
    // "regardless of which artifact produced the value", and §11.2's
    // interface-matching contract draws no artifact distinction — so an
    // instantiation minted importer-side must dispatch exactly as the
    // same-module one does. Everything needed to build the real table is already
    // importer-side: `baseTypes` (ModuleLoader), `descArray_` for an imported
    // interface, and the per-interface slot numbering `ifaceMethodIndex_` /
    // `ifaceEventIndex_` / `ifacePropertyGet|SetIndex_` / `ifaceItabSlotCount_`,
    // which #2401/#2506 already mirror for IMPORTED interfaces precisely so the
    // importer computes the SAME index k the exporter stored.
    //
    // ⚠ GATED ON THE LAYOUT PROPERTY, and this gate is the whole soundness
    // argument. A function compiled BY THE EXPORTER was compiled against the
    // erased `T -> i32` template layout (a generic class exports no
    // per-instantiation code, §2.5 / §2.8.3 rule 4). When this instantiation's
    // storage layout MOVES relative to that template, such a body GEPs offsets
    // the object does not have — so installing it would convert today's SEGV
    // into a SILENT WRONG VALUE, which is strictly worse.
    //
    // fix #2943 (§2.8.3 rule 4 / §12.1 / §13 / §11.2 / §14.1 / §2.5, v0.240):
    // #2894 REFUSED THE WHOLE TABLE on that ground, and for the ACCESSOR slots
    // that refusal is still exactly right — ModuleLoader attaches no
    // `ast::PropertyDecl` to an imported property (#2387), so there is no body
    // to re-lower and no honest function to install. But it is NOT right for the
    // METHOD slots, and the difference was measured rather than reasoned about:
    // ModuleLoader DOES attach a re-parsed `ast::MethodDecl` from the exported
    // `methodBodyText` (§14.1 / #783), so `buildSpecializedMethodFn` can compile
    // the body afresh under THIS substitution, against the layout the objects
    // actually have. On this fix's parent:
    //
    //     interface METHOD  on a layout-moving imported generic -> exit 139
    //     interface PROPERTY on the same shape                  -> exit 139
    //
    // and with this fix the method arm returns its correct value while the
    // property arm still faults. So the table is now built for EVERY
    // instantiation, and the layout question is asked PER SLOT KIND — of the
    // slot that can answer it — instead of once for the whole table. Nothing
    // that could be a silent wrong value is installed: an accessor slot on a
    // layout-moving instantiation keeps the null it has today, and so does a
    // method whose body the loader did not reconstruct.
    std::vector<llvm::Constant*> itmapElems;
    const bool importedLayoutMoves =
        instanceLayoutDiffersFromErasedTemplate(ts);
    {
        std::vector<const sema::TypeSymbol*> supers;
        collectTypeAndBases(ts, supers);
        for (const sema::TypeSymbol* iface : supers) {
            if (iface->kind != ast::TypeDeclKind::Interface) continue;
            auto descIt = descArray_.find(iface);
            auto cntIt = ifaceItabSlotCount_.find(iface);
            if (descIt == descArray_.end() ||
                cntIt == ifaceItabSlotCount_.end() || cntIt->second == 0)
                continue;
            const unsigned nSlots = cntIt->second;
            // nSlots fn-ptr slots + the #2506 trailing owner-kind flag, read at
            // exactly index nSlots by lowerVirtualPropertySet.
            std::vector<llvm::Constant*> itabElems(
                nSlots + 1, llvm::ConstantPointerNull::get(ptrTy()));
            for (sema::Symbol* m : iface->members) {
                auto* im = dynamic_cast<sema::MethodSymbol*>(m);
                if (!im || symbol_queries::isStaticMethod(im)) continue;
                auto xi = ifaceMethodIndex_.find(im);
                if (xi == ifaceMethodIndex_.end() || xi->second >= nSlots)
                    continue;
                sema::MethodSymbol* impl = witnesses_->findInterfaceImpl(ts, im);
                if (!impl) continue;
                auto mit = methodFns_.find(impl);
                if (mit == methodFns_.end()) continue;
                if (importedLayoutMoves) {
                    // fix #2943: this instantiation's objects do NOT have the
                    // layout the exporter's `bz$<Class>$<M>` was compiled
                    // against, so that symbol may not go in the slot. Re-lower
                    // the body under THIS substitution instead.
                    //
                    // THE GATE IS "THE LOADER RECONSTRUCTED A BODY", asked of
                    // `impl->decl` — the SAME question every other importer-side
                    // monomorphization site asks (LlvmBackend_Calls2.cpp's
                    // imported-generic-class route). A method whose body was not
                    // exported (abstract, no span, a parse/sema failure) has no
                    // `ast::MethodDecl`, and the slot then keeps the null it has
                    // today rather than a body compiled for another layout.
                    // Guessing here is the silent-wrong-value direction, which
                    // is why nothing falls back to `methodFns_`.
                    // SEAM-ACCESSOR: deliberate decl-PRESENCE test ("did the loader
                    // reconstruct a body"), documented just above -- not a field
                    // read; #3152 NEEDS-AST-shaped, not a UNIFY.
                    if (!dynamic_cast<const ast::MethodDecl*>(impl->decl))
                        continue;
                    CallableInfo ci;
                    if (!callableInfo(impl, ci)) continue;
                    // The slot's ABI is fixed by the INTERFACE's declared
                    // signature at every dispatch site, so a specialization
                    // whose signature moves cannot go in it — refuse, exactly as
                    // #2906/#2928 do for the local twin.
                    llvm::FunctionType* concFnTy =
                        mit->second->getFunctionType();
                    std::vector<llvm::Type*> paramTys(concFnTy->param_begin(),
                                                      concFnTy->param_end());
                    llvm::Function* specFn =
                        buildSpecializedMethodFn(impl, ci, paramTys);
                    if (specFn && specFn->getFunctionType() == concFnTy) {
                        // fix #10816 (§11.2 rule 1, v0.363): the SAME slot-ABI
                        // rule as the arm below — the slot's ABI is the
                        // INTERFACE's obligation ABI, and the re-lowered body
                        // carries the IMPLEMENTATION's (the tagged
                        // {i8 hasValue, T} carrier of a §11.2-widened
                        // parameter). The bridge presents the slot's ABI and
                        // boxes each widened argument before forwarding.
                        //
                        // MEASURED on the base (r30-c1), on the
                        // layout-moving twin of the issue's repro (the
                        // exported class carries a field of its type
                        // parameter, so the instantiation's layout differs
                        // from the erased template's and this arm runs
                        // instead): the importing module printed `e2483584`
                        // where `e22` is correct — the same wrong-bytes read as
                        // the arm below, and the same fix.
                        llvm::Constant* slotVal =
                            llvm::cast<llvm::Constant>(specFn);
                        if (llvm::FunctionType* slotTy = methodFnType(im))
                            if (llvm::Function* bridge = buildItableSlotAbiBridge(
                                    llvm_, *module_, builder_, currentFn_,
                                    slotTy, specFn,
                                    "bz$nw$impspec$" + type_identity::mangledTypeName(ts) +
                                        "$" + std::string(im->name) + "$" +
                                        std::to_string(xi->second),
                                    itableImplDeclaresNullable(
                                        ctx_, impl,
                                        [this](const sema::TypeRef* t) {
                                            return isNullableValueTy(t);
                                        })))
                                slotVal = llvm::cast<llvm::Constant>(bridge);
                        itabElems[xi->second] = slotVal;
                    }
                    continue;
                }
                // fix #10816 (§11.2 rule 1, v0.363): the slot's ABI is the
                // INTERFACE's obligation ABI (ensureNullableWideningThunk's
                // contract) — the ABI every dispatch site types its call
                // against. An IMPORTED implementation whose parameter WIDENS
                // the interface's (§11.2 rule 1: "An implementation may
                // declare a parameter as `T?` where the interface requires
                // `T`") has the WIDE ABI — the tagged {i8 hasValue, T}
                // carrier — and installing it verbatim left the slot's ABI
                // different from the call site's, so the dispatch passed the
                // NARROW argument where the callee read the carrier: the
                // implementation ran with the argument read from the WRONG
                // BYTES (§11.2 rule 1: the implementation "accepts more inputs
                // than the interface promises to pass" — it must still receive
                // the caller's VALUE).
                //
                // The bridge presents the SLOT's ABI and boxes each widened
                // argument before forwarding to the imported body — the same
                // adaptation the same-module twin performs
                // (buildItableSlotAbiBridge in specializedVtableFor, #10815).
                // MEASURED on the issue's own two-module repro (the widened
                // implementation in the EXPORTED module, the dispatch in the
                // importing one): without it the importing module's
                // per-instantiation itable held the exported WIDE body and the
                // dispatch read the caller's argument from the wrong bytes —
                // `e2494160` instead of `e22`, and a different value per run
                // under ASan (an undefined read).
                //
                // fix #10494 (§28.3 *Bare-type-parameter returns* clause 1 /
                // §28.9 / §11.2 / §2.8.3 rule 4 / §14.1, v0.363): the
                // SIGNATURE half of the local gate, asked of the FUNCTION
                // that goes in the slot. #2943's arm above asks whether this
                // instantiation's OBJECTS have the layout the exporter's body
                // was compiled against; the LOCAL twin (`specializedVtableFor`'s
                // condition (b), LlvmBackend_Setup.cpp ~10900 and ~11395) asks
                // BOTH questions — the layout AND the signature:
                //
                //     llvm::FunctionType* concFnTy = methodFnType(impl);
                //     if (concFnTy && concFnTy != mit->second->getFunctionType())
                //         needsSpecItable = true;   // the SIGNATURE half
                //
                // and then re-lowers the body under THIS substitution and
                // installs that. The imported path asked only the layout
                // question, and a generic class whose storage does not move
                // (`CS<E>` with no fields) therefore kept the EXPORTER's
                // ERASED TEMPLATE in the slot.
                //
                // WHY THE ERASED TEMPLATE CANNOT GO IN THE SLOT. The
                // exporter's `bz$<Class>$<M>` is compiled with every type
                // parameter bound to the `int` (i32) PLACEHOLDER (§2.8.3
                // rule 4 / §14.1), so its signature is the ERASED one; the
                // dispatch site calls the slot through the INTERFACE's
                // signature at THIS instantiation (§11.2). When the
                // instantiation binds a type parameter to a RUNTIME-MANAGED
                // type (§28.9 — `string`), the two signatures are not the
                // same: the erased template takes and returns an `i32`
                // where the dispatch site passes and reads a `ptr`.
                //
                // MEASURED (on r30-c1 @ 40811f90f): an imported generic
                // implementer (`CS<E>: IGet<E>`, `Get(x: E): E`) reached
                // through `IGet<string>` dispatched to the exporter's erased
                // template and handed the caller its argument TRUNCATED to
                // 32 bits — the ASan leg's register dump shows the caller
                // passing `0x259e4b10` where the string object was at
                // `0x7b93259e4b10` (`SEGV … in bz_string_to_utf8z`), and the
                // plain leg (a non-PIE image, whose heap sits below 4 GB, so
                // the truncation is invisible) aborted with the §28.9
                // over-release, because the erased template cannot mint the
                // §28.3 clause-1 copy that the caller then transfers.
                //
                // THE RULE IS THE LOCAL TWIN'S: the slot may hold the
                // exporter's function only when its signature IS this
                // instantiation's signature; otherwise the body is re-lowered
                // under THIS substitution (the loader reconstructed it) and
                // THAT goes in the slot. The re-lowered body is the same
                // specialization the DIRECT call already builds
                // (LlvmBackend_Calls2.cpp's imported-generic-class route), so
                // the two spellings of the same call now run the same body —
                // and the §28.3 clause-1 copy is minted once, by the callee,
                // exactly as the same-module form does it.
                llvm::Function* slotFn = mit->second;
                llvm::FunctionType* concFnTy = methodFnType(impl);
                if (concFnTy &&
                    concFnTy != mit->second->getFunctionType()) {
                    // THE LOADER RECONSTRUCTED A BODY — the same gate #2943's
                    // arm above asks of `impl->decl`. Without one there is
                    // nothing honest to re-lower, and the slot keeps the null
                    // it has today rather than a body compiled for another
                    // signature. Guessing here is the silent-wrong-value
                    // direction, which is why nothing falls back to
                    // `methodFns_`.
                    // SEAM-ACCESSOR: deliberate decl-PRESENCE test ("did the
                    // loader reconstruct a body"), documented at :10195 above
                    // -- not a field read; #3152 NEEDS-AST-shaped, not a
                    // UNIFY.
                    if (!dynamic_cast<const ast::MethodDecl*>(impl->decl))
                        continue;
                    CallableInfo ci;
                    if (!callableInfo(impl, ci)) continue;
                    // The specialization is built under THIS substitution, so
                    // its parameters and its result are the CONCRETE ones —
                    // the signature the dispatch site uses. The erased
                    // template's parameter types are the wrong ones here (an
                    // `i32` where the dispatch passes a `ptr`).
                    std::vector<llvm::Type*> paramTys(
                        concFnTy->param_begin(), concFnTy->param_end());
                    llvm::Function* specFn =
                        buildSpecializedMethodFn(impl, ci, paramTys);
                    if (!specFn || specFn->getFunctionType() != concFnTy)
                        continue;
                    slotFn = specFn;
                }
                // #10816's bridge, over whichever function the rule above
                // picked: it presents the SLOT's ABI and boxes each widened
                // argument before forwarding to the body.
                llvm::Constant* slotVal = llvm::cast<llvm::Constant>(slotFn);
                if (llvm::FunctionType* slotTy = methodFnType(im))
                    if (llvm::Function* bridge = buildItableSlotAbiBridge(
                            llvm_, *module_, builder_, currentFn_, slotTy,
                            slotFn,
                            "bz$nw$imp$" + type_identity::mangledTypeName(ts) + "$" +
                                std::string(im->name) + "$" +
                                std::to_string(xi->second),
                            itableImplDeclaresNullable(
                                ctx_, impl,
                                [this](const sema::TypeRef* t) {
                                    return isNullableValueTy(t);
                                })))
                        slotVal = llvm::cast<llvm::Constant>(bridge);
                itabElems[xi->second] = slotVal;
            }
            // An interface EVENT's slot is left null, deliberately and stated
            // rather than implied. §24 is titled "Events (retired member kind)"
            // in v0.240, so there is no shape here to regression-test; and
            // filling it would mean calling `emitEventAccessor`, a BODY emission
            // — this function still writes its cache only on the way OUT, so a
            // body that re-enters it would build a second vtable for one
            // instantiation (the hazard #2906 removed from `specializedVtableFor`
            // and did not remove here). Neither cost is worth paying for an arm
            // no measurement covers.
            for (sema::Symbol* m : iface->members) {
                auto* ip = dynamic_cast<sema::PropertySymbol*>(m);
                if (!ip) continue;
                const sema::PropertySymbol* pimpl =
                    ip->isIndexer ? classIndexerImplementing(ts, ip)
                                  : classPropertyByName(ts, ip->name);
                if (!pimpl) continue;
                // ⚠ AN ITABLE IS AN INITIALIZED GLOBAL, so a slot may only hold
                // a symbol the EXPORTER is guaranteed to have DEFINED — an
                // unresolved relocation is a LINK ERROR at every consumer,
                // including one that never dispatches through the interface. A
                // DECLARATION is not that guarantee: declareImportedProperty-
                // {Getters,Setters} declares a stub for shapes the exporter
                // skips, which is exactly how this fix's first probe produced
                // `undefined reference to bz$L5.GIface$W$propget`.
                //
                // So this gate MIRRORS emitExportedProperty{Getters,Setters}'s
                // own gate, on the metadata the importer holds for the same
                // facts — the pattern declareImportedStaticPropertyAccessors
                // already records for the static ABI. Anything outside it keeps
                // a null slot, i.e. today's exact behaviour.
                auto exporterDefinesAccessor = [&](bool isSet) {
                    // fix #2946 (§23.4 "Indexers" / §13 / §11.2 / §2.5 /
                    // §2.8.3 rule 4, v0.240): an INDEXER used to be excluded
                    // here, because emitExportedIndexer{Getters,Setters} still
                    // carried their own `genericParams.empty()` gate — no
                    // `bz$<Class>$idxget$<arity>` symbol existed for a generic
                    // class, and filling the slot would have been an unresolved
                    // relocation in an initialized global. That gate is now
                    // widened (see those two functions), so the symbol exists
                    // and the slot can be filled under exactly the conditions
                    // below. Measured on the issue's own two-module build,
                    // which links clean and then calls the null slot:
                    //
                    //     SEGV on unknown address 0x0 (pc 0x0) ... in main
                    //
                    // An indexer that still has a LOCAL body (a live
                    // `ast::PropertyDecl`) is refused, and that is a true
                    // mirror rather than defensiveness: "the EXPORTER defines
                    // this symbol" is precisely "this accessor is imported".
                    // It also keeps this function free of body emission — it
                    // writes its cache only on the way OUT, so a body that
                    // re-entered would build a second vtable for one
                    // instantiation (the hazard #2906 removed from
                    // `specializedVtableFor` and did not remove here).
                    if (pimpl->isIndexer &&
                        // SEAM-ACCESSOR: deliberate decl-PRESENCE test ("did the loader
                        // reconstruct a body"), documented just above -- not a field
                        // read; #3152 NEEDS-AST-shaped, not a UNIFY.
                        dynamic_cast<const ast::PropertyDecl*>(pimpl->decl))
                        return false;
                    if (!pimpl->parent) return false;
                    if (pimpl->parent->kind != ast::TypeDeclKind::Class &&
                        pimpl->parent->kind != ast::TypeDeclKind::Record)
                        return false;
                    if (pimpl->parent->visibility != ast::Visibility::Public)
                        return false;
                    if (pimpl->visibility != ast::Visibility::Public)
                        return false;
                    if (isStaticProperty(pimpl)) return false;
                    // The exporter routes a VIRTUAL property through the vtable
                    // slot instead and emits no `$propget`/`$propset` for it;
                    // the importer's own declare half skips the same shape via
                    // propGet/SetSlot_. That residual (a virtual property on an
                    // imported generic) is #2884's, declined there.
                    if (isSet ? propSetSlot_.count(pimpl)
                              : propGetSlot_.count(pimpl))
                        return false;
                    return isSet ? ctx_.importedPropertyHasSetter(pimpl)
                                 : ctx_.importedPropertyHasGetter(pimpl);
                };
                // A second, INDEPENDENT question from "does the symbol exist":
                // does its ABI still fit this instantiation? The layout gate
                // above says every FIELD keeps its width, which does NOT imply
                // the PROPERTY's own type does — `class G<T> { _w: int; property
                // P: T … }` moves the accessor's return type while leaving the
                // storage identical. The exported stub was declared with no
                // substitution active, so comparing it against the type lowered
                // under THIS substitution is exactly that question.
                //
                // fix #2946: an INDEXER's ABI carries its INDEX PARAMETERS
                // between `this` and the value, so the shape is
                // `T get(ptr this, idx...)` / `void set(ptr this, idx...,
                // T value)`. Every one of those types is a separate way the ABI
                // can move under the substitution (`property [i: T]: int` moves
                // an index parameter while leaving both the storage AND the
                // indexer's own type identical), so each is compared, not just
                // the count. Checking arity alone would be the "correct
                // predicate over an incomplete population" shape this family
                // keeps producing.
                auto accessorAbiFits = [&](llvm::Function* acc, bool isSet) {
                    sema::TypeRef* mt = ctx_.importedMemberType(pimpl);
                    if (!mt) return false;
                    llvm::Type* conc = lowerTypeRef(mt);
                    if (!conc) return false;
                    llvm::FunctionType* ft = acc->getFunctionType();
                    const unsigned nIdx =
                        pimpl->isIndexer
                            ? static_cast<unsigned>(pimpl->indexerParams.size())
                            : 0u;
                    if (ft->getNumParams() != nIdx + (isSet ? 2u : 1u))
                        return false;
                    for (unsigned k = 0; k < nIdx; ++k) {
                        auto* pps = dynamic_cast<const sema::ParameterSymbol*>(
                            pimpl->indexerParams[k]);
                        sema::TypeRef* pt = pps ? pps->resolvedDeclType
                                                : nullptr;
                        llvm::Type* pc = pt ? lowerTypeRef(pt) : nullptr;
                        if (!pc || ft->getParamType(k + 1) != pc) return false;
                    }
                    if (isSet)
                        return ft->getParamType(nIdx + 1) == conc &&
                               ft->getReturnType()->isVoidTy();
                    return ft->getReturnType() == conc;
                };
                auto fill = [&](bool isSet, unsigned si) {
                    if (si >= nSlots) return;
                    // fix #2943: THE ACCESSOR SLOTS KEEP #2894's REFUSAL. The
                    // method arm above can be re-lowered under this
                    // substitution because the loader reconstructs an
                    // `ast::MethodDecl`; an imported PROPERTY has no
                    // `ast::PropertyDecl` at all (#2387), so on a layout-moving
                    // instantiation there is nothing honest to install and the
                    // only alternative — the exporter's template accessor —
                    // would read `_w` out of the `_t2` slot and return a
                    // plausible WRONG number with no crash to announce it
                    // (#2896 measured 44 where 149 was correct). Declined with
                    // its own measurement and filed; never guessed at here.
                    if (importedLayoutMoves) return;
                    if (!exporterDefinesAccessor(isSet)) return;
                    // fix #2946: `indexerItableAccessor` resolves an IMPORTED
                    // indexer to the cross-module `bz$<Class>$idxget|idxset$
                    // <arity>` stub #2414 declared — the same helper Pass D
                    // uses for a local class's interface-indexer slot, so the
                    // two paths cannot install different functions for one
                    // shape. `exporterDefinesAccessor` above has already
                    // established that `pimpl` is imported, so this resolves
                    // through the map and emits nothing.
                    llvm::Function* acc =
                        pimpl->isIndexer
                            ? indexerItableAccessor(ts, pimpl, isSet)
                            : ensurePropertyAccessorFn(ts, pimpl, isSet);
                    if (!acc || !accessorAbiFits(acc, isSet)) return;
                    // fix-forward #4952 (§28.3/§28.9, v0.307): normalize a
                    // dynamically-dispatched string getter to +1.  The
                    // local vtable/itable paths apply
                    // ensureVirtualStringGetterOwnershipThunk at their install
                    // sites (lines ~5328, ~5478, ~8662, ~8928); this
                    // buildImportedGenericVtable fill was the only one missing
                    // it, causing an over-release UAF when an imported generic
                    // class implements an interface with a non-nullable string
                    // property and the call is dispatched through the itable.
                    if (!isSet)
                        acc = ensureVirtualStringGetterOwnershipThunk(pimpl, acc,
                                           /*allowNullableResult=*/true);  // fix #5320
                    itabElems[si] = llvm::cast<llvm::Constant>(acc);
                };
                if (auto gi = ifacePropertyGetIndex_.find(ip);
                    gi != ifacePropertyGetIndex_.end())
                    fill(/*isSet=*/false, gi->second);
                if (auto si2 = ifacePropertySetIndex_.find(ip);
                    si2 != ifacePropertySetIndex_.end())
                    fill(/*isSet=*/true, si2->second);
            }
            // fix #2506's trailing owner-kind flag: an imported generic CLASS is
            // a class, so the flag is NON-NULL — its auto-property setter body
            // retains, exactly as a local class implementor's does (§23.3).
            itabElems[nSlots] = llvm::ConstantExpr::getIntToPtr(
                llvm::ConstantInt::get(llvm::Type::getInt64Ty(llvm_), 1),
                ptrTy());
            auto* itabArrTy =
                llvm::ArrayType::get(ptrTy(), itabElems.size());
            // fix #3543 (§2.8.3 rule 3, v0.286): mint-qualify the itab name
            // for the spec-instantiation path with `mangledTypeName` for BOTH
            // the class and the interface (was `tsName + "$" + iface->name` —
            // the SIMPLE names). The $specN suffix disambiguates per-module
            // instantiations but cannot disambiguate cross-module if two
            // modules both happen to hit $spec0 for the same (class, iface)
            // — qualification closes that.
            auto* itabGV = new llvm::GlobalVariable(
                *module_, itabArrTy, /*isConstant=*/true,
                llvm::GlobalValue::InternalLinkage,
                llvm::ConstantArray::get(itabArrTy, itabElems),
                "itab$" + type_identity::mangledTypeName(ts) + "$" +
                    type_identity::mangledTypeName(iface) + suffix);
            itmapElems.push_back(
                llvm::cast<llvm::Constant>(descIt->second));
            itmapElems.push_back(
                llvm::ConstantExpr::getPointerCast(itabGV, ptrTy()));
        }
    }
    // §14.1, §2.5: the built-in interfaces whose member the class answers
    // itself (BuiltinFaceDispatch.hpp). The exporter's body serves only an
    // instantiation with its layout.
    builtin_face::appendItables(
        *module_, ctx_, ts, typeArgsUnder(ts, genericSubstSemaTy_), suffix,
        [&](sema::MethodSymbol* m) -> llvm::Constant* {
            llvm::FunctionType* fty = methodFnType(m);
            CallableInfo ci;
            // SEAM-ACCESSOR: decl-PRESENCE test, did the loader rebuild a body.
            if (dynamic_cast<const ast::MethodDecl*>(m->decl) && fty &&
                callableInfo(m, ci))
                return buildSpecializedMethodFn(
                    m, ci, {fty->param_begin(), fty->param_end()});
            auto fit = methodFns_.find(m);
            return importedLayoutMoves || fit == methodFns_.end() ? nullptr
                                                                  : fit->second;
        },
        itmapElems);
    itmapElems.push_back(llvm::ConstantPointerNull::get(ptrTy()));
    auto* itmapArrTy = llvm::ArrayType::get(ptrTy(), itmapElems.size());
    // fix #3543: see the itab$ sibling comment above for the rationale. The
    // itmap is per-class and uses only the class name.
    auto* itmapGV = new llvm::GlobalVariable(
        *module_, itmapArrTy, /*isConstant=*/true,
        llvm::GlobalValue::InternalLinkage,
        llvm::ConstantArray::get(itmapArrTy, itmapElems),
        "itmap$" + type_identity::mangledTypeName(ts) + suffix);

    itmapGV = itmapWithEnumerator(ts, itmapGV);

    // --- (c) Specialized disposer ---
    // emitSpecializedDisposer builds BOTH the public Dispose (run-once flag
    // guard) AND the DisposeCore (destructor body + owned-field disposal +
    // base chain) with genericSubst_ active, so owned T fields are classified
    // by their concrete substituted type.
    llvm::Function* specDispose = emitSpecializedDisposer(ts, suffix);

    // Blocker-4 residue from foundation B: emitBaseDisposeChain looks up
    // disposerCoreFns_[base].  If `ts` is used as a base by a local class,
    // this population makes the chain work. The core fn is the second function
    // created by emitSpecializedDisposer (named bz$<T>$DisposeCore<suffix>).
    // We reach it by walking the module's function list — or, more robustly,
    // by looking it up by name.
    //
    // fix #10469 (§2.8.3 rule 3, v0.361): the lookup name MUST be minted from
    // the type's MANGLED linker name (`mangledTypeName(ts)`), the same string
    // `emitSpecializedDisposer` mints the core under — the SIMPLE name
    // (`ts->name`) let two same-named generic types share one base name, and
    // LLVM's auto-unique renamed the SECOND type's core to `…$spec0.N`. This
    // lookup then found the FIRST type's core and bound it to the SECOND
    // type's base — disposing an object of one layout with the disposer of
    // another (measured: an ASan heap-buffer-overflow, the wrong field read
    // past the end of the object).
    {
        std::string coreName = "bz$" + tsMangled + "$DisposeCore" + suffix;
        if (llvm::Function* coreFn = module_->getFunction(coreName))
            if (!disposerCoreFns_.count(ts))
                disposerCoreFns_[ts] = coreFn;
    }

    // --- (d) Virtual method slots (from methodFns_ for any imported methods
    //         that were resolved and stored by declareImportedFunctions) ---
    // `slots` and the global `gv` were bound at the top of this function (fix
    // #2943), before any body emission. `elems` is sized from the GLOBAL'S OWN
    // array type rather than from `slots.size()` a second time: the two are
    // equal by construction, and taking the size from `arrTy` makes the
    // initializer match the declared type by construction too, instead of by an
    // invariant that a future edit between the two points could break.
    std::vector<llvm::Constant*> elems(
        arrTy->getNumElements(), llvm::ConstantPointerNull::get(ptrTy()));
    elems[0] = llvm::cast<llvm::Constant>(descGV);
    elems[1] = llvm::ConstantExpr::getPointerCast(itmapGV, ptrTy());
    elems[2] = llvm::cast<llvm::Constant>(specDispose);
    // fix #2953 (§8.5 "`ToString`" / §8.3 "`Equals` and `GetHashCode`" / §12
    // "Inheritance and Dispatch" / §14.1 "Generic declarations" / §2.8.3 rule 4,
    // v0.240): the FIXED Object slots 3/4/5 are the CROSS-MODULE twin of #2947's
    // condition (e), and they held the ERASED TEMPLATE THUNK for every imported
    // generic instantiation — a thunk that calls `methodFns_[user]`, which for an
    // imported method is the ExternalLinkage declaration of the exporter's
    // `T -> i32` template body. On a layout-moving instantiation that body GEPs
    // offsets the object does not have.
    //
    // WORSE IN KIND THAN #2947, which is why it is its own fix: the single-module
    // twin SEGV'd, so it announced itself. Here the wrong offset lands inside the
    // object's own allocation and nothing faults. ALL THREE ARMS MEASURED on this
    // fix's parent — #2953 labelled `Equals`/`GetHashCode` "inferred, not probed",
    // so they were probed rather than assumed — in ONE two-module run of a
    // `GTs12<T>` with two `T`-typed fields, `_w: int := 21`, and all three
    // overrides:
    //
    //     field=21   the storage IS 21 at the composed offset
    //     s=w=0      slot 3, WRONG: "w=21" is correct
    //     eq=0       slot 4, WRONG: the body is `_w = 21`, so 1 is correct
    //     hash=23    slot 5, WRONG: the body is `_w + 23`, so 44 is correct
    //
    // `hash=23` is the sharpest of the three: not a null, not a crash, an
    // arithmetically plausible number computed from a field read as 0.
    //
    // THE THUNK IS NOT THE BROKEN PART — what had to change is what it forwards
    // TO — so the fix asks #2947's question (which is #2019's predicate) of the
    // class that DECLARES the override, `instanceLayoutDiffersFromErasedTemplate
    // (user->parent)`, and on true wraps `buildSpecializedMethodFn`'s re-lowered
    // body in a fresh `...$specN` thunk through the SAME body emitters the
    // template thunks use, so the Equals i1-coercion and the GetHashCode width
    // coercion cannot diverge between the two. False for a non-generic declarer,
    // at `T = int`, and for every generic class whose storage does not move: those
    // keep the shared thunk, byte-identical to before. A class with NO override
    // never reaches the specialization at all — its thunk is the §8.5/§8.3
    // compiler-generated default ("For classes: the type's qualified name" /
    // "Reference equality" / "Identity-based"), which reads no field and so has no
    // layout to be wrong about.
    //
    // THE SECOND GATE IS #2943's, and it is the one this cross-module twin needs
    // that #2947 did not: `dynamic_cast<const ast::MethodDecl*>(user->decl)` —
    // "the loader reconstructed a body". ModuleLoader attaches a re-parsed
    // `ast::MethodDecl` from the exported `methodBodyText` (§14.1 / #783), and
    // without one there is nothing honest to re-lower. Such a slot, and one whose
    // specialization's SIGNATURE moves under the substitution, KEEP TODAY'S
    // CONTENT rather than get a guess — the same refusal (c)/(d)/(e) make.
    //
    // The template thunk is built LAZILY (only on the keep path) because nothing
    // else in this module needs it: unlike `specializedVtableFor`, which patches a
    // shared `vt$<T>` that already holds it, a generic exports no shared vtable
    // (§2.5), so this function is its only consumer.
    //
    // Body emission here is safe because #2943 registers `gv` before it; that was
    // not true before.
    // Return a re-lowered body only when this instantiation's object layout
    // differs from the exporter's erased template and the slot ABI remains
    // stable. Shared by the fixed Object slots below and, per #2978, the
    // ordinary virtual-method slots: both need the same two gates (#2943's
    // reconstructed-body gate and #2906's signature gate).
    // fix #11040 (§2.8.3 rule 4 / §14.1, v0.366): whether the body that the
    // defining module compiled for `user`, for an `int` argument, may stand in
    // a slot of this instantiation. A method of a class that is not generic is
    // not such a body, and one with type parameters of its own has no record:
    // both keep what the slot had before.
    // Whether the body that the defining module compiled for `member` is one
    // compiled for the placeholder at all.
    auto compiledForPlaceholder = [&](const sema::MemberSymbol* member) {
        auto* method = dynamic_cast<const sema::MethodSymbol*>(member);
        return member && member->parent &&
               (!method || method->genericParams.empty()) &&
               ctx_.isImported(member->parent) &&
               !member->parent->genericParams.empty();
    };
    auto exportedBodyFitsSlot = [&](const sema::MemberSymbol* user) {
        if (!compiledForPlaceholder(user)) return true;
        return withOwnerArguments(user, [&] {
            return exportedBodyFit(*user, nullptr, /*throughASlot=*/true) ==
                   erased_body::Fit::Fits;
        });
    };
    // fix #11040 (§2.8.2 clause 2, v0.366): a slot for which there is neither
    // a body rebuilt here nor a body of the defining module that is right for
    // this instantiation. It stays null in the table and is noted, and an
    // object whose own class this is is refused where it is made
    // (refuseSlotsWithoutBody).
    std::vector<const sema::MemberSymbol*> slotsWithoutBody;
    auto refuseSlot = [&](const sema::MemberSymbol* member) {
        if (member && std::find(slotsWithoutBody.begin(), slotsWithoutBody.end(),
                                member) == slotsWithoutBody.end())
            slotsWithoutBody.push_back(member);
    };
    // `rebuiltWithAnotherSignature`: the importer has rebuilt the body, and
    // the slot cannot take it only because its signature follows the type
    // argument.
    auto layoutSpecializedSlotTarget =
        [&](sema::MethodSymbol* user,
            bool* rebuiltWithAnotherSignature = nullptr) -> llvm::Function* {
        if (!user || !user->parent) return nullptr;
        // The exporter's body serves where the layout is the placeholder's and
        // the body is right for these arguments.
        if (!instanceLayoutDiffersFromErasedTemplate(user->parent) &&
            exportedBodyFitsSlot(user))
            return nullptr;
        // SEAM-ACCESSOR: deliberate decl-PRESENCE test ("did the loader
        // reconstruct a body"), documented at :7229 above -- not a field
        // read; #3152 NEEDS-AST-shaped, not a UNIFY.
        if (!dynamic_cast<const ast::MethodDecl*>(user->decl)) return nullptr;
        auto mit = methodFns_.find(user);
        if (mit == methodFns_.end() || !mit->second) return nullptr;
        // The slot (or fixed Object-slot thunk) calls the target with its own
        // fixed arguments, so a specialization whose signature moves cannot go
        // in it.
        llvm::FunctionType* concFnTy = mit->second->getFunctionType();
        CallableInfo ci;
        if (!callableInfo(user, ci)) return nullptr;
        std::vector<llvm::Type*> paramTys(concFnTy->param_begin(),
                                          concFnTy->param_end());
        llvm::Function* specFn = buildSpecializedMethodFn(user, ci, paramTys);
        if (specFn && specFn != mit->second &&
            specFn->getFunctionType() != concFnTy && rebuiltWithAnotherSignature)
            *rebuiltWithAnotherSignature = true;
        if (!specFn || specFn == mit->second ||
            specFn->getFunctionType() != concFnTy)
            return nullptr;
        return specFn;
    };
    if (llvm::Function* t3 =
            layoutSpecializedSlotTarget(classSlotToStringImpl(ts))) {
        // The `$specN` suffix is evidence, not cosmetics (#2928's reason): LLVM
        // would otherwise uniquify the InternalLinkage name to
        // `bz$tostr$GTs12.1`, and this family's whole trail is which function
        // name appears in the faulting / mis-answering frame.
        // fix #3543 (§2.8.3 rule 3, v0.286): mint-qualify with the owning
        // class's `mangledTypeName` (was `tsName` = the simple name) so two
        // enclosing types with the same simple name (e.g. `Outer1.Ord` and
        // `Outer2.Ord`) do not emit the SAME `bz$tostr$Ord<suffix>`. The
        // shape is otherwise identical to #3536's `bz$iter$` family fix.
        auto* thunk = llvm::Function::Create(
            llvm::FunctionType::get(ptrTy(), {ptrTy()}, /*isVarArg=*/false),
            llvm::Function::InternalLinkage, "bz$tostr$" + type_identity::mangledTypeName(ts) + suffix,
            module_.get());
        emitClassToStringThunkBody(ts, thunk, t3);
        elems[kToStringSlot] = llvm::cast<llvm::Constant>(thunk);
    } else if (exportedBodyFitsSlot(classSlotToStringImpl(ts))) {
        elems[kToStringSlot] = classToStringThunk(ts);
    } else {
        refuseSlot(classSlotToStringImpl(ts));
    }
    // fix #11040 (§2.8.3 rule 4, v0.366): a slot whose body is not rebuilt and
    // whose exported body is not right for this instantiation is refused
    // (refuseSlot), here and in the slots below. The body compiled for `int`
    // would answer with a wrong value.
    // §9.6 (#946/#947/#948): fixed Equals/GetHashCode slots, same as a local
    // class vtable, so an Object-typed receiver of this specialization dispatches.
    if (llvm::Function* t4 =
            layoutSpecializedSlotTarget(classSlotEqualsImpl(ts))) {
        // fix #3543: see the bz$tostr$ sibling above.
        auto* thunk = llvm::Function::Create(
            llvm::FunctionType::get(i1(), {ptrTy(), ptrTy()},
                                    /*isVarArg=*/false),
            llvm::Function::InternalLinkage, "bz$eq$" + type_identity::mangledTypeName(ts) + suffix,
            module_.get());
        // fix #10818 (§8.3, v0.363): the member the thunk forwards to, so the
        // thunk can make §8.3's "an argument that is not a `C` ... compares
        // unequal without the body running" test itself.
        emitClassEqualsThunkBody(thunk, t4, classSlotEqualsImpl(ts), ts);
        elems[kEqualsSlot] = llvm::cast<llvm::Constant>(thunk);
    } else if (exportedBodyFitsSlot(classSlotEqualsImpl(ts))) {
        elems[kEqualsSlot] = classEqualsThunk(ts);
    } else {
        refuseSlot(classSlotEqualsImpl(ts));
    }
    if (llvm::Function* t5 =
            layoutSpecializedSlotTarget(classSlotHashCodeImpl(ts))) {
        // fix #3543: see the bz$tostr$ sibling above.
        auto* thunk = llvm::Function::Create(
            llvm::FunctionType::get(i32(), {ptrTy()}, /*isVarArg=*/false),
            llvm::Function::InternalLinkage, "bz$hash$" + type_identity::mangledTypeName(ts) + suffix,
            module_.get());
        emitClassHashCodeThunkBody(thunk, t5);
        elems[kGetHashCodeSlot] = llvm::cast<llvm::Constant>(thunk);
    } else if (exportedBodyFitsSlot(classSlotHashCodeImpl(ts))) {
        elems[kGetHashCodeSlot] = classHashCodeThunk(ts);
    } else {
        refuseSlot(classSlotHashCodeImpl(ts));
    }
    // fix #2978 (§12 / §14.1 / §2.8.3 rule 4, v0.240): an imported
    // generic's ordinary virtual-method slots had the same erased-body defect
    // as the fixed Object slots above. `emitVirtualGenericDispatch` usually
    // bypasses these slots for a layout-moving instantiation, but must abandon
    // that route when a local generic subclass has type arguments that cannot
    // be derived from the receiver's static type (#2906). Ordinary vtable
    // dispatch then reads this slot, so its content must be honest on its own.
    for (std::size_t i = 0;
         i < slots.size() && kVirtualMethodsBase + i < elems.size(); ++i) {
        const VSlot& vs = slots[i];
        if (vs.method) {
            auto mit = methodFns_.find(vs.method);
            if (mit != methodFns_.end()) {
                bool rebuiltElsewhere = false;
                llvm::Function* target =
                    layoutSpecializedSlotTarget(vs.method, &rebuiltElsewhere);
                // A body that the importer has rebuilt with a signature of
                // its own is what the importer calls wherever it dispatches
                // by itself (emitVirtualGenericDispatch). The slot keeps the
                // defining module's body, as before this fix, for a caller
                // that reads it with the defining module's signature: code
                // of the defining module, which is refused by its own record
                // when a value of the type parameter crosses the call.
                if (target || rebuiltElsewhere ||
                    exportedBodyFitsSlot(vs.method))
                    elems[kVirtualMethodsBase + i] = llvm::cast<llvm::Constant>(
                        target ? target : mit->second);
                else
                    refuseSlot(vs.method);
            } else if (compiledForPlaceholder(vs.method) &&
                       std::find(vs.method->modifiers.begin(),
                                 vs.method->modifiers.end(),
                                 "abstract") == vs.method->modifiers.end()) {
                // No function of the defining module was declared for it.
                refuseSlot(vs.method);
            }
        }
        // fix #11040 (§23.2 / §2.8.2 clause 2, v0.366): a virtual PROPERTY
        // accessor. From the body that the loader attached (#2893) it is built
        // here, as specializedVtableFor builds it for a class of this module.
        // Without a body the slot takes the exporter's own accessor (#3231) when
        // that one fits this instantiation, and is left null otherwise. The slot
        // of an indexer is left null too.
        if (vs.prop && !vs.prop->isIndexer) {
            const sema::PropertySymbol* impl =
                classPropertyByName(ts, vs.prop->name, slotAccessor(vs.isSet));
            const auto& exportedFns = vs.isSet ? importedPropSetterDirectFns_
                                               : importedPropGetterDirectFns_;
            auto exported = exportedFns.find(impl);
            llvm::Function* accessor = nullptr;
            // SEAM-ACCESSOR: a decl-PRESENCE test ("did the loader reconstruct a
            // body"), as for the methods above.
            if (impl && dynamic_cast<const ast::PropertyDecl*>(impl->decl)) {
                accessor = buildSpecializedAccessorFn(ts, impl, vs.isSet);
                if (accessor && !vs.isSet)
                    accessor = ensureVirtualStringGetterOwnershipThunk(
                        impl, accessor, /*allowNullableResult=*/true);
            } else if (impl && impl->parent == ts &&
                       exported != exportedFns.end() &&
                       exportedBodyFit(*impl) == erased_body::Fit::Fits) {
                accessor = exported->second;
            }
            if (accessor)
                elems[kVirtualMethodsBase + i] =
                    llvm::cast<llvm::Constant>(accessor);
            // SEAM-ACCESSOR: the same decl-PRESENCE test.
            else if (impl && (dynamic_cast<const ast::PropertyDecl*>(impl->decl) ||
                              exported != exportedFns.end()))
                refuseSlot(impl);
        }
        // The slot of a virtual indexer has no body from either side (#10935).
        // One that the class or an ancestor implements is refused like the
        // others; an abstract one has nothing to call.
        if (vs.prop && vs.prop->isIndexer) {
            const sema::PropertySymbol* impl = nullptr;
            for (const sema::TypeSymbol* t = ts; t && !impl;
                 t = symbol_queries::baseClassOf(t))
                for (const sema::Symbol* m : t->members) {
                    auto* p = dynamic_cast<const sema::PropertySymbol*>(m);
                    if (p && p->isIndexer &&
                        p->indexerParams.size() == vs.prop->indexerParams.size() &&
                        std::find(p->modifiers.begin(), p->modifiers.end(),
                                  "abstract") == p->modifiers.end()) {
                        impl = p;
                        break;
                    }
                }
            if (impl && ctx_.isImported(impl)) refuseSlot(impl);
        }
    }

    // fix #2943: finalize the initializer of the global registered at the top of
    // this function (see there for why it is created early). The array type is
    // the same one it was created with — `slots` has not moved.
    gv->setInitializer(llvm::ConstantArray::get(arrTy, elems));
    if (!slotsWithoutBody.empty())
        importedVtableSlotsWithoutBody_[gv] = std::move(slotsWithoutBody);
    return refuseSlotsWithoutBody(gv);
}

// §28.5 / §14 / #1143 / #1240: the per-instantiation vtable to install in a
// freshly-constructed instance of the active monomorphization of `ts`, in
// place of the shared `vt$<T>`. Specialized when:
//
// (a) The class has an owned type-parameter field: the shared (type-erased)
//     disposer cannot classify the owned field — a per-instantiation Dispose
//     (slot 2) must use the concrete substituted type. This is the §28.5 case.
//
// (b) The class implements an interface and either:
//     (b1) an interface method has a class-typed return or param (T bound to a
//          reference type): the shared itable stores the i32-placeholder template
//          function which truncates the pointer to 32 bits (SIGSEGV on any
//          vtable access through the returned value). §12/§13/§14 (#1143).
//     (b2) the concrete struct layout differs from the template layout — any
//          field's LLVM type changes under the substitution (e.g. T→ptr vs
//          T→i32): template methods have GEP indices compiled against the
//          template struct, so they land at the wrong byte offsets in the
//          concrete object's memory even when the method's own signature
//          doesn't involve T at all. §12/§14 (#1240).
//
// (c) fix #2906 (§14.1 / §12 / §12.1 / §12.7 / §2.8.3 rule 4, v0.240): a
//     VIRTUAL METHOD slot
//     whose implementation is declared on a class whose instance-storage layout
//     under this substitution differs from its erased template's. Same question
//     (b2) asks about the itable and #2019 asks about the base disposer, asked
//     for the ORDINARY vtable slots — where nobody was asking it, so every
//     per-instantiation vtable still pointed its virtual slots at the shared
//     `bz$<Class>$<M>` template. §12.1 makes `virtual` the ONLY difference
//     between a shape #2896's call-site machinery repairs and one it cannot
//     reach at all (`class D2<U> : GBase<string>` dispatched through the base:
//     the candidate's own argument is not derivable from the receiver's static
//     type, and the reachable instantiation set is not statically enumerable).
//
// Falls back to the shared vtable when no condition holds. Cached per
// (class, spec-field-type vector) so each distinct instantiation builds once.
llvm::GlobalVariable* Emitter::specializedVtableFor(const sema::TypeSymbol* ts) {
    llvm::GlobalVariable* shared = vtableOf(ts);
    if (!shared || genericSubst_.empty()) return shared;

    // #1843 (§12.7/§12.9): a constructed generic instantiation needs its OWN
    // runtime descriptor (vtable slot 0) so `x is Box<int>` distinguishes it
    // from `Box<string>`.  Derive the concrete type arguments from the active
    // substitution (genericSubstSemaTy_, set up by lowerNew), mirroring the
    // static-field per-instantiation Path A (§22.12/#536).  A null/unresolved
    // arg leaves instDesc == the shared descriptor and no descriptor
    // specialization is forced.
    llvm::GlobalVariable* instDesc = nullptr;
    {
        std::vector<const sema::TypeRef*> args;
        args.reserve(ts->genericParams.size());
        for (const sema::Symbol* gp : ts->genericParams) {
            auto it = genericSubstSemaTy_.find(gp->name);
            args.push_back(it != genericSubstSemaTy_.end() ? it->second
                                                           : nullptr);
        }
        if (!args.empty()) {
            llvm::GlobalVariable* pid = instanceDescriptorFor(ts, args);
            auto dit = descArray_.find(ts);
            llvm::GlobalVariable* sharedDesc =
                dit != descArray_.end() ? dit->second : nullptr;
            if (pid && pid != sharedDesc) instDesc = pid;
        }
    }
    bool needsSpecDescriptor = instDesc != nullptr;

    // #1240 (§12/§14): detect when the concrete struct layout under the active
    // genericSubst_ differs from the template layout (built with T→i32 erasing).
    // structs_[ts] is the template struct created without a substitution active;
    // classStruct(ts) with genericSubst_ active returns the concrete specialised
    // struct. If they are different struct types, at least one field's LLVM type
    // changed — every itable method slot must be re-emitted so its body uses GEP
    // offsets against the correct (concrete) struct type, not the template struct.
    bool layoutDiffers = false;
    {
        auto sit = structs_.find(ts);
        if (sit != structs_.end() && classStruct(ts) != sit->second)
            layoutDiffers = true;
    }

    // #1247 (§28.3/§28.4): a generic class whose user-defined destructor body
    // references instantiation-dependent symbols (e.g. a static field of
    // GBox<T>: `GBox<T>._m := GBox<T>._m - 1`) must also get a specialized
    // disposer.  The shared type-erased disposer runs WITHOUT an active
    // genericSubst_, so staticFieldGlobal() resolves the access to the
    // TEMPLATE-LEVEL global (bz$GBox$_m) instead of the per-instantiation one
    // (bz$GBox$int$_m).  Emitting a specialized disposer (with genericSubst_
    // active) ensures the correct per-instantiation symbol is referenced.
    //
    // fix #2873 (§28.4 / §28.5 / §14.1, v0.240): `|| layoutDiffers` is the third
    // clause, and it is the SAME question #1240 asks for the itable and #2019
    // asks for the BASE core in emitBaseDisposeChain — "was the compiled body
    // emitted against the struct this object actually has?" — asked for the
    // class's OWN disposer, where nobody was asking it. `structs_[ts]` is the
    // T→i32 placeholder struct the shared `bz$<T>$DisposeCore` was emitted
    // against; when the instantiation's struct is a different llvm::StructType,
    // every GEP in that shared body lands at the wrong BYTE offset (the field
    // INDEX is unchanged — only the widths before it move), so the disposer
    // reads a managed field out of a neighbouring slot. Measured on
    // `G<T> { v: T; i: int := 41; s: string := "hi" }` at T = string: the
    // template is {ptr, i8, i32, i32, ptr} (s at byte 24) and the instantiation
    // is {ptr, i8, ptr, i32, ptr} (s at byte 32), so bz_string_release was
    // handed the i32 41 and SEGV'd on scope exit. With an `owned` field in that
    // position the same off-by-one-slot read finds the (null) T slot instead,
    // the null guard skips it, and the owned field is SILENTLY NEVER DISPOSED —
    // a §28.4-violating leak with no diagnostic at any severity.
    //
    // Note the two existing clauses do NOT subsume this one and it does not
    // subsume them: `owned _f: T` at T = int leaves the layout bit-identical to
    // the placeholder yet still needs classification (clause 1), a destructor
    // body needs the per-instantiation statics whatever the layout (clause 2),
    // and this class's fields can all be concretely typed (`owned cell: Cell`)
    // — nothing owned or user-written about it — while a preceding `v: T`
    // moves them. Conversely, when the layouts agree the shared disposer is
    // exactly right, which is why `T = int` costs nothing here.
    bool needsSpecDispose = classHasOwnedTypeParamField(ts)
                         || findDestructor(ts) != nullptr
                         || layoutDiffers;

    // Condition (b): scan the class's interfaces for any method whose concrete
    // function type (under the active genericSubst_) differs from the compiled
    // template function's type, OR when the struct layout itself changed (#1240).
    bool needsSpecItable = false;
    {
        std::vector<const sema::TypeSymbol*> supers;
        collectTypeAndBases(ts, supers);
        for (const sema::TypeSymbol* iface : supers) {
            if (iface->kind != ast::TypeDeclKind::Interface) continue;
            // #1240: if the struct layout changed, every itable slot needs
            // re-emitting — trigger rebuild on the first interface we find.
            if (layoutDiffers) { needsSpecItable = true; break; }
            for (sema::Symbol* m : iface->members) {
                auto* im = dynamic_cast<sema::MethodSymbol*>(m);
                if (!im || symbol_queries::isStaticMethod(im)) continue;
                sema::MethodSymbol* impl = witnesses_->findInterfaceImpl(ts, im);
                if (!impl) continue;
                auto mit = methodFns_.find(impl);
                if (mit == methodFns_.end()) continue;
                llvm::FunctionType* concFnTy = methodFnType(impl);
                if (concFnTy && concFnTy != mit->second->getFunctionType()) {
                    needsSpecItable = true;
                    break;
                }
            }
            if (needsSpecItable) break;
        }
    }

    // §14.1: and for a class that answers a member of a built-in interface
    // itself (BuiltinFaceDispatch.hpp): the member is compiled for the
    // instantiation.
    if (builtin_face::listsAny(ts)) needsSpecItable = true;

    // fix #2928: (b) is ALSO required when an interface PROPERTY / INDEXER
    // accessor slot holds an accessor compiled against a layout this
    // instantiation's objects do not have — the itable rebuild below is the only
    // place those slots are patched, and #1240's `layoutDiffers` trigger asks
    // about `ts`'s own struct (which is absent from `structs_` for a class whose
    // template struct was never built). Asking the accessor's own question here
    // means the rebuild cannot be missed because the trigger was measured on a
    // different class than the one whose body is in the slot.
    if (!needsSpecItable) {
        std::vector<const sema::TypeSymbol*> supers;
        collectTypeAndBases(ts, supers);
        for (const sema::TypeSymbol* iface : supers) {
            if (iface->kind != ast::TypeDeclKind::Interface) continue;
            for (sema::Symbol* m : iface->members) {
                auto* ip = dynamic_cast<sema::PropertySymbol*>(m);
                if (!ip) continue;
                const sema::PropertySymbol* pimpl =
                    ip->isIndexer ? classIndexerImplementing(ts, ip)
                                  : classPropertyByName(ts, ip->name);
                if (!pimpl || !pimpl->parent) continue;
                // fix #5343 (§14.1 / §23.2, v0.313): per #4966's reasoning for
                // vtable slots, `instanceLayoutDiffersFromErasedTemplate` is not
                // the right guard here.  A generic class whose INSTANCE storage
                // is layout-equal across substitutions can still have a generic
                // accessor whose body is NOT — `Rec: T` reads `T`-typed storage,
                // so a `BoxM<int>` itable slot that points to the T->i32
                // template body is just as broken as a vtable slot with that
                // body.  Every interface property slot of a generic class that
                // overrides a generic ancestor needs re-lowering under the active
                // substitution; the signature-ABI guard (concFnTy comparison) is
                // the one that stays.
                needsSpecItable = true;
                break;
            }
            if (needsSpecItable) break;
        }
    }

    // fix #2906 (§14.1 "Generic declarations" / §12 "Inheritance and Dispatch" /
    // §12.1 "Members are non-virtual by default" / §12.7 "Type tests: `is`, `is
    // not`, `as`" / §2.8.3 rule 4, v0.240): condition (c) — a VIRTUAL METHOD
    // slot whose compiled body was emitted against a layout this instantiation's
    // objects do not have. Slots 0/1/2 (descriptor, itmap, Dispose) were the only ones this
    // function ever patched, so `vt$D2$spec0` still pointed its `Show` slot at
    // `bz$H.D2$Show` — the erased `T -> i32` TEMPLATE — and ordinary vtable
    // dispatch through it GEP'd the placeholder offsets: `SEGV on unknown address
    // 0xc ... in bz$H.D2$Show` for `class D2<U> : GBase<string>` reached through
    // a `GBase<string>`-typed variable, on legal single-module code with no
    // diagnostic at any severity.
    //
    // This is the shape #2896's CALL-SITE machinery deliberately refuses:
    // `deriveDescendantGenericSubst` cannot invert `D2<U> : GBase<string>` (a
    // `GBase<string>` really can hold a `D2<int>` and a `D2<double>` at once), so
    // `emitVirtualGenericDispatch` abandons the dispatch and control falls
    // through to exactly this vtable. Nothing at a call site can close it — the
    // set of instantiations reachable there is not statically enumerable — so the
    // body has to be right in the SLOT.
    //
    // fix #4966 (§22.12 / §14.1 / §2.8.3 rule 4, v0.307; #4950 sibling):
    // #4950 (f13bde4f) closed the itable twin. The vtable twin — condition (c)
    // here — was missed because #2019's `instanceLayoutDiffersFromErasedTemplate`
    // predicate, which was the gate under the original #2906 fix, asks about
    // INSTANCE storage: B<T> has no instance fields, every LLVM struct layout
    // agrees, and the predicate is therefore false. The defect is not in the
    // LAYOUT — it is in the BODY. `D<T>: B<T>`'s override reads
    // `B<T>._c` (a STATIC field whose global name is `bz$M.B$_c` and is
    // re-emitted under the active substitution at `bz$M.B$T$_c`); the
    // ERASED body GEPs the per-instantiation cell for `T -> i32`, but every
    // dispatch through `B<T>`'s vtable reaches it. Layout-equal does not mean
    // body-equal.
    //
    // The predicate is removed. Every inherited virtual-method slot of the
    // generic class that still holds the generic ancestor's ERASED template
    // body is now re-lowered under the active substitution. The signature-ABI
    // guard below (`concFnTy == mit->second->getFunctionType()`) stays — a
    // specialization whose signature MOVES under the substitution
    // (`virtual method Get(): T`) cannot go in a fixed-ABI slot, and the
    // indirect call at the receiver's static method type would mistype it.
    // Non-generic declarers and storage-equal generics keep the shared slot
    // because `declareVtables` lowers against the SAME concrete type, so the
    // `sharedInitPeek->getAggregateElement(slot) != mit->second` check below
    // already gates them out.
    std::vector<std::pair<unsigned, sema::MethodSymbol*>> virtualSlotsToSpec;
    {
        auto vmIt = vtableMethods_.find(ts);
        auto* sharedInitPeek =
            llvm::dyn_cast<llvm::ConstantArray>(shared->getInitializer());
        unsigned nElems =
            sharedInitPeek
                ? llvm::cast<llvm::ArrayType>(shared->getValueType())
                      ->getNumElements()
                : 0u;
        if (vmIt != vtableMethods_.end() && sharedInitPeek) {
            for (std::size_t i = 0; i < vmIt->second.size(); ++i) {
                sema::MethodSymbol* impl = vmIt->second[i].method;
                // A virtual PROPERTY/indexer accessor slot carries no
                // MethodSymbol; its accessor body has the same exposure and is
                // filed separately rather than guessed at here.
                if (!impl || !impl->parent) continue;
                // fix #5214 (§12.1 / §14.1 / §2.8.3 rule 4, v0.313): a body
                // declared on a class with NO type parameter anywhere on its
                // chain reads no instantiation-dependent layout or static
                // cell, so re-lowering it under this substitution yields the
                // same code — the "non-generic declarers keep the shared
                // slot" note above, now enforced before the identity peek.
                // The slot keeps the declarer's exported function, so its
                // identity is the same in every module;
                // emitVirtualGenericDispatch's later-module-override guard
                // compares exactly that identity (a generic importer
                // subclass of a library class, `GenPlain<string>: GA`, must
                // present `bz$GA$VB` in the slot, not a module-local copy).
                {
                    bool genericChain = false;
                    for (const sema::TypeSymbol* t = impl->parent; t;
                         t = symbol_queries::baseClassOf(t))
                        if (!t->genericParams.empty()) {
                            genericChain = true;
                            break;
                        }
                    if (!genericChain) continue;
                }
                unsigned slot =
                    kVirtualMethodsBase + static_cast<unsigned>(i);
                if (slot >= nElems) continue;
                auto mit = methodFns_.find(impl);
                if (mit == methodFns_.end() || !mit->second) continue;
                // Only a slot that still holds the SHARED template body is ours
                // to replace.
                if (sharedInitPeek->getAggregateElement(slot) !=
                    llvm::cast<llvm::Constant>(mit->second))
                    continue;
                // The slot's ABI is fixed by the receiver's static method type at
                // every call site, so a specialization whose signature MOVES
                // under the substitution (`virtual method Get(): T`) cannot go in
                // it. Refuse — leaving today's path — rather than install a
                // function the indirect call would mistype.
                llvm::FunctionType* concFnTy = methodFnType(impl);
                if (!concFnTy || concFnTy != mit->second->getFunctionType())
                    continue;
                virtualSlotsToSpec.push_back({slot, impl});
            }
        }
    }
    const bool needsSpecVirtuals = !virtualSlotsToSpec.empty();

    // fix #2928 (§14.1 "Generic declarations" / §12 "Inheritance and Dispatch" /
    // §12.1 "Members are non-virtual by default" / §23 "Properties and
    // Indexers" / §2.8.3 rule 4, v0.240): condition (d) — the same defect as
    // (c), ONE MEMBER KIND OVER. A virtual PROPERTY or INDEXER accessor slot
    // carries no `sema::MethodSymbol`, so (c)'s loop skips it and the slot kept
    // pointing at the accessor `declareVtables` emitted against the ERASED
    // `T -> i32` template: `SEGV on unknown address 0xc ... in
    // bz$D2$Score$propget` for `class D2<U> : GBase<string>` read through a
    // `GBase<string>`-typed variable. The SETTER twin is worse than a fault — it
    // is a wrong-offset WRITE, measured to overwrite the neighbouring `owned`
    // field's pointer and then SEGV inside the disposer (§28.4/§28.5), so the
    // corruption surfaces nowhere near the accessor.
    //
    // fix #4984 (§14.1 / §23 / §2.8.3 rule 4, v0.307; #4966 sibling):
    // #4966 (cb405b15) closed the (c) twin by removing the
    // `instanceLayoutDiffersFromErasedTemplate` gate from the VIRTUAL METHOD
    // slot loop. The same predicate here had the same blind spot: B<T> has no
    // instance fields, every LLVM struct layout agrees, the predicate is
    // therefore false, but the accessor's body still reads `B<T>._c` — a STATIC
    // field whose global name is `bz$M.B$_c` (placeholder) and is re-emitted
    // under the active substitution at `bz$M.B$T$_c` — and the ERASED body
    // GEPs the per-instantiation cell for `T -> i32` rather than the cell for
    // the receiver's actual T. Measured on a `class D<T>: B<T>` overriding a
    // virtual `property Val: int` whose setter writes `B<T>._c := value + 1`,
    // at T = int: the vtable's erased accessor wrote `bz$M.B$_c` (the
    // placeholder cell) while `B<int>._c` reads `bz$M.B$int$_c` (a different
    // cell) and printed 0 instead of the expected 21. The defect is not in
    // the LAYOUT — it is in the BODY. Layout-equal does not mean body-equal.
    //
    // The predicate is removed. Every inherited virtual-property / indexer
    // accessor slot of the GENERIC class that still holds the ERASED template
    // accessor is now re-lowered under the active substitution. The
    // signature-ABI guard below (`specFn->getFunctionType() != canon->getFunctionType()`)
    // stays — a specialization whose signature MOVES under the substitution
    // (`virtual property Item: T`) cannot go in the fixed-ABI slot, and the
    // indirect call at the receiver's static property type would mistype it.
    // Non-generic declarers and storage-equal generics keep the shared slot
    // because `declareVtables` lowers against the SAME concrete type, so the
    // `sharedInitPeek->getAggregateElement(slot) != installedCanon` check
    // above already gates them out.
    //
    // Collection is deliberately SIDE-EFFECT-FREE (map lookups and the pure
    // layout predicate only): every body emission must happen AFTER the vtable
    // global is registered below, for the re-entrancy reason #2906 records.
    struct AccessorSlotSpec {
        unsigned slot;
        sema::PropertySymbol* impl;
        bool isSet;
    };
    std::vector<AccessorSlotSpec> accessorSlotsToSpec;
    {
        auto vmIt = vtableMethods_.find(ts);
        auto* sharedInitPeek =
            llvm::dyn_cast<llvm::ConstantArray>(shared->getInitializer());
        unsigned nElems =
            sharedInitPeek
                ? llvm::cast<llvm::ArrayType>(shared->getValueType())
                      ->getNumElements()
                : 0u;
        if (vmIt != vtableMethods_.end() && sharedInitPeek) {
            for (std::size_t i = 0; i < vmIt->second.size(); ++i) {
                const VSlot& vs = vmIt->second[i];
                if (vs.method || !vs.prop) continue;
                unsigned slot = kVirtualMethodsBase + static_cast<unsigned>(i);
                if (slot >= nElems) continue;
                // Resolve the most-derived implementation exactly as buildVtable
                // does, so this asks about the accessor that IS in the slot.
                sema::PropertySymbol* impl =
                    vs.prop->isIndexer
                        ? classIndexerMatching(ts, vs.prop,
                                               slotAccessor(vs.isSet))
                        : classPropertyByName(ts, vs.prop->name,
                                              slotAccessor(vs.isSet));
                if (!impl || !impl->parent) continue;
                llvm::Function* canon =
                    templateAccessorFn(impl, vs.isSet);
                if (!canon) continue;
                // fix #4952 (§4.6/§28.3/§28.9, v0.307): the shared vtable's
                // slot may itself hold the ownership-normalizing thunk over
                // `canon` rather than `canon` directly (the vtable getter-fill
                // in the (b)/(d) loop above installs it for a non-nullable
                // `string` property getter) — reconstruct that exact value
                // before the "still holds the shared TEMPLATE accessor" guard,
                // same as the itable twins of this loop. Getter-only.
                llvm::Function* installedCanon =
                    (!vs.isSet && !impl->isIndexer)
                        ? ensureVirtualStringGetterOwnershipThunk(impl, canon,
                                         /*allowNullableResult=*/true)  // fix #5320
                        : canon;
                // Only a slot that still holds the shared TEMPLATE accessor is
                // ours to replace (the #2906 guard, verbatim in intent).
                if (sharedInitPeek->getAggregateElement(slot) !=
                    llvm::cast<llvm::Constant>(installedCanon))
                    continue;
                // fix #4984 (§14.1 / §23 / §2.8.3 rule 4, v0.307): removed the
                // `instanceLayoutDiffersFromErasedTemplate(impl->parent)`
                // predicate. See the block comment above for the rationale —
                // the layout predicate has the same blind spot #4966 closed
                // for (c): the accessor's body can depend on `T` (e.g. via a
                // per-instantiation static `B<T>._c`) without the instance
                // layout moving.
                accessorSlotsToSpec.push_back({slot, impl, vs.isSet});
            }
        }
    }
    const bool needsSpecAccessors = !accessorSlotsToSpec.empty();

    // fix #2947 (§8.5 "ToString" / §8.3 "`Equals` and `GetHashCode`" / §12
    // "Inheritance and Dispatch" / §14.1 "Generic declarations" / §2.8.3 rule 4,
    // v0.240): condition (e) — the FIXED Object slots 3/4/5. (c) closed the
    // virtual METHOD slots and (d) the virtual PROPERTY/INDEXER accessor slots;
    // these three were the last members of the family still copied through
    // verbatim from the shared vtable. Each holds a thunk that calls
    // `methodFns_[user]` — the ERASED `T -> i32` TEMPLATE body — non-virtually,
    // so a per-instantiation vtable whose objects have the COMPOSED layout still
    // GEP'd the placeholder offsets. All three arms MEASURED on the fix's
    // parent, none inferred:
    //
    //     SEGV @0x0c in bz$H.GBase$ToString      <- bz$tostr$GBase   (slot 3)
    //     SEGV @0x0c in bz$H3.GBase$Equals       <- bz$eq$GBase      (slot 4)
    //     SEGV @0x0c in bz$H2.GBase$GetHashCode  <- bz$hash$GBase    (slot 5)
    //
    // THIS SLOT PREFIX IS NOT A NICHE PATH, which is why it is worth its own
    // condition: §8.5 — "`ToString` is invoked implicitly inside string
    // interpolation (§18.5) via virtual dispatch" — puts slot 3 on the path of
    // every `Object`-typed `.ToString()` AND of an interpolation hole that
    // dispatches, with no explicit call in the source; §8.3's
    // `Equals`/`GetHashCode` are what a hashed collection dispatches to on a
    // key. (MEASURED CORRECTION to #2947's own text, which claims "every string
    // interpolation of a class-typed value": a CONCRETE-typed hole resolves the
    // override statically and emits a direct call, so it never reads this slot
    // and was already correct. The test file pins both arms.)
    //
    // fix #4985: drop the `instanceLayoutDiffersFromErasedTemplate(user->parent)`
    // gate. The blind spot this predicate has on (c) and (d) — layout-equal
    // does not mean body-equal — is the same blind spot here. The thunk
    // forwards to `methodFns_[user]` — the ERASED template body — non-virtually,
    // and that body reads per-instantiation statics (`B<T>._c`) by their
    // substitution-specific global name. A generic class with no instance
    // fields has the predicate false on every specialization, so the thunk
    // stayed pinned to the erased body and observed the placeholder cell.
    // Measured on `class D<T>: B<T>` overriding `ToString(): string` to
    // `$"<D{B<T>._c}>"` at T = int: every print was `<D0>` pre-fix because the
    // erased thunk GEP'd `bz$M.B$_c` (the placeholder), `<D10>`/`<D20>`
    // post-fix because the per-inst thunk reads `bz$M.B$int$_c`. Sibling to
    // #4966 (cb405b15) for (c) and #4984 (8a00c084) for (d); same predicate,
    // same gate, same defect, three sites. The signature-ABI guard below
    // (`concFnTy != mit->second->getFunctionType()`) stays — a specialization
    // whose signature MOVES under the substitution cannot be forwarded to from
    // the thunk's fixed-argument call site.
    //
    // (THE QUESTION IS (c)'s PROPERTY, asked about the class that DECLARES the
    // user override — `instanceLayoutDiffersFromErasedTemplate(user->parent)` —
    // because that is the class whose `classStruct` the forwarded-to body GEPs.
    // False for a non-generic declarer, at `T = int`, and for every generic
    // class whose storage sequence does not move; all of those keep the shared
    // thunk with no behaviour change. A class with NO user override never
    // reaches here at all: its thunk is the §8.5/§8.3 compiler-generated default
    // (§8.5's "the type's qualified name"; §8.3's "Reference equality" and
    // "Identity-based" hash), which reads no field and
    // therefore has no layout to be wrong about.)
    //
    // Collection is deliberately SIDE-EFFECT-FREE (map lookups and pure
    // predicates), for #2906's reason: nothing may emit a body before the
    // specialized vtable global is registered below.
    struct ObjectSlotSpec {
        unsigned slot;
        sema::MethodSymbol* user;
    };
    std::vector<ObjectSlotSpec> objectSlotsToSpec;
    {
        auto* sharedInitPeek =
            llvm::dyn_cast<llvm::ConstantArray>(shared->getInitializer());
        unsigned nElems =
            sharedInitPeek
                ? llvm::cast<llvm::ArrayType>(shared->getValueType())
                      ->getNumElements()
                : 0u;
        auto consider =
            [&](unsigned slot,
                const std::unordered_map<const sema::TypeSymbol*,
                                         llvm::Function*>& templateThunks,
                sema::MethodSymbol* user) {
                if (!sharedInitPeek || slot >= nElems) return;
                if (!user || !user->parent) return;
                // Only a slot that still holds the shared TEMPLATE thunk is ours
                // to replace (the #2906/#2928 guard). A PURE lookup — the thunk
                // builders are body emissions and must not run here.
                auto tit = templateThunks.find(ts);
                if (tit == templateThunks.end() || !tit->second) return;
                if (sharedInitPeek->getAggregateElement(slot) !=
                    llvm::cast<llvm::Constant>(tit->second))
                    return;
                auto mit = methodFns_.find(user);
                if (mit == methodFns_.end() || !mit->second) return;
                // fix #4985 (§8.5 / §8.3 / §14.1 / §2.8.3 rule 4, v0.307):
                // removed the `instanceLayoutDiffersFromErasedTemplate` gate.
                // See the block comment above for the rationale — the layout
                // predicate has the same blind spot #4966 closed for (c) and
                // #4984 closed for (d): the thunk's forwarded-to body can
                // depend on `T` (e.g. via a per-instantiation static
                // `B<T>._c`) without the instance layout moving.
                // The thunk calls the user body with the slot's own fixed
                // arguments, so a specialization whose SIGNATURE moves under the
                // substitution cannot be forwarded to. Refuse — keeping today's
                // content — rather than emit a mistyped call (#2906's guard).
                llvm::FunctionType* concFnTy = methodFnType(user);
                if (!concFnTy || concFnTy != mit->second->getFunctionType())
                    return;
                objectSlotsToSpec.push_back({slot, user});
            };
        consider(kToStringSlot, classToStringFns_, classSlotToStringImpl(ts));
        consider(kEqualsSlot, classEqualsFns_, classSlotEqualsImpl(ts));
        consider(kGetHashCodeSlot, classHashCodeFns_, classSlotHashCodeImpl(ts));
    }
    const bool needsSpecObjectSlots = !objectSlotsToSpec.empty();

    // Per §29.2 / §14.1: an enumerator's `MoveNext` and `Current` run at the
    // instantiation, and the itmap names them. Per §29.1 it names a source's
    // `GetEnumerator` too.
    const auto [moveNext, current] = enumeratorMembers(ts);
    const bool enumerates = (moveNext && current) ||
                            witnesses_->getEnumeratorOf(ts, /*orAbstract=*/true);
    const bool needsSpecEnumerator = !ts->genericParams.empty() && enumerates &&
                                     bindsTypeParamsOf(ts);

    if (!needsSpecDispose && !needsSpecItable && !needsSpecDescriptor &&
        !needsSpecVirtuals && !needsSpecAccessors && !needsSpecObjectSlots &&
        !needsSpecEnumerator)
        return shared;

    // #1843: when the instantiation needs a per-monomorphization descriptor,
    // cache by the descriptor global (unique per type-argument identity) — the
    // layout key below conflates Box<string> and Box<Dog> (both `ptr`), but they
    // must carry DISTINCT slot-0 descriptors.  Otherwise keep the layout key.
    if (needsSpecDescriptor) {
        auto& m = specVtablesByDesc_[ts];
        auto it = m.find(instDesc);
        if (it != m.end()) return it->second;
    }

    // Key by the spec field types so Box<Elem> and Box<int> get distinct vtables.
    std::vector<const sema::Symbol*> storage;
    collectInstanceStorage(ts, storage);
    std::vector<llvm::Type*> specFieldTys;
    specFieldTys.push_back(ptrTy());
    specFieldTys.push_back(disposedFlagTy());
    for (const sema::Symbol* m : storage)
        specFieldTys.push_back(storageType(m));

    auto& specMap = specializedVtables_[ts];
    if (!needsSpecDescriptor) {
        auto sit = specMap.find(specFieldTys);
        if (sit != specMap.end()) return sit->second;
    }

    std::string suffix = "$spec" + std::to_string(
        specMap.size() + specVtablesByDesc_[ts].size());

    // fix #2906 (§14.1 / §12 / §2.8.3 rule 4, v0.240): CREATE AND REGISTER THE
    // GLOBAL
    // BEFORE EMITTING ANY SPECIALIZED BODY. Every specialized piece below —
    // the disposer, the itable slots, and now the virtual-method slots — is a
    // full body emission that can re-enter this function for the SAME
    // instantiation (a destructor or a `virtual method Clone()` that runs
    // `new Self<T>()`), and the cache was only written on the way out. That
    // re-entry used to miss and build a SECOND vtable for one instantiation, so
    // objects minted inside such a body carried a different global from objects
    // minted outside it. Registering first makes the re-entry find this one; the
    // initializer starts as a faithful clone of the shared vtable (already
    // correct for every slot nothing below patches) and is finalized at the end.
    auto* arrTy = llvm::cast<llvm::ArrayType>(shared->getValueType());
    auto* sharedInit = llvm::cast<llvm::ConstantArray>(shared->getInitializer());
    std::vector<llvm::Constant*> elems;
    elems.reserve(arrTy->getNumElements());
    for (unsigned i = 0; i < arrTy->getNumElements(); ++i)
        elems.push_back(sharedInit->getAggregateElement(i));
    if (instDesc)
        elems[0] = instDesc;  // #1843: slot 0 = per-monomorphization descriptor
    // fix #10469 (§2.8.3 rule 3, v0.361): mint-qualify the specialized vtable
    // name with the owning type's MANGLED linker name (`mangledTypeName(ts)`),
    // the same identity the OTHER specialized families now carry. The SIMPLE
    // name (`ts->name`) let two same-named generic types (`Outer1.Box<T>` and
    // `Outer2.Box<T>`) mint the SAME `vt$Box$spec0`, with LLVM's auto-unique
    // suffix (`.3`) the only thing keeping them apart.
    auto* gv = new llvm::GlobalVariable(
        *module_, arrTy, /*isConstant=*/true,
        llvm::GlobalValue::InternalLinkage,
        llvm::ConstantArray::get(arrTy, elems),
        "vt$" + type_identity::mangledTypeName(ts) + suffix);
    // §8.6 #417: a specialized vtable is a word-0 vtable an object can carry, so
    // register it in the string discriminator's whitelist (bz$vtable$table) —
    // otherwise bz_obj_is_string misreads such an instance as a string and
    // `is`/`as` on it silently fails (#1843). finalizeVtableTable emits the table
    // after this push.
    allVtables_.push_back(gv);
    if (needsSpecDescriptor) specVtablesByDesc_[ts][instDesc] = gv;
    else specMap[specFieldTys] = gv;

    // (a) Specialized disposer — only when the class has an owned T field.
    llvm::Function* specDispose = nullptr;
    if (needsSpecDispose)
        specDispose = emitSpecializedDisposer(ts, suffix);

    // (b) Specialized itable(s) + itmap — only when interface method types differ.
    // per §12/§13/§14 (#1143): for each interface the class implements, take the
    // existing itable (already has correct event/property slots from Pass D) and
    // replace each method slot whose concrete type differs from the template with
    // a buildSpecializedMethodFn result under the active genericSubst_.
    llvm::GlobalVariable* specItmapGV = nullptr;
    if (needsSpecItable) {
        // fix-forward of 45a0ae805 (#10815; §11.2 rule 1, v0.363): per
        // parameter, whether the implementation DECLARES a nullable value type
        // (`x: int?`) — the only shape buildItableSlotAbiBridge may box. Read
        // from the declaration, never the substitution, exactly as
        // ensureNullableWideningThunk reads it: a bare `T` at `T := int?`
        // is the §14.1 erasure mismatch, not a §11.2 widening.
        auto implDeclaresNullableParams =
            [this](const sema::MethodSymbol* impl) {
                return itableImplDeclaresNullable(
                    ctx_, impl,
                    [this](const sema::TypeRef* t) {
                        return isNullableValueTy(t);
                    });
            };
        std::vector<const sema::TypeSymbol*> supers;
        collectTypeAndBases(ts, supers);
        std::vector<llvm::Constant*> newItmapElems;
        for (const sema::TypeSymbol* iface : supers) {
            if (iface->kind != ast::TypeDeclKind::Interface) continue;
            std::vector<sema::MethodSymbol*> ifaceMethods;
            for (sema::Symbol* m : iface->members) {
                auto* ms = dynamic_cast<sema::MethodSymbol*>(m);
                if (ms && !symbol_queries::isStaticMethod(ms)) ifaceMethods.push_back(ms);
            }
            auto itabIt = itables_.find({ts, iface});
            if (itabIt == itables_.end()) continue;
            llvm::GlobalVariable* existingItab = itabIt->second;
            auto* existingInit =
                llvm::cast<llvm::ConstantArray>(existingItab->getInitializer());
            unsigned numSlots = existingInit->getType()->getNumElements();
            std::vector<llvm::Constant*> newItabElems;
            newItabElems.reserve(numSlots);
            // fix #2506: numSlots INCLUDES the trailing owner-kind flag the
            // source class itable appended, so the slot-by-slot copy below
            // carries that non-null (CLASS-backed) flag forward unchanged — a
            // specialized generic CLASS is still a class, and its setter still
            // retains. The method-override loop rewrites only method indices,
            // leaving the flag word (the last element) untouched.
            for (unsigned i = 0; i < numSlots; ++i)
                newItabElems.push_back(existingInit->getAggregateElement(i));
            for (unsigned mi = 0; mi < ifaceMethods.size() && mi < numSlots; ++mi) {
                sema::MethodSymbol* impl = witnesses_->findInterfaceImpl(ts, ifaceMethods[mi]);
                if (!impl) continue;
                auto mit = methodFns_.find(impl);
                if (mit == methodFns_.end()) continue;
                llvm::FunctionType* concFnTy = methodFnType(impl);
                if (!concFnTy) continue;
                // #1240: when the struct layout differs from the template,
                // rebuild every slot — not only those whose function type
                // changed — because the template body has GEP indices computed
                // against the template struct type (wrong byte offsets for the
                // concrete instantiation). buildSpecializedMethodFn re-emits
                // the body under the active genericSubst_, using classStruct(ts)
                // which returns the concrete struct type with correct offsets.
                if (!layoutDiffers && concFnTy == mit->second->getFunctionType())
                    continue;
                CallableInfo ci;
                if (!callableInfo(impl, ci)) continue;
                std::vector<llvm::Type*> paramTys;
                for (unsigned pi = 0; pi < concFnTy->getNumParams(); ++pi)
                    paramTys.push_back(concFnTy->getParamType(pi));
                // The PER-INSTANTIATION body: the template body's `this` GEP
                // offsets are computed against the TEMPLATE struct (§14.1's
                // erased layout), so the slot must hold the body re-lowered
                // under this instantiation's substitution.
                llvm::Function* specFn =
                    buildSpecializedMethodFn(impl, ci, paramTys);
                if (!specFn) continue;
                llvm::Constant* slotVal = llvm::cast<llvm::Constant>(specFn);
                // fix #10812 (§11.2 *Generic members* / §12.1 / §14.1,
                // v0.363): the itable slot must hold a function with the
                // INTERFACE's (instantiated) ABI — the call site types the
                // call with the interface's types (fix #1183). The body above
                // has the IMPLEMENTATION's ABI, which for a witness that
                // WIDENS a parameter to nullable (§11.2's rule 1 / §12.1) is
                // the WIDENED one ({i8,T}); installing it here would make the
                // call site pass the NARROW value where the widened one is
                // expected — an ABI mismatch (the callee reads the carrier's
                // tag out of the value's first bytes). The shared itab
                // installs the CONVERTING THUNK for such a witness
                // (ensureNullableWideningThunk); install the same thunk here
                // — over the PER-INSTANTIATION body, whose receiver has this
                // instantiation's layout.
                if (llvm::Function* thunk = ensureNullableWideningThunk(
                        ifaceMethods[mi], impl, /*instArgs=*/nullptr, specFn)) {
                    slotVal = llvm::cast<llvm::Constant>(thunk);
                } else if (llvm::FunctionType* slotTy = itableSlotFnType(
                               existingInit->getAggregateElement(mi))) {
                    // fix #10815 (§11.2 rule 1, v0.363): the ABI bridge from
                    // the SLOT's own ABI over the same per-instantiation body
                    // — the shapes #10812's thunk declines (the §14.1 erasure
                    // mismatch). fix-forward of 45a0ae805 (7d18dec45): the
                    // bridge boxes only a parameter the implementation
                    // DECLARES nullable.
                    if (llvm::Function* bridge = buildItableSlotAbiBridge(
                            llvm_, *module_, builder_, currentFn_,
                            slotTy, specFn,
                            "bz$nw$spec$" + type_identity::mangledTypeName(ts) + "$" +
                                std::string(ifaceMethods[mi]->name) +
                                "$" + std::to_string(mi),
                            implDeclaresNullableParams(impl)))
                        slotVal = llvm::cast<llvm::Constant>(bridge);
                }
                newItabElems[mi] = slotVal;
            }
            // fix #2928 (§14.1 / §12 / §13 / §23 / §2.8.3 rule 4, v0.240): the
            // INTERFACE-TYPED face of the accessor defect. The loop above
            // rewrites METHOD indices only, and the slot-by-slot copy that
            // precedes it carries an interface PROPERTY / INDEXER accessor slot
            // forward verbatim — so the specialized itable kept pointing at the
            // erased template accessor. Measured on a `GBase<T> : IScore` read
            // through an `IScore` reference at `T = string`:
            // `SEGV ... in bz$GBase$Score$propget`.
            //
            // Same predicate as (d): the layout of the class that DECLARES the
            // implementation. The slot INDEX comes from ifacePropertyGetIndex_ /
            // ifacePropertySetIndex_, the maps Pass D's fill and every dispatch
            // site already agree on, so this cannot drift from that numbering.
            for (sema::Symbol* m : iface->members) {
                auto* ip = dynamic_cast<sema::PropertySymbol*>(m);
                if (!ip) continue;
                const sema::PropertySymbol* pimpl =
                    ip->isIndexer ? classIndexerImplementing(ts, ip)
                                  : classPropertyByName(ts, ip->name);
                if (!pimpl || !pimpl->parent) continue;
                auto patchSlot = [&](bool isSet, unsigned si) {
                    if (si >= newItabElems.size()) return;
                    llvm::Function* canon = templateAccessorFn(pimpl, isSet);
                    if (!canon) return;
                    // fix #4952 (§4.6/§28.3/§28.9, v0.307): the slot
                    // `newItabElems` was seeded with (the slot-by-slot copy
                    // above) may itself be the ownership-normalizing thunk
                    // over `canon`, not `canon` directly — reconstruct that
                    // exact installed value before comparing, same as the
                    // single-module twin of this loop (LlvmBackend_Layout.cpp,
                    // patchConcreteDerivedGenericBaseItables). Getter-only.
                    llvm::Function* installedCanon =
                        (!isSet && !pimpl->isIndexer)
                            ? ensureVirtualStringGetterOwnershipThunk(pimpl, canon,
                                             /*allowNullableResult=*/true)  // fix #5320
                            : canon;
                    if (newItabElems[si] !=
                        llvm::cast<llvm::Constant>(installedCanon))
                        return;
                    llvm::Function* specFn =
                        buildSpecializedAccessorFn(ts, pimpl, isSet);
                    if (!specFn) return;
                    // fix #5058 (§11.2 / §14.1 / §23, v0.307): NO "function
                    // type must equal the template's" guard here. A reference
                    // `T` moves the accessor's signature (`T -> i32` erased vs
                    // `ptr` substituted), which is exactly the slot that most
                    // needs the specialization; the guard left it on the
                    // erased template, so `I<string>.Q` read the handle back
                    // as an i32 (empty string) and `I<Node>.Q.N` SEGV'd. Unlike
                    // a SHARED vtable slot (#2906's (c)/(d) guard, whose ABI
                    // is fixed by every receiver's static type), this itab is
                    // a fresh per-instantiation clone reached only through an
                    // `I<...>` view whose interface-side dispatch types the
                    // call under the SAME substitution — the METHOD loop above
                    // and patchConcreteDerivedGenericBaseItables (#4933/#4950)
                    // already install signature-moving specializations on
                    // that premise.
                    if (!isSet && !pimpl->isIndexer)
                        specFn = ensureVirtualStringGetterOwnershipThunk(pimpl, specFn,
                                           /*allowNullableResult=*/true);  // fix #5320
                    if (specFn == installedCanon) return;
                    newItabElems[si] = llvm::cast<llvm::Constant>(specFn);
                };
                if (auto git = ifacePropertyGetIndex_.find(ip);
                    git != ifacePropertyGetIndex_.end())
                    patchSlot(/*isSet=*/false, git->second);
                if (auto sit2 = ifacePropertySetIndex_.find(ip);
                    sit2 != ifacePropertySetIndex_.end())
                    patchSlot(/*isSet=*/true, sit2->second);
            }
            auto* newItabArrTy = llvm::ArrayType::get(ptrTy(), newItabElems.size());
            // fix #3543: see the §2.8.3 rule 3 itab$ sibling comment
            // (the class-vtable itab$) for the rationale. The shape
            // here is the imported-generic-instantiation re-emit twin.
            auto* newItabGV = new llvm::GlobalVariable(
                *module_, newItabArrTy, /*isConstant=*/true,
                llvm::GlobalValue::InternalLinkage,
                llvm::ConstantArray::get(newItabArrTy, newItabElems),
                "itab$" + type_identity::mangledTypeName(ts) + "$" +
                    type_identity::mangledTypeName(iface) + suffix);
            // fix #10501 (§14.2 / §11.1 / §11.2, v0.361): the per-
            // INSTANTIATION itables of a generic class whose bases, read
            // under THIS instantiation, reach one generic interface at two or
            // more instantiations (`G2<X>: IGet<X>, IGet<int>` at
            // `X = string`: `IGet<string>` and `IGet<int>`) — Pass D's #5115
            // twin for a specialized class, which it cannot emit for the
            // erased template (`IGet<X>` is not concrete there). Without them
            // the single itab above holds ONE witness per slot (the `int`
            // overload's, the only concrete instantiation Pass D saw), and a
            // dispatch through `IGet<string>` falls back to it
            // (bz_itable_lookup_inst): the call ran `Get(x: int)` with a
            // `string`, whose result the caller then released as a string —
            // "refcount over-release (string)". Each entry is keyed by the
            // instantiation's descriptor and placed BEFORE the shared td$I
            // entry, exactly as Pass D places its own.
            if (!iface->genericParams.empty() && !ifaceMethods.empty()) {
                std::unordered_map<std::string_view, const sema::TypeRef*>
                    ownSubst;
                for (const sema::Symbol* gp : ts->genericParams) {
                    auto git = genericSubstSemaTy_.find(gp->name);
                    if (git != genericSubstSemaTy_.end() && git->second)
                        ownSubst[gp->name] = git->second;
                }
                std::vector<std::pair<llvm::GlobalVariable*,
                                      std::vector<const sema::TypeRef*>>>
                    insts;
                std::unordered_set<llvm::GlobalVariable*> seenInst;
                if (!ownSubst.empty() &&
                    ownSubst.size() == ts->genericParams.size())
                    for (auto& [bsym, bargs] :
                         types_->concreteGenericBases(
                             ts, &ownSubst, /*itabRelaxed=*/true)) {
                        if (bsym != iface) continue;
                        // fix #10561 (§11.1 / §11.2, v0.361): the DEDICATED
                        // itab key — the instantiation's runtime type
                        // descriptor is unavailable for a function-typed
                        // argument (the runtime erases it for type identity,
                        // §12.7) and collapses every function-typed argument
                        // onto one key.
                        llvm::GlobalVariable* instKey =
                            ifaceInstItabKey(iface, bargs);
                        if (!instKey) continue;
                        if (seenInst.insert(instKey).second)
                            insts.emplace_back(instKey, bargs);
                    }
                if (insts.size() >= 2) {
                    unsigned instIdx = 0;
                    for (auto& [instKey, bargs] : insts) {
                        std::vector<llvm::Constant*> instElems = newItabElems;
                        for (unsigned mi = 0;
                             mi < ifaceMethods.size() && mi < numSlots; ++mi) {
                            sema::MethodSymbol* impl = witnesses_->findInterfaceImplAt(
                                ts, ifaceMethods[mi], bargs, &ownSubst);
                            if (!impl) continue;  // keep the shared pick
                            auto mit = methodFns_.find(impl);
                            if (mit == methodFns_.end()) continue;
                            llvm::FunctionType* concFnTy = methodFnType(impl);
                            CallableInfo ici;
                            if (!concFnTy || !callableInfo(impl, ici))
                                continue;
                            std::vector<llvm::Type*> iparamTys(
                                concFnTy->param_begin(), concFnTy->param_end());
                            if (llvm::Function* specFn =
                                    buildSpecializedMethodFn(impl, ici,
                                                             iparamTys)) {
                                // fix #10812, fix-forward round 1 (§11.2
                                // *Generic members* / §12.1 / §14.1, v0.363):
                                // this slot's ABI is the INTERFACE's obligation
                                // ABI AT THIS INSTANTIATION — the interface's
                                // type parameters substituted with THIS
                                // table's own arguments (`bargs`; §11.2: "The
                                // interface's substitution maps each of the
                                // interface's type parameters to the
                                // implementing type's argument"). The
                                // witness's own body carries the
                                // IMPLEMENTATION's ABI (the tagged {i8,T}
                                // carrier where the implementation widened the
                                // parameter, §11.2 rule 1), so the slot needs
                                // the CONVERTING THUNK — the same one the
                                // shared itab installs
                                // (ensureNullableWideningThunk), built over
                                // the PER-INSTANTIATION body (the template
                                // body's `this` GEP offsets are computed
                                // against the TEMPLATE struct, §14.1's erased
                                // layout).
                                //
                                // MEASURED without it: the SECOND
                                // instantiation's slot kept the widened-ABI
                                // body, so the call site passed the NARROW
                                // argument where the callee read the WIDE
                                // carrier — the callee read the carrier's tag
                                // out of the argument's first bytes and the
                                // payload out of the bytes after it, and the
                                // program printed a WRONG VALUE (the review's
                                // `tR2490432|tB6` where `tR9|tB5` is the
                                // answer; the `long` twin printed `tl2482512`
                                // where `tl9` is the answer).
                                if (llvm::Function* thunk =
                                        ensureNullableWideningThunk(
                                            ifaceMethods[mi], impl,
                                            /*instArgs=*/&bargs, specFn)) {
                                    instElems[mi] =
                                        llvm::cast<llvm::Constant>(thunk);
                                } else {
                                    // fix #10815 (§11.2 rule 1, v0.363): the same
                                    // ABI bridge as the per-class itable above —
                                    // this slot's ABI is the INTERFACE's obligation
                                    // ABI, while the specialized body's is the
                                    // IMPLEMENTATION's (the tagged carrier where
                                    // the implementation widened the parameter).
                                    // fix-forward of 45a0ae805 (7d18dec45): the
                                    // bridge boxes only a parameter the
                                    // implementation DECLARES nullable.
                                    llvm::Constant* slotVal =
                                        llvm::cast<llvm::Constant>(specFn);
                                    if (llvm::FunctionType* slotTy =
                                            itableSlotFnType(
                                                existingInit
                                                    ->getAggregateElement(mi)))
                                        if (llvm::Function* bridge =
                                                buildItableSlotAbiBridge(
                                                    llvm_, *module_, builder_,
                                                    currentFn_,
                                                    slotTy, specFn,
                                                    "bz$nw$spec$" +
                                                        type_identity::mangledTypeName(ts) + "$" +
                                                        std::string(
                                                            ifaceMethods[mi]->name) +
                                                        "$inst" +
                                                        std::to_string(instIdx) +
                                                        "$" + std::to_string(mi),
                                                    implDeclaresNullableParams(
                                                        impl)))
                                            slotVal =
                                                llvm::cast<llvm::Constant>(bridge);
                                    instElems[mi] = slotVal;
                                }
                            }
                        }
                        auto* instGV = new llvm::GlobalVariable(
                            *module_, newItabArrTy, /*isConstant=*/true,
                            llvm::GlobalValue::InternalLinkage,
                            llvm::ConstantArray::get(newItabArrTy, instElems),
                            "itab$" + type_identity::mangledTypeName(ts) + "$" +
                                type_identity::mangledTypeName(iface) + suffix + "$inst" +
                                std::to_string(instIdx++));
                        newItmapElems.push_back(instKey);
                        newItmapElems.push_back(
                            llvm::ConstantExpr::getPointerCast(instGV, ptrTy()));
                    }
                }
            }
            auto dit = descArray_.find(iface);
            if (dit != descArray_.end()) {
                newItmapElems.push_back(llvm::cast<llvm::Constant>(dit->second));
                newItmapElems.push_back(
                    llvm::ConstantExpr::getPointerCast(newItabGV, ptrTy()));
            }
        }
        // §14.1: the built-in interfaces whose member the class answers itself
        // (BuiltinFaceDispatch.hpp), at this instantiation.
        builtin_face::appendItables(
            *module_, ctx_, ts, typeArgsUnder(ts, genericSubstSemaTy_), suffix,
            [&](sema::MethodSymbol* m) -> llvm::Constant* {
                llvm::FunctionType* fty = methodFnType(m);
                CallableInfo ci;
                if (!fty || !callableInfo(m, ci)) return nullptr;
                return buildSpecializedMethodFn(
                    m, ci, {fty->param_begin(), fty->param_end()});
            },
            newItmapElems);
        newItmapElems.push_back(llvm::ConstantPointerNull::get(ptrTy()));
        auto* newItmapArrTy =
            llvm::ArrayType::get(ptrTy(), newItmapElems.size());
        // fix #3543: see the §2.8.3 rule 3 itmap$ sibling comment
        // (the class-vtable itmap$) for the rationale. The shape
        // here is the imported-generic-instantiation re-emit twin.
        specItmapGV = new llvm::GlobalVariable(
            *module_, newItmapArrTy, /*isConstant=*/true,
            llvm::GlobalValue::InternalLinkage,
            llvm::ConstantArray::get(newItmapArrTy, newItmapElems),
            "itmap$" + type_identity::mangledTypeName(ts) + suffix);
    }

    // (c) fix #2906: the VIRTUAL METHOD slots proved above to hold a body
    // compiled against a layout this instantiation's objects do not have. Each is
    // re-emitted under the active substitution — the same vehicle (b) uses for an
    // itable slot, for the same reason: `buildSpecializedMethodFn` re-lowers the
    // body, so its GEPs run against `classStruct(impl->parent)` under THIS
    // substitution rather than against the erased template struct.
    //
    // A slot whose specialization could not be built, or whose built signature
    // does not match the slot's fixed ABI, is LEFT ALONE — falling back to
    // exactly today's (template) content rather than installing a function the
    // indirect call at the receiver's static type would mistype.
    for (const auto& [slot, impl] : virtualSlotsToSpec) {
        auto mit = methodFns_.find(impl);
        if (mit == methodFns_.end()) continue;
        llvm::FunctionType* concFnTy = mit->second->getFunctionType();
        CallableInfo ci;
        if (!callableInfo(impl, ci)) continue;
        std::vector<llvm::Type*> paramTys;
        paramTys.reserve(concFnTy->getNumParams());
        for (unsigned pi = 0; pi < concFnTy->getNumParams(); ++pi)
            paramTys.push_back(concFnTy->getParamType(pi));
        llvm::Function* specFn = buildSpecializedMethodFn(impl, ci, paramTys);
        if (!specFn || specFn->getFunctionType() != concFnTy) continue;
        elems[slot] = llvm::cast<llvm::Constant>(specFn);
    }

    // (d) fix #2928: the PROPERTY / INDEXER accessor slots proved above to hold
    // an accessor compiled against a layout this instantiation's objects do not
    // have. `buildSpecializedAccessorFn` re-lowers the accessor body under the
    // active substitution — the accessor twin of (c)'s `buildSpecializedMethodFn`
    // and for the identical reason: the re-lowered body's GEPs run against
    // `classStruct(...)` under THIS substitution rather than the erased template
    // struct.
    //
    // fix #5343 (§14.1 "Generic declarations" / §23.2 / §2.8.3 rule 4, v0.313):
    // the `specFn->getFunctionType() != canon->getFunctionType()` guard is
    // removed. It compared the specialization against the ERASED TEMPLATE's
    // signature, which is the wrong reference for the question it was asking.
    //
    // MEASURED on `class BoxM<T> : IRecM` with a recursive
    // `override property Rec: T` and ONE `BoxM<long>` instantiation: the slot
    // held the template, and the program died with exit 139 in
    // `bz$BoxM$Rec$propget`. The vtable relocations differ from the working
    // `BoxM<int>` build in exactly one word — slot 6, the `Rec` getter:
    //
    //   BoxM<int>   slot 6 -> .text+0x10e0  bz$BoxM$Rec$propget$spec1
    //   BoxM<long>  slot 6 -> .text+0x0780  bz$BoxM$Rec$propget   (TEMPLATE)
    //
    // The template's `T` erases to the i32 placeholder, so its return type is
    // i32; the `BoxM<long>` specialization returns i64. The guard saw the
    // mismatch and `continue`d, leaving the erased body in a slot the read site
    // calls as i64. This is a SINGLE instantiation — the discriminator is NOT
    // instantiation count (the same source with only `BoxM<int>` exits 0).
    // It is: the property's type is the type parameter itself, so the
    // specialization's return type differs from the erasure.
    //
    // WHY THE SLOT'S ABI IS NOT THE TEMPLATE'S — the reason the guard existed.
    // It assumed a vtable slot's ABI is fixed by the shared template. It is
    // not: `elems` above is a FRESH per-instantiation clone of the shared
    // vtable, and every call site that reaches it types the indirect call from
    // the receiver's OWN static property type — which for `BoxM<long>.Rec` is
    // i64. Two measured facts make the specialization the correctly-typed
    // occupant rather than a mistyped one:
    //
    //   1. Type arguments are INVARIANT (§14.1/§5.1): `var b: B<int> :=
    //      new B<long>(5L)` is rejected, so a `B<int>` receiver can never carry
    //      a `B<long>` object and reach this slot under the wrong ABI. Each
    //      instantiation's objects are only ever read at that instantiation's
    //      own property type.
    //   2. A covariant override is REJECTED (§12.1): `class D<T> : Base`
    //      with `Base.V: int` and `override property V: T` is a compile error,
    //      so a non-generic base can never pin the slot to a different return
    //      type than the generic subclass's own substitution produces.
    //
    // With both, the only function whose return type matches the call the read
    // site emits IS the specialization, and the template is precisely the
    // mistyped occupant. §5.1's no-implicit-conversion rule is what makes (2)
    // hold: a covariant property override would be a widening return, and
    // Bezel admits none.
    //
    // A slot whose specialization could not be built is still LEFT ALONE,
    // falling back to exactly today's (template) content.
    for (const auto& as : accessorSlotsToSpec) {
        llvm::Function* canon = templateAccessorFn(as.impl, as.isSet);
        if (!canon) continue;
        llvm::Function* specFn =
            buildSpecializedAccessorFn(ts, as.impl, as.isSet);
        if (!specFn) continue;
        // fix #4952 (§4.6/§28.3/§28.9, v0.307): normalize the specialized
        // getter's ownership the same way canon's own installation site did
        // (the thunk shares `fn`'s FunctionType exactly, so this cannot
        // affect the type check just above).
        if (!as.isSet && !as.impl->isIndexer)
            specFn = ensureVirtualStringGetterOwnershipThunk(as.impl, specFn,
                                       /*allowNullableResult=*/true);  // fix #5320
        llvm::Function* installedCanon =
            (!as.isSet && !as.impl->isIndexer)
                ? ensureVirtualStringGetterOwnershipThunk(as.impl, canon,
                                         /*allowNullableResult=*/true)  // fix #5320
                : canon;
        if (specFn == installedCanon) continue;
        elems[as.slot] = llvm::cast<llvm::Constant>(specFn);
    }

    // (e) fix #2947: the FIXED Object slots 3/4/5 proved above to hold a thunk
    // that forwards to a body compiled against a layout this instantiation's
    // objects do not have. The THUNK ITSELF is layout-agnostic — what has to
    // change is what it forwards TO — so a fresh thunk is emitted around
    // `buildSpecializedMethodFn`'s re-lowered body, through the SAME body
    // emitters the template thunks use so the Equals i1-coercion and the
    // GetHashCode width coercion cannot diverge between the two.
    //
    // The `$specN` suffix is load-bearing evidence, not cosmetics (#2928's
    // reason): LLVM would otherwise uniquify the InternalLinkage name to
    // `bz$tostr$GBase.1`, and this whole family's trail is which function name
    // appears in the faulting stack frame.
    //
    // A slot whose specialized target could not be built, or whose built
    // signature does not match the template's, is LEFT ALONE — today's content
    // rather than a call the thunk would mistype.
    for (const auto& os : objectSlotsToSpec) {
        auto mit = methodFns_.find(os.user);
        if (mit == methodFns_.end() || !mit->second) continue;
        llvm::FunctionType* concFnTy = mit->second->getFunctionType();
        CallableInfo ci;
        if (!callableInfo(os.user, ci)) continue;
        std::vector<llvm::Type*> paramTys(concFnTy->param_begin(),
                                          concFnTy->param_end());
        llvm::Function* specTarget =
            buildSpecializedMethodFn(os.user, ci, paramTys);
        if (!specTarget || specTarget == mit->second ||
            specTarget->getFunctionType() != concFnTy)
            continue;
        llvm::Function* thunk = nullptr;
        if (os.slot == kToStringSlot) {
            // fix #3543: mint-qualify with `mangledTypeName(ts)` (was
            // `std::string(ts->name)`) — see the §2.8.3 rule 3 comment at
            // the spec-instantiation twin site above for the full rationale.
            thunk = llvm::Function::Create(
                llvm::FunctionType::get(ptrTy(), {ptrTy()}, /*isVarArg=*/false),
                llvm::Function::InternalLinkage,
                "bz$tostr$" + type_identity::mangledTypeName(ts) + suffix, module_.get());
            emitClassToStringThunkBody(ts, thunk, specTarget);
        } else if (os.slot == kEqualsSlot) {
            // fix #3543: see the kToStringSlot twin above.
            thunk = llvm::Function::Create(
                llvm::FunctionType::get(i1(), {ptrTy(), ptrTy()},
                                        /*isVarArg=*/false),
                llvm::Function::InternalLinkage,
                "bz$eq$" + type_identity::mangledTypeName(ts) + suffix, module_.get());
            // fix #10818 (§8.3, v0.363): the member the thunk forwards to, so
            // the thunk can make §8.3's "an argument that is not a `C` ...
            // compares unequal without the body running" test itself. The
            // specialized vtable is minted UNDER the active substitution, so
            // a generic declaring class resolves its per-monomorphization
            // descriptor here.
            emitClassEqualsThunkBody(thunk, specTarget, os.user, ts);
        } else if (os.slot == kGetHashCodeSlot) {
            // fix #3543: see the kToStringSlot twin above.
            thunk = llvm::Function::Create(
                llvm::FunctionType::get(i32(), {ptrTy()}, /*isVarArg=*/false),
                llvm::Function::InternalLinkage,
                "bz$hash$" + type_identity::mangledTypeName(ts) + suffix, module_.get());
            emitClassHashCodeThunkBody(thunk, specTarget);
        }
        if (thunk) elems[os.slot] = llvm::cast<llvm::Constant>(thunk);
    }

    // Patch the remaining slots and finalize the initializer of the global
    // registered above (fix #2906 — see there for why it is created early).
    if (specDispose)
        elems[2] = llvm::cast<llvm::Constant>(specDispose);  // slot 2 = Dispose
    if (specItmapGV || needsSpecEnumerator)  // slot 1 = itmap
        elems[1] = itmapWithEnumerator(ts, specItmapGV ? specItmapGV
                                                       : itmaps_.at(ts));
    gv->setInitializer(llvm::ConstantArray::get(arrTy, elems));
    return gv;
}

// #1843 (§12.7/§12.9/§19.6): per-monomorphization runtime descriptors. See the
// declaration comment in LlvmBackend_impl.hpp for the rationale.
// instanceDescriptorFor is the factory; descReadableMangle below names its
// globals, and TypeIdentity and TypeInstantiator give it keys and arguments.

// A readable name fragment for a resolved type — used only for the LLVM global
// name (`td$Box$int`); LLVM uniquifies on collision, so this is cosmetic. It
// still recurses through type arguments and marks nullability so a reader can
// tell instantiations apart at a glance.
std::string Emitter::descReadableMangle(const sema::TypeRef* t) {
    if (!t) return "t";
    std::string s;
    switch (t->kind) {
        case sema::TypeRef::Kind::Named:
            if (t->declaration) {
                s = std::string(t->declaration->name);
                for (const sema::TypeRef* a : t->genericArgs)
                    s += "_" + descReadableMangle(a);
            } else {
                // #2022: a null-declaration builtin (Array<T>, …) — recurse into
                // args for a readable per-instantiation global name (cosmetic —
                // LLVM uniquifies on collision; the identity key already
                // distinguishes them per #2013). Mirrors the resolved-Named arm.
                s = std::string(t->headName());
                for (const sema::TypeRef* a : t->genericArgs)
                    s += "_" + descReadableMangle(a);
            }
            break;
        case sema::TypeRef::Kind::Primitive: {
            static const char* names[] = {
                "none", "bool", "char", "string", "byte", "sbyte", "short",
                "ushort", "int", "uint", "long", "ulong", "float", "double",
                "decimal", "object"};
            unsigned i = static_cast<unsigned>(t->primitive);
            s = i < (sizeof(names) / sizeof(names[0])) ? names[i] : "prim";
            break;
        }
        case sema::TypeRef::Kind::InlineArray:
            s = "arr_" + descReadableMangle(t->arrayElement);
            break;
        case sema::TypeRef::Kind::Function:
            s = "fn";
            break;
        default:
            s = "t";
            break;
    }
    if (t->nullable) s += "$n";
    return s;
}

// fix #10561 (§11.1 / §11.2, v0.361): the itab key itself.
//
// The key is a DEDICATED global, NOT the instantiation's runtime type
// descriptor: the descriptor is unavailable for a function-typed argument
// (the runtime erases it for type identity — §12.7 — and the descriptor key
// collapses every function-typed argument onto one), and the itab key must
// tell two function-typed instantiations APART.
//
// It is LinkOnceODR under the deterministic name above, so the class's
// module (which puts the key in the itmap) and the dispatching module (which
// looks it up) agree on ONE address — the device the `td$` descriptors and
// `asyncDisposableItabKey` use. Its CONTENTS are never read: only its
// address is the identity.
llvm::GlobalVariable* Emitter::ifaceInstItabKey(
        const sema::TypeSymbol* iface,
        const std::vector<const sema::TypeRef*>& args) {
    if (!iface || iface->genericParams.empty() ||
        args.size() != iface->genericParams.size() ||
        !type_identity::ifaceInstArgsConcrete(args))
        return nullptr;
    std::string name = type_identity::ifaceInstItabKeyName(iface, args);
    auto it = itabInstKeys_.find(name);
    if (it != itabInstKeys_.end()) return it->second;
    if (llvm::GlobalVariable* gv = module_->getNamedGlobal(name)) {
        itabInstKeys_[name] = gv;
        return gv;
    }
    auto* arrTy = llvm::ArrayType::get(ptrTy(), 1);
    auto* gv = new llvm::GlobalVariable(
        *module_, arrTy, /*isConstant=*/true,
        llvm::GlobalValue::LinkOnceODRLinkage,
        llvm::ConstantArray::get(
            arrTy, {llvm::ConstantPointerNull::get(ptrTy())}),
        name);
    itabInstKeys_[name] = gv;
    return gv;
}

// fix #10783 round 1 (the review's F1, §2.8.3 rule 3 / rule 4, v0.363): the
// global NAME of a type descriptor.
//
// A USER type's descriptor carries the type's §2.8.3 rule-3 IDENTITY — its
// declaring module — so two modules that each declare a same-named type keep
// TWO runtime identities (issue #10783: `btd$ML.Named` vs `btd$App.Named`).
//
// A PRELUDE type is ONE type program-wide, and its declaration is INJECTED into
// EVERY module (the stdlib prelude sources — `Driver.cpp`'s
// `injectStdlibPrelude`: `__bezel_prelude_time__` / `__bezel_prelude_io__` /
// `__bezel_prelude_result__`), so `TypeSymbol::moduleName` for such a type is
// the module that happens to carry the copy (`ML`, `App`, …) and NEVER the
// prelude's own declaring module: `SymbolCollection::collectTypeDecl` sets it
// UNCONDITIONALLY to the current module. A module-qualified name would
// therefore give the prelude's copies DIFFERENT symbols, the linker would not
// merge them, and the prelude type would lose its ONE runtime type identity.
//
// MEASURED (the review's F1, on the first #10783 commit): a cross-module
// `x is DateTimeKind` — and `DayOfWeek`, `FileAccess`, `FileMode`,
// `SeekOrigin`, and the prelude generic choice `Result<T, E>` — answered
// `False` where §2.8.3 rule 4 requires `True`; the `as` cast answered `null`
// and the §19 `case` took the wrong arm. The program still exited 0: a SILENT
// regression.
//
// So a prelude descriptor keeps the MODULE-INDEPENDENT name the base used —
// `btd$<simple name>` for the shared descriptor, `td$<readable>` for the
// per-instantiation one — which every module's copy mints identically, so the
// linker ODR-merges them into ONE address. A user type's name always carries
// its module (`mangledTypeName` prefixes the module unless it is empty), so the
// two spellings never collide: `btd$DayOfWeek` (the prelude's) and
// `btd$App.DayOfWeek` (a user's) are different symbols.
static std::string descriptorGlobalName(const sema::TypeSymbol* ts,
                                       std::string_view prefix,
                                       const std::string& identityName,
                                       const std::string& sharedName) {
    if (ts && ts->isSynthesizedPrelude)
        return std::string(prefix) + sharedName;
    return std::string(prefix) + identityName;
}


// The per-monomorphization descriptor factory. Returns a global whose ADDRESS is
// the runtime identity of `ts<args>` and whose CONTENTS are the flat array of
// ancestor descriptors `emitIsA` walks — each ancestor reified under the
// substitution `ts<args>` induces, so a generic base (`Ok<int>: Result<int>`)
// contributes its OWN per-instantiation descriptor, not the shared erased one.
llvm::GlobalVariable* Emitter::instanceDescriptorFor(
    const sema::TypeSymbol* ts,
    const std::vector<const sema::TypeRef*>& args) {
    // Fallback: a non-generic type, an arity mismatch, or a non-concrete arg
    // keeps the shared descriptor — correct for non-generics and the only sound
    // option for a genuinely-unbound template (which never reaches a `new`/`is`
    // site with concrete operands).
    auto sharedOf = [&](const sema::TypeSymbol* s) -> llvm::GlobalVariable* {
        auto it = descArray_.find(s);
        return it != descArray_.end() ? it->second : nullptr;
    };
    if (!ts || ts->genericParams.empty() ||
        args.size() != ts->genericParams.size() || !type_identity::descArgsConcrete(args))
        return sharedOf(ts);

    std::string key = type_identity::descIdentityKey(ts, args);
    auto cached = instanceDesc_.find(key);
    if (cached != instanceDesc_.end()) return cached->second;

    // Phase 1: BFS over the (substituted) super-chain, mirroring
    // collectTypeAndBases so the flat array lists ts and every transitive
    // base/interface exactly once, a generic one once for each instantiation
    // (§12.7, §11.1). Each node records its own concrete args (for its own
    // genericParams); this phase mints nothing, so there is no reentrancy, and
    // §14.6 bounds the instantiations.
    struct Node {
        const sema::TypeSymbol* sym;
        std::vector<const sema::TypeRef*> symArgs;  // for sym's own params
        bool concrete;                              // all symArgs concrete
    };
    struct Pending {
        const sema::TypeSymbol* sym;
        std::unordered_map<std::string_view, const sema::TypeRef*> subst;
    };
    std::vector<Node> nodes;
    std::vector<Pending> frontier;
    // The declarations, and with arguments the instantiations, listed so far.
    std::unordered_set<const sema::TypeSymbol*> seen{ts};
    std::unordered_set<std::string> seenInstances;
    {
        std::unordered_map<std::string_view, const sema::TypeRef*> m0;
        for (std::size_t i = 0; i < ts->genericParams.size(); ++i)
            m0[ts->genericParams[i]->name] = args[i];
        frontier.push_back(Pending{ts, std::move(m0)});
    }
    for (std::size_t i = 0; i < frontier.size(); ++i) {
        const sema::TypeSymbol* sym = frontier[i].sym;
        auto subst = frontier[i].subst;  // copy — frontier may reallocate below
        std::vector<const sema::TypeRef*> symArgs;
        bool symConcrete = !sym->genericParams.empty();
        for (const sema::Symbol* gp : sym->genericParams) {
            auto it = subst.find(gp->name);
            const sema::TypeRef* a = it != subst.end() ? it->second : nullptr;
            symArgs.push_back(a);
            // #2008 (§12.7 type-test invariance, §2.8.3 rule 4 monomorphization, §15.1):
            // use the SAME concreteness predicate as the top-level gate
            // (descArgsConcrete) so a folded-size inline-array base arg counts as
            // concrete. Using typeRefIdentityToken here (nullptr for InlineArray)
            // marked `D<[3]int>`'s base `B<[3]int>` non-concrete → recorded
            // sharedOf(B), while the target `is B<[3]int>` resolves the
            // per-instantiation global → the super-chain scan missed it (a SAFE
            // false-negative: #2001's memory-unsafe `is B<[4]int>` cases stay
            // FALSE because the descriptor keys still differ by N).
            if (!type_identity::descTypeArgConcrete(a)) symConcrete = false;
        }
        nodes.push_back(Node{sym, std::move(symArgs), symConcrete});
        for (std::size_t bi = 0; bi < sym->baseTypes.size(); ++bi) {
            const sema::TypeSymbol* b = sym->baseTypes[bi];
            if (!b || b == ts) continue;
            std::unordered_map<std::string_view, const sema::TypeRef*> bm;
            std::vector<const sema::TypeRef*> bargs;
            const sema::TypeRef* bref =
                bi < sym->baseTypeRefs.size() ? sym->baseTypeRefs[bi] : nullptr;
            if (bref && b->genericParams.size() == bref->genericArgs.size()) {
                for (std::size_t gi = 0; gi < b->genericParams.size(); ++gi) {
                    bargs.push_back(
                        types_->substitute(bref->genericArgs[gi], subst));
                    bm[b->genericParams[gi]->name] = bargs.back();
                }
            }
            const bool instance =
                !bargs.empty() && type_identity::descArgsConcrete(bargs);
            if (instance
                    ? !seenInstances
                           .insert(type_identity::descIdentityKey(b, bargs))
                           .second
                    : !seen.insert(b).second)
                continue;
            frontier.push_back(Pending{b, std::move(bm)});
        }
    }

    // Compute the array size (nodes + built-in exception chain + null + the
    // type's own qualified NAME) and mint the global with NO initializer, then
    // CACHE it — so the recursive instanceDescriptorFor calls in phase 2
    // resolve a self/diamond reference to this same global instead of
    // re-minting or looping.
    //
    // fix #3302 (§31.4, v0.357): the trailing name is the §31.4 layout — the
    // type's QUALIFIED NAME one past the null terminator (the same shape the
    // class descriptor and the box instantiation descriptor carry).
    std::vector<std::string> builtinNames;
    {
        std::string bn = directBuiltinExceptionBase(ts);
        std::unordered_map<std::string, std::string> builtinParent;
        for (const auto& [name, par] : builtinExceptionHierarchy())
            builtinParent[name] = par;
        while (!bn.empty()) {
            builtinNames.push_back(bn);
            auto pit = builtinParent.find(bn);
            bn = pit != builtinParent.end() ? pit->second : std::string{};
        }
        // §31.4 / §14.2 rule 1 (#8414): inherited marker, as in declareVtables.
        if (!builtinNames.empty() &&
            common::isBuiltinFailureMarkedException(builtinNames.front()))
            builtinNames.push_back("IFailure");
    }
    std::size_t size = nodes.size() + builtinNames.size() + 2;
    auto* arrTy = llvm::ArrayType::get(ptrTy(), size);
    // Readable (cosmetic) global name from ts + args.
    std::string readable;
    // fix #10783 (§2.8.3 rule 3 / rule 4, §12.7, v0.363): the global's NAME
    // must carry the instantiation's §2.8.3 rule-3 IDENTITY — the head
    // declaration's declaring module, qualified type name and generic arity,
    // plus the identities of the type ARGUMENTS — or two modules that each
    // declare a same-named GENERIC type mint the SAME global and the linker
    // ODR-merges their two descriptors into one canonical address, which
    // makes two unrelated types one runtime identity (the `is`/`as`/`catch`/
    // §19 tests then cross-match).
    //
    // `typeIdentitySpelling` is the INJECTIVE spelling #10833 gave the itab
    // key and the per-instantiation box vtable: it renders a Named type
    // through `mangledTypeName` — the module-qualified rule-3 identity — and
    // recurses through the arguments, marking a NULLABLE type with a `?` that
    // no identifier can end in. It is computed from the same `TypeSymbol`
    // facts on BOTH sides (`TypeSymbol::moduleName` is populated for local
    // types by the collector and for imported ones by the ModuleLoader), so
    // the exporter's `td$ML.Box.1<%int>` and every importer's
    // `td$ML.Box.1<%int>` are the same symbol with the same contents and still
    // merge — while `td$App.Box.1<%int>` stays distinct.
    //
    // fix #10826 (§12.7 / §2.8.3 rule 3, v0.363): the OLD spelling was
    // `mangleTypeRefForSymbol`, which marks a NULLABLE type by appending `n`
    // to the mangled name — so `Q?` and a record NAMED `Qn` spelled the same
    // `<module>.Qn`, and `Gen<Q?>` and `Gen<Qn>` minted the SAME `td$` global
    // in two modules; the LinkOnceODR link then merged the two descriptors
    // into ONE runtime type identity, so `is Gen<Q?>` on a `Gen<Qn>` value
    // answered True (MEASURED: `td$MA.Gen.1_MA.Qn` in both objects, one weak
    // symbol in the linked program). `typeIdentitySpelling` spells them `Q?`
    // and `Qn` — two names, two identities (#10833's spelling, reused).
    //
    // The `readable` rendering below stays for the INTERNAL-linkage
    // `btd$box$` chain that quotes it, whose name is a per-module cosmetic
    // (the per-instantiation `bvt$box$` vtable is linkonce_odr since #10782
    // and is named by the same rule-3 identity as this descriptor).
    std::string identityMangle;
    {
        auto tmp = std::make_unique<sema::TypeRef>();
        tmp->kind = sema::TypeRef::Kind::Named;
        tmp->declaration = const_cast<sema::TypeSymbol*>(ts);
        for (const sema::TypeRef* a : args)
            tmp->genericArgs.push_back(const_cast<sema::TypeRef*>(a));
        readable = descReadableMangle(tmp.get());
        identityMangle = type_identity::typeIdentitySpelling(tmp.get());
        types_->adopt(std::move(tmp));
    }
    // fix #3359 (§2.8.3 rule 4, §14.1, §2.8.2 clause 2, v0.278): the
    // per-instantiation descriptor minted by `instanceDescriptorFor` carries
    // the importer's and exporter's `vt$<C>$specN` slot 0 reference; the
    // runtime `is`/`as`/`catch`/§19 test site reads slot 0 of the object's
    // vtable (the EXPORTER's) and compares it to the test target resolved by
    // `perInstDescriptorForTarget` (the IMPORTER's), so the two addresses
    // MUST collapse. Promote to LinkOnceODR — same name (the structural
    // `identityMangle` is deterministic across modules), same contents
    // (the BFS over `ts->baseTypes` and the `directBuiltinExceptionBase`
    // walk produce identical chains for the same `(ts, args)` from each
    // side; §2.5/§2.8.2 mirrors the type-shape across the boundary), and
    // §2.8.3 rule 3 requires same-named distinct-declarations NOT to
    // collapse — which is what the module-qualified name guarantees (the
    // `btd$<R>` precedent #2797 set, fixed by #10783).
    auto* gv = new llvm::GlobalVariable(
        *module_, arrTy, /*isConstant=*/true,
        llvm::GlobalValue::LinkOnceODRLinkage, /*init=*/nullptr,
        // fix #10783 round 1 (the review's F1, §2.8.3 rule 4, v0.363): a
        // PRELUDE head keeps the module-INDEPENDENT name (the base's
        // `td$<readable>` spelling), so every module's copy of the prelude
        // type mints the SAME symbol and the linker merges them into one
        // address — one runtime type identity for one type. A USER head keeps
        // the module-qualified rule-3 identity, so two modules' same-named
        // generic types stay apart.
        descriptorGlobalName(ts, "td$", identityMangle, readable));
    instanceDesc_[key] = gv;  // cache BEFORE phase 2 (self / diamond / cycle)

    // Phase 2: fill the elements. Element for ts itself is the global (self);
    // a generic super with concrete args contributes its per-instantiation
    // descriptor; every other super its shared descriptor.
    std::vector<llvm::Constant*> elems;
    elems.reserve(size);
    for (const Node& n : nodes) {
        if (n.sym == ts) {
            elems.push_back(gv);
        } else if (n.concrete) {
            elems.push_back(instanceDescriptorFor(n.sym, n.symArgs));
        } else {
            llvm::GlobalVariable* sd = sharedOf(n.sym);
            elems.push_back(sd ? llvm::cast<llvm::Constant>(sd)
                               : llvm::ConstantPointerNull::get(ptrTy()));
        }
    }
    for (const std::string& bn : builtinNames) {
        auto bit = builtinDesc_.find(bn);
        elems.push_back(bit != builtinDesc_.end()
                            ? llvm::cast<llvm::Constant>(bit->second)
                            : llvm::ConstantPointerNull::get(ptrTy()));
    }
    elems.push_back(llvm::ConstantPointerNull::get(ptrTy()));
    // fix #3302 (§31.4, v0.357): the instantiation's QUALIFIED NAME, one past
    // the null terminator. The instantiation's own rendering — the §8.5 /
    // stdlib §2.13 `Type.FullName` form, generic arguments included.
    {
        auto tmp = std::make_unique<sema::TypeRef>();
        tmp->kind = sema::TypeRef::Kind::Named;
        tmp->declaration = const_cast<sema::TypeSymbol*>(ts);
        for (const sema::TypeRef* a : args)
            tmp->genericArgs.push_back(const_cast<sema::TypeRef*>(a));
        elems.push_back(llvm::cast<llvm::Constant>(
            lowerStringLiteral(
                std::string("\"") + spec85TypeRefQualifiedName(tmp.get()) + "\"",
                false)));
        types_->adopt(std::move(tmp));
    }
    gv->setInitializer(llvm::ConstantArray::get(arrTy, elems));
    return gv;
}


// #1843: resolve an `is`/`as`/case-pattern TARGET to its per-monomorphization
// descriptor when it is a constructed generic class or interface with concrete
// arguments (`is Box<int>`). Returns nullptr for a non-generic target, a bare
// template, or when the descriptor would fall back to the shared one — the
// caller then keeps its existing shared-descriptor resolution. Type-parameter
// arguments are resolved through the active substitution first, so `is Box<T>`
// inside a monomorphized body tests against the concrete instantiation (§19.3
// v0.182 / §19.6 v0.196).
llvm::GlobalVariable* Emitter::perInstDescriptorForTarget(
    const sema::TypeRef* rt) {
    if (!rt || rt->kind != sema::TypeRef::Kind::Named || !rt->declaration)
        return nullptr;
    const sema::TypeSymbol* ts = rt->declaration;
    // #1939 leg 2 (§12.7/§12.9/§17.4): RECORD targets too — a constructed
    // generic record boxed into Object carries a per-monomorphization box
    // chain (specializedBoxVtableFor) whose identity element is the same
    // instanceDescriptorFor global resolved here, so `o is Pair<int,string>`
    // distinguishes sibling instantiations exactly as classes do (#1843).
    if ((ts->kind != ast::TypeDeclKind::Class &&
         ts->kind != ast::TypeDeclKind::Interface &&
         ts->kind != ast::TypeDeclKind::Record) ||
        ts->genericParams.empty() ||
        rt->genericArgs.size() != ts->genericParams.size())
        return nullptr;
    // #1843: resolve each argument through the active substitution
    // RECURSIVELY. `resolveTypeParamRef` only rewrites a TOP-LEVEL bare
    // parameter, so inside a monomorphized `Checker<int>` body a nested target
    // `Box<Box<T>>` kept its inner `T` unbound — the resulting descriptor was
    // keyed on the placeholder and never equalled the object's fully-resolved
    // `td$Box$Box_int`, making the test constant-false (a correct→wrong
    // regression on a legal program). TypeInstantiator::substitute rewrites the
    // bare top-level param AND recurses into constructed-type arguments,
    // arena-ing the rewritten TypeRef (Emitter-lifetime), so `Box<Box<T>>`
    // with T=int resolves to the same per-instantiation global the `new` site
    // minted. Outside a generic body genericSubstSemaTy_ is empty and this is a
    // no-op, so a concrete literal target (`is Box<int>`) is unaffected.
    std::vector<const sema::TypeRef*> args;
    args.reserve(rt->genericArgs.size());
    for (const sema::TypeRef* a : rt->genericArgs)
        args.push_back(types_->substitute(a, genericSubstSemaTy_));
    if (!type_identity::descArgsConcrete(args)) return nullptr;
    llvm::GlobalVariable* pid = instanceDescriptorFor(ts, args);
    auto dit = descArray_.find(ts);
    llvm::GlobalVariable* sharedDesc =
        dit != descArray_.end() ? dit->second : nullptr;
    return (pid && pid != sharedDesc) ? pid : nullptr;
}

// §8.6: the ONE table of primitives that get a box descriptor + box vtable, and
// their stable spellings (the keys of primBoxDesc_/primBoxVtable_ and the names
// a type-test target is matched by). `string` is in the table because `o is
// string` needs a descriptor to name, even though a string is never boxed (it
// stays a bare bz_string* in an Object slot — see isBoxableValueType).
//
// #2793: this used to be THREE hand-maintained lists — this switch, the `prims[]`
// array in setupBoxDescriptors, and an exclusion list in isBoxableValueType — and
// `decimal` was missing from all three, so every `Object`-typed decimal silently
// answered `false` to every type test (§8.6 requires it to box; the only
// exception §8.6 names is move-only value types, which decimal is not). One
// table now feeds all three, and the switch below is deliberately WITHOUT a
// `default:` so that adding a sema::PrimitiveType enumerator is a -Wswitch
// diagnostic here rather than a silent fourth omission.
#define BZ_BOX_PRIMITIVES(X)                                                   \
    X(Bool, "bool")     X(Char, "char")     X(String, "string")                \
    X(Byte, "byte")     X(SByte, "sbyte")   X(Short, "short")                  \
    X(UShort, "ushort") X(Int, "int")       X(UInt, "uint")                    \
    X(Long, "long")     X(ULong, "ulong")   X(Float, "float")                  \
    X(Double, "double") X(Decimal, "decimal")

static const char* primBoxName(sema::PrimitiveType p) {
    using P = sema::PrimitiveType;
    switch (p) {
#define BZ_BOX_PRIM_CASE(E, N) case P::E: return N;
        BZ_BOX_PRIMITIVES(BZ_BOX_PRIM_CASE)
#undef BZ_BOX_PRIM_CASE
        // Object is the reference root (§8.1) and None is the absence of a
        // primitive — neither is a boxable value, so neither has a box key.
        case P::Object: case P::None: return nullptr;
    }
    return nullptr;
}


// §8.6 / §2.5–§2.6 (#1945): the box-key name for a boxable VALUE-BUILTIN by its
// spelling. The scalar/struct value builtins (DateTime/TimeSpan → i64,
// DateOnly/TimeOnly → i32, Guid → {i64,i64}) box into Object like a record; a
// CancellationToken lowers to a pointer (reference-like) and Range/spans are
// separate value shapes, so none of those are boxed here (not the #1945 defect).
static const char* valueBuiltinBoxNameStr(std::string_view n) {
    if (n == "DateTime")  return "DateTime";
    if (n == "TimeSpan")  return "TimeSpan";
    if (n == "DateOnly")  return "DateOnly";
    if (n == "TimeOnly")  return "TimeOnly";
    if (n == "Guid")      return "Guid";
    return nullptr;
}

// fix #7055 (§32.7 / stdlib §10.0, v0.340): the FFI pointer-sized INTEGER
// value types. `IntPtr`/`UIntPtr` are VALUE types — a machine-word integer,
// i64 on the host — so their NULLABLE form is a nullable value type (§7.2):
// the tagged {i8 hasValue; i64 value} struct, exactly like `DateTime?`.
// They were absent from the nullable-value-builtin family, so `IntPtr?` fell
// through to the BARE i64 lowering and its NULLABILITY WAS DROPPED — `null`
// had no representation, and a cross-module generic method whose type
// parameter is named `IntPtr` published an `i64` return that the importer
// read as a nullable struct: the two modules disagreed on the ABI of one
// symbol, and the call returned a SILENT wrong value.
//
// They are NOT among the boxable value builtins (§8.6: the boxed value
// builtins are the DateTime/TimeSpan/DateOnly/TimeOnly/Guid shapes), so the
// box-key set is left exactly as it was.
static const char* ffiIntegerValueBuiltinName(std::string_view n) {
    if (n == "IntPtr")  return "IntPtr";
    if (n == "UIntPtr") return "UIntPtr";
    return nullptr;
}


// §2.5–§2.6 (#1945/#1954): the value-builtin name (DateTime/TimeSpan/DateOnly/
// TimeOnly/Guid) a TypeRef denotes, resolved across the three shapes value-builtins
// take (builtinClassSym decl with decl==nullptr; declaration-less annotation via
// astNode headName; imported via importedName), IGNORING nullability. Shared by
// valueBuiltinBoxName (which additionally excludes nullable) and
// isNullableValueBuiltinTy (which requires nullable), so the value-builtin name set
// lives in ONE place.
const char* Emitter::valueBuiltinName(const sema::TypeRef* rt) {
    using K = sema::TypeRef::Kind;
    if (!rt || rt->kind != K::Named) return nullptr;
    // (a) builtinClassSym form: a compiler-intrinsic TypeSymbol (decl==nullptr).
    if (rt->declaration) {
        if (rt->declaration->decl) return nullptr;
        if (const char* ffi = ffiIntegerValueBuiltinName(rt->declaration->name))
            return ffi;
        return valueBuiltinBoxNameStr(rt->declaration->name);
    }
    // (b) annotation form: declaration null, name via astNode headName.
    if (rt->astNode && rt->astNode->name && !rt->astNode->name->parts.empty()) {
        if (const char* ffi = ffiIntegerValueBuiltinName(rt->headName()))
            return ffi;
        return valueBuiltinBoxNameStr(rt->headName());
    }
    // (c) imported form: declaration null, no astNode, importedName set.
    if (!rt->importedName.empty()) {
        if (const char* ffi = ffiIntegerValueBuiltinName(rt->importedName))
            return ffi;
        return valueBuiltinBoxNameStr(rt->importedName);
    }
    return nullptr;
}


// §8.6 / §2.5–§2.6 (#1945): the box-key name for a boxable value-builtin TypeRef.
// Nullable is excluded — a `DateTime?` → Object box is a separate shape; a nullable
// value-builtin's tagged-struct layout is keyed by isNullableValueBuiltinTy instead.
const char* Emitter::valueBuiltinBoxName(const sema::TypeRef* rt) {
    if (!rt || rt->nullable) return nullptr;
    const char* n = valueBuiltinName(rt);
    if (n && ffiIntegerValueBuiltinName(n)) return nullptr;
    return n;
}


// §8.6: build the box descriptor (vtable[0] type-tag array) + box vtable globals
// for boxable value types — user records and enums, and the built-in primitives
// + string. A boxed value is `{ vtable*, value-bytes }`; its first word points
// here so `emitIsA` (`*obj` → vtable, `vtable[0]` → descriptor array) recognizes
// the boxed value's dynamic type uniformly with a class instance. For a record
// that implements interfaces (§9.6), the box vtable's interface-method slots are
// filled with the record's implementations so virtual dispatch on a boxed record
// reaches the right method. Runs after declareVtables/setupBuiltinExceptions so
// every interface descriptor (used in a record's descriptor chain) already
// exists.
void Emitter::setupBoxDescriptors() {
    // --- Records & enums: descriptor + box vtable -------------------------
    // Pass A: declare a descriptor-array global for each record/enum (sized by
    // its [self + transitive bases] chain). Records list their interfaces in
    // baseTypes, so `o is IShape` on a boxed Rect works too.
    std::unordered_map<const sema::TypeSymbol*,
                       std::vector<const sema::TypeSymbol*>> supersOf;
    // #1939 (§12.7/§12.9): per-instantiation descriptors of CONCRETE generic
    // interfaces a record implements (`record R : IM<int>`) — the shared-chain
    // enrichment mirroring declareVtables' (see
    // TypeInstantiator::concreteGenericBases).
    std::unordered_map<
        const sema::TypeSymbol*,
        std::vector<std::pair<const sema::TypeSymbol*,
                              std::vector<const sema::TypeRef*>>>>
        extraInstOf;
    // fix #2796 (§8.6 / §2.5 / §2.8.3 rule 4, v0.240): the set of record/enum
    // TypeSymbols this module must be able to BOX is NOT "the ones it declares".
    // §8.6 attaches boxing to the USE — "When a value type is used where `Object`
    // (or an interface implemented by the value type) is expected, the value is
    // **boxed**: a heap-allocated wrapper holds the value." — and §2.5 makes an
    // imported type's use ordinary. A module that `import`s a record and then
    // writes `var o: Object := p;` boxes it HERE, in this artifact, so the
    // descriptor + box vtable have to exist HERE.
    //
    // Imported symbols are owned in a list SEPARATE from ctx_.symbols() (see
    // SemaContext.hpp, whose comment there explains the separation exists so
    // codegen never tries to emit a BODY for an externally-defined symbol), so
    // this loop simply never saw them: descArray_/boxVtable_ had no
    // entry for an imported record, boxVtableFor returned null, and boxValue's
    // `if (!vt) return value;` made the box a SILENT NO-OP. The record's raw
    // bytes were then stored into the Object local and the §28.9 box-release
    // that lowerLocalDecl emits for that slot (gated on isBoxableValueType,
    // which DOES answer true for the imported record) loaded the first 8 bytes
    // of the record — `x=3, y=4` → 0x0000000400000003 — and handed them to
    // bz_box_release: SIGSEGV.
    //
    // The enumeration, not a per-type predicate, is what was local-only, so the
    // fix is to widen the enumeration and leave every gate below untouched:
    // whatever a local record/enum gets, an imported one now gets by the same
    // code on the same terms (Pass B's chain, Pass C's itable/thunks/vtable).
    //
    // ⚠ SCOPE, measured on both sides. This gives the CONSUMER a box identity
    // for an imported record; a value the DEPENDENCY boxed still carries the
    // dependency's own INTERNAL-linkage `bvt$box$<R>`, which no consumer can
    // name, so cross-artifact box identity (#2797) is unchanged and still needs
    // a linkage/ABI decision. #2798 (imported GENERIC class `is`) is a distinct
    // descriptor-identity defect and is also unchanged.
    std::vector<const sema::TypeSymbol*> boxCandidates;
    for (const auto& sym : ctx_.symbols())
        if (auto* ts = dynamic_cast<const sema::TypeSymbol*>(sym.get()))
            boxCandidates.push_back(ts);
    if (ctx_.hasImports())
        for (sema::Symbol* sym : ctx_.importedSymbols())
            if (auto* ts = dynamic_cast<const sema::TypeSymbol*>(sym))
                boxCandidates.push_back(ts);
    for (const sema::TypeSymbol* ts : boxCandidates) {
        // fix #3900 (§35.8, v0.294): a CHOICE joins Record/Enum here so a
        // value-like or borrow-bearing choice gets the same descriptor +
        // box vtable machinery (Pass A-D below are already kind-agnostic —
        // §35.2 "admits of a choice body exactly what an enum body admits",
        // so the interface-itable construction that already serves Enum
        // needs no new code to also serve Choice). Building this for a
        // GENERIC choice too is harmless (never reached, since
        // `isBoxableValueType` declines a generic choice — see its #3900
        // comment); reusing the identical unconditional-build shape records
        // already get for generic records keeps one code path instead of a
        // second, choice-specific gate here.
        if (ts->kind != ast::TypeDeclKind::Record &&
            ts->kind != ast::TypeDeclKind::Enum &&
            ts->kind != ast::TypeDeclKind::Choice)
            continue;
        if (descArray_.count(ts)) continue;  // never overwrite a class/iface
        std::vector<const sema::TypeSymbol*> supers;
        collectTypeAndBases(ts, supers);
        supersOf[ts] = supers;
        extraInstOf[ts] = types_->concreteGenericBases(ts);
        // fix #3302 (§31.4, v0.357): the descriptor carries the type's OWN
        // QUALIFIED NAME one past its null terminator — the layout the class
        // descriptor and the box instantiation descriptor already use. It
        // keeps the descriptor layout uniform across every compiler-generated
        // descriptor (so a name lookup can never read past one that has no
        // name).
        auto* arrTy = llvm::ArrayType::get(
            ptrTy(), supers.size() + extraInstOf[ts].size() + 2);
        // fix #2797 (§2.8.3 rule 4, v0.240): record/enum type descriptors
        // `btd$<R>` need program-wide one-address identity for the same
        // reason #2797 already promotes the box vtable to ExternalLinkage.
        // The descriptor chain the dependency writes into ITS `bvt$box$<R>`
        // contains the dependency's own `btd$<R>` (`internal constant` per
        // the pre-fix state), which has a different address from the
        // consumer's local `btd$<R>` once the program is linked — so a value
        // the dependency boxed can still fail `is Pt` even AFTER the box
        // vtable is in the consumer's `bz$vtable$table` (the discriminator
        // stops mis-firing "string", but `emitIsA`'s descriptor-chain walk
        // finds the wrong address).
        //
        // LinkOnceODR is the right shape: every compilation unit's `btd$<R>`
        // is a deterministic content — `[self, transitive-bases, …, null]`
        // where `self` is `btd$<R>` itself — so the linker can ODR-merge the
        // copies of ONE type into one canonical address (mirrors #2301's
        // `ptd$<nm>` LinkOnceODR precedent). The name carries the type's
        // §2.8.3 rule-3 identity (fix #10783, below), so the merge joins the
        // copies of the SAME declaration and never two unrelated
        // same-named declarations — §2.8.3 rule 3 — while still giving the
        // same type ONE address across artifacts (§2.8.3 rule 4).
        //
        // Applied to BOTH local AND imported records/enums: a record/enum
        // declared in one module and IMPORTED by another must share one
        // descriptor address across artifacts (§2.8.3 rule 4), so the
        // importer's `btd$<R>` (minted here, per #2796, because a local
        // boxing site needs a descriptor to write at vtable[0]) must be
        // ODR-mergeable with the exporter's. The exporter already emits
        // `btd$<R>` from this same code on its own compilation; the names
        // are identical, the contents are identical, and LinkOnceODR merges
        // them into one canonical address.
        //
        // Restricted to public, non-generic records/enums — the same
        // export-gate Pass D applies for class vtables (#2792). A non-public
        // or generic record's descriptor is not exported anywhere; merging
        // its copies would be incorrect if two modules both declared
        // same-named non-public records (which #2796's enumeration lets
        // happen — the importer walks imported symbols too).
        llvm::GlobalValue::LinkageTypes descLinkage =
            llvm::GlobalValue::InternalLinkage;
        if (ts->visibility == ast::Visibility::Public &&
            ts->genericParams.empty()) {
            descLinkage = llvm::GlobalValue::LinkOnceODRLinkage;
        }
        // fix #10783 (§2.8.3 rule 3 / rule 4, §12.7, v0.363): the descriptor
        // global's NAME carries the type's §2.8.3 rule-3 IDENTITY — its
        // declaring module name, its qualified type name and its generic
        // arity — through the EXISTING `mangledTypeName` machinery, exactly
        // as the CLASS/INTERFACE descriptor above already does (`td$` +
        // `mangledTypeName(ts)`, #1488 / #3529 / #10445).
        //
        // WHY THE OLD NAME WAS WRONG. The name was the type's UNQUALIFIED
        // simple name (`btd$Named`), so two modules that each declare a
        // record named `Named` minted the SAME global name — and with
        // LinkOnceODR (public, non-generic) the linker ODR-MERGED their two
        // descriptors into ONE canonical address. `emitIsA` matches a type
        // test by descriptor-POINTER equality, so the merge made the two
        // unrelated types one runtime identity: MEASURED (issue #10783) an
        // `Object`-typed local holding the APP's `Named` answered `True` to
        // the LIBRARY's `x is Named`, and in the reverse direction the two
        // answers were `True|False` where §2.8.3 rule 3 requires
        // `False|True` ("Two modules each declaring a public type of the
        // same name declare two unrelated types").
        //
        // The paragraph above this one argued that "a name that does not
        // carry a module qualifier is what makes the merge sound". That is
        // exactly backwards for two DISTINCT declarations: the merge is sound
        // only when the two copies are the SAME type, and the module
        // qualifier is what tells them apart. The soundness the paragraph
        // meant — one address per type across artifacts — is preserved here
        // because `mangledTypeName` is computed from the SAME `TypeSymbol`
        // facts on BOTH sides: `TypeSymbol::moduleName` is populated at
        // symbol-creation time for local types (SymbolCollection::
        // collectTypeDecl) and for imported ones (ModuleLoader, from the
        // dependency's ModuleMetadata), so the exporter's `btd$ML.Named` and
        // every importer's `btd$ML.Named` are the same symbol with the same
        // contents and still merge — while `btd$App.Named` stays distinct.
        descArray_[ts] = new llvm::GlobalVariable(
            *module_, arrTy, /*isConstant=*/true,
            descLinkage, nullptr,
            // fix #10783 round 1 (the review's F1, §2.8.3 rule 4, v0.363): a
            // PRELUDE type keeps the module-INDEPENDENT name (the base's
            // `btd$<simple name>` spelling), because a prelude declaration is
            // INJECTED into every module and `TypeSymbol::moduleName` for it
            // is the module that happens to carry the copy — so a
            // module-qualified name would give the prelude's copies different
            // symbols and the prelude type would lose its ONE runtime type
            // identity (MEASURED: a cross-module `x is DateTimeKind` answered
            // `False` where §2.8.3 rule 4 requires `True`). A USER type keeps
            // the module-qualified rule-3 identity, so two modules' same-named
            // records/enums stay apart.
            descriptorGlobalName(ts, "btd$", type_identity::mangledTypeName(ts),
                                 std::string(ts->name)));
    }
    // Pass B: fill each descriptor with [self + transitive bases, null]. A base
    // that is itself a record/enum is in descArray_ from Pass A; an interface
    // base is in descArray_ from declareVtables.
    // fix #3020 (#1608): iterate supersOf in NAME order (pointer-keyed map —
    // see declareVtables Pass C for the determinism rationale). Reuse the same
    // sorted key vector for Pass C below.
    std::vector<const sema::TypeSymbol*> boxSupersKeys;
    boxSupersKeys.reserve(supersOf.size());
    for (auto& [k, v] : supersOf) boxSupersKeys.push_back(k);
    std::sort(boxSupersKeys.begin(), boxSupersKeys.end(),
              [](const sema::TypeSymbol* a, const sema::TypeSymbol* b) {
                  return a->name < b->name;
              });
    for (const sema::TypeSymbol* ts : boxSupersKeys) {
        auto& supers = supersOf[ts];
        std::vector<llvm::Constant*> elems;
        for (const sema::TypeSymbol* s : supers) {
            auto it = descArray_.find(s);
            llvm::Constant* d = it != descArray_.end()
                ? llvm::cast<llvm::Constant>(it->second)
                : llvm::ConstantPointerNull::get(ptrTy());
            elems.push_back(d);
        }
        // #1939 (§12.7/§12.9): append the PER-INSTANTIATION descriptors of the
        // concrete generic interfaces this record/enum implements, so a boxed
        // `R : IM<int>` matches the precise `is IM<int>` target (§12.7) and not
        // a sibling `IM<string>` (§12.9). Fallback mirrors declareVtables':
        // never a null before the terminator.
        for (const auto& [bsym, bargs] : extraInstOf[ts]) {
            llvm::GlobalVariable* pid = instanceDescriptorFor(bsym, bargs);
            llvm::Constant* el = pid ? llvm::cast<llvm::Constant>(pid) : nullptr;
            if (!el) {
                auto bit = descArray_.find(bsym);
                el = bit != descArray_.end()
                         ? llvm::cast<llvm::Constant>(bit->second)
                         : llvm::cast<llvm::Constant>(descArray_[ts]);
            }
            elems.push_back(el);
        }
        elems.push_back(llvm::ConstantPointerNull::get(ptrTy()));
        // fix #3302 (§31.4, v0.357): the type's OWN QUALIFIED NAME, one past
        // the null terminator (the descriptor layout the class descriptor and
        // the box instantiation descriptor use).
        elems.push_back(llvm::cast<llvm::Constant>(
            lowerStringLiteral(
                std::string("\"") + spec85QualifiedTypeName(ts) + "\"", false)));
        auto* arrTy = llvm::cast<llvm::ArrayType>(
            descArray_[ts]->getValueType());
        descArray_[ts]->setInitializer(
            llvm::ConstantArray::get(arrTy, elems));
    }
    // Pass C: build each record's box vtable using the new itable layout
    // (CG35-itable, §9.6 / §8.6 / §13). New layout:
    //   [0]=td, [1]=itmap$box$C (null-terminated [td$I, itab$box$C$I, …]),
    //   [2]=Dispose (no-op: boxed value types are runtime-managed, §28.9)
    // Interface dispatch on a boxed record goes through bz_itable_lookup,
    // just like a class. Enums get the same shape (no interface methods).
    //
    // Box thunks: the real record method takes `this` = pointer to the bare
    // record bytes. A boxed record's receiver is the BOX pointer
    // { vtable*, i64 rc, record-bytes } (#422); the record bytes start TWO
    // words in. Each itable entry is a small thunk that advances `this` past
    // both words then tail-calls the real method.

    // fix #6015 (§9.2 / §14.2, v0.338): the itable entry of an interface
    // member SPELLED as one of `Object`'s virtual members. §14.2: such a
    // member "is matched ... by the member that fills the type's `Object`
    // slot", and "on a receiver boxed to the interface the call reaches the
    // witness through the box ...; an argument that is not a boxed value of
    // the type, `null` included, compares unequal". The box's own vtable slot
    // is exactly that member behind exactly that argument test, so the entry
    // forwards to it: load the receiver's vtable (word 0 of the box) and
    // tail-call `vtable[slot]` with the arguments unchanged. Reading the slot
    // off the RECEIVER rather than naming a thunk keeps a generic record's
    // per-instantiation vtable (specializedBoxVtableFor) in charge of its own
    // layout. One forwarder per slot serves every boxed value kind.
    llvm::Function* objectSlotForwarders[kVirtualMethodsBase] = {};
    auto objectSlotForwarder = [&](unsigned slot) -> llvm::Function* {
        if (objectSlotForwarders[slot]) return objectSlotForwarders[slot];
        // The three slots' ABIs, as lowerObjectToString / lowerObjectEquals /
        // lowerObjectGetHashCode call them.
        llvm::FunctionType* fnTy = nullptr;
        const char* nm = nullptr;
        if (slot == kEqualsSlot) {
            fnTy = llvm::FunctionType::get(i1(), {ptrTy(), ptrTy()}, false);
            nm = "bz$boxfwd$equals";
        } else if (slot == kGetHashCodeSlot) {
            fnTy = llvm::FunctionType::get(i32(), {ptrTy()}, false);
            nm = "bz$boxfwd$hash";
        } else {
            fnTy = llvm::FunctionType::get(ptrTy(), {ptrTy()}, false);
            nm = "bz$boxfwd$tostring";
        }
        auto* fwd = llvm::Function::Create(
            fnTy, llvm::Function::InternalLinkage, nm, module_.get());
        llvm::IRBuilder<> fb(llvm::BasicBlock::Create(llvm_, "entry", fwd));
        llvm::Value* vt = fb.CreateLoad(ptrTy(), fwd->getArg(0), "fwd.vt");
        llvm::Value* slotPtr = fb.CreateGEP(
            ptrTy(), vt, {llvm::ConstantInt::get(i32(), slot)}, "fwd.slot");
        llvm::Value* target = fb.CreateLoad(ptrTy(), slotPtr, "fwd.fn");
        std::vector<llvm::Value*> fwdArgs;
        for (llvm::Argument& a : fwd->args()) fwdArgs.push_back(&a);
        fb.CreateRet(fb.CreateCall(fnTy, target, fwdArgs));
        objectSlotForwarders[slot] = fwd;
        return fwd;
    };
    // Does `ms` take exactly one parameter, typed `Object` or `Object?`?
    auto takesOneObject = [&](const sema::MethodSymbol* ms) -> bool {
        if (ms->params.size() != 1) return false;
        auto* ps = dynamic_cast<sema::ParameterSymbol*>(ms->params[0]);
        const sema::TypeRef* pt =
            !ps ? nullptr
                : (ps->declType ? ctx_.resolvedType(*ps->declType)
                                : ps->resolvedDeclType);
        return pt && pt->kind == sema::TypeRef::Kind::Primitive &&
               pt->primitive == sema::PrimitiveType::Object;
    };
    // Which `Object` slot an interface member is spelled as, else 0 (§8.1:
    // `Equals(other: Object?)` — or `Object`, by §11.2's nullability
    // widening — `GetHashCode()`, `ToString()`).
    auto objectSlotSpelling = [&](const sema::MethodSymbol* im) -> unsigned {
        if (im->name == "GetHashCode" && im->params.empty())
            return kGetHashCodeSlot;
        if (im->name == "ToString" && im->params.empty())
            return kToStringSlot;
        return im->name == "Equals" && takesOneObject(im) ? kEqualsSlot : 0u;
    };

    // narrow #5924 item 3 (§9.2 / §35.7, v0.338): the box `Object`-slot
    // thunks of a record or choice that DECLARES its equality pair. Equals,
    // `i1(ptr self, ptr other)`: a null `other`, or one whose word 0 is not
    // the receiver's own vtable (another type, a string — the one-load test
    // boxRecordEqualsThunkCore uses, fix #2980), is unequal without the body
    // running; otherwise the declared `Equals(other: T)` runs on the two
    // payloads (two words past the box header). `this` is the payload's
    // address, as every box thunk passes it; the parameter is the payload's
    // address or its loaded value, per the member's own lowering.
    auto boxDeclaredEqualsThunk = [&](const sema::TypeSymbol* ts,
                                      llvm::Function* userEq) {
        llvm::FunctionType* uty = userEq->getFunctionType();
        auto* fnTy = llvm::FunctionType::get(i1(), {ptrTy(), ptrTy()}, false);
        auto* thunk = llvm::Function::Create(
            fnTy, llvm::Function::InternalLinkage,
            "bz$boxeq$declared$" + std::string(ts->name), module_.get());
        auto* entry   = llvm::BasicBlock::Create(llvm_, "entry", thunk);
        auto* nonNull = llvm::BasicBlock::Create(llvm_, "beq.nonnull", thunk);
        auto* check   = llvm::BasicBlock::Create(llvm_, "beq.check", thunk);
        auto* end     = llvm::BasicBlock::Create(llvm_, "beq.end", thunk);
        llvm::Value* self  = thunk->getArg(0);
        llvm::Value* other = thunk->getArg(1);
        llvm::IRBuilder<> tb(entry);
        tb.CreateCondBr(
            tb.CreateICmpEQ(other, llvm::ConstantPointerNull::get(ptrTy())),
            end, nonNull);
        tb.SetInsertPoint(nonNull);
        tb.CreateCondBr(
            tb.CreateICmpEQ(tb.CreateLoad(ptrTy(), other, "beq.ovtbl"),
                            tb.CreateLoad(ptrTy(), self, "beq.svtbl")),
            check, end);
        tb.SetInsertPoint(check);
        auto payload = [&](llvm::Value* box, unsigned param,
                           const char* nm) -> llvm::Value* {
            llvm::Value* p = tb.CreateGEP(
                ptrTy(), box, {llvm::ConstantInt::get(i32(), 2)}, nm);
            llvm::Type* pty = uty->getParamType(param);
            return pty->isPointerTy() ? p : tb.CreateLoad(pty, p);
        };
        llvm::Value* sv = payload(self, 0, "beq.spay");
        llvm::Value* ov = payload(other, 1, "beq.opay");
        llvm::Value* eq = tb.CreateCall(uty, userEq, {sv, ov}, "beq.user");
        tb.CreateBr(end);
        tb.SetInsertPoint(end);
        auto* phi = tb.CreatePHI(i1(), 3, "beq.res");
        phi->addIncoming(tb.getFalse(), entry);    // other is null
        phi->addIncoming(tb.getFalse(), nonNull);  // other is not a boxed T
        phi->addIncoming(eq, check);               // the declared member
        tb.CreateRet(phi);
        return thunk;
    };
    // GetHashCode, `i32(ptr self)`: the declared `GetHashCode()` on the
    // payload.
    auto boxDeclaredHashThunk = [&](const sema::TypeSymbol* ts,
                                    llvm::Function* userHash) {
        llvm::FunctionType* uty = userHash->getFunctionType();
        auto* fnTy = llvm::FunctionType::get(i32(), {ptrTy()}, false);
        auto* thunk = llvm::Function::Create(
            fnTy, llvm::Function::InternalLinkage,
            "bz$boxhash$declared$" + std::string(ts->name), module_.get());
        llvm::IRBuilder<> tb(llvm::BasicBlock::Create(llvm_, "entry", thunk));
        llvm::Value* p = tb.CreateGEP(
            ptrTy(), thunk->getArg(0), {llvm::ConstantInt::get(i32(), 2)},
            "bhash.pay");
        llvm::Type* pty = uty->getParamType(0);
        tb.CreateRet(tb.CreateCall(
            uty, userHash, {pty->isPointerTy() ? p : tb.CreateLoad(pty, p)}));
        return thunk;
    };
    // fix #6015 (§8.1 / §9.2, v0.338): the two thunks above return the
    // declared member's result AS the slot's own `i1` / `i32`, so they are
    // sound only for a pair declared at exactly the `Object` slot's shape —
    // §8.1's `Equals(other): bool` and `GetHashCode(): int`, the signature
    // §9.2 names ("at `GetHashCode(): int`"). userValueEqualityPair matches
    // by name and parameter list alone: a member returning `int?` / `bool?`
    // (an optional aggregate), or any other type, made the thunk `ret` a
    // value of the wrong type, and the module failed IR verification even
    // where no value of the kind was ever boxed. Whether such a member fills
    // the slot at all is spec-question #6011, so nothing is ruled here: a
    // pair off the exact shape — a return type other than non-nullable
    // `bool` / `int`, a generic or `async` member, an `other` carrying a
    // parameter mode or a default — keeps the structural slots it had before
    // the declared thunks existed. The LLVM signature is checked last, as a
    // backstop, so no declaration can reach a thunk it does not type-check
    // against.
    auto declaredPairFillsObjectSlots = [&](const sema::TypeSymbol* ts,
                                            llvm::Function* eqFn,
                                            llvm::Function* hashFn) -> bool {
        auto returnsExactly = [&](sema::MethodSymbol* ms,
                                  sema::PrimitiveType want) -> bool {
            const sema::TypeRef* rt = sema::methodReturnResolvedType(*ms, ctx_);
            return rt && rt->kind == sema::TypeRef::Kind::Primitive &&
                   !rt->nullable && rt->primitive == want;
        };
        bool eqOk = false;
        bool hashOk = false;
        for (sema::Symbol* sym : ts->members) {
            auto* ms = dynamic_cast<sema::MethodSymbol*>(sym);
            if (!ms) continue;
            auto mit = methodFns_.find(ms);
            if (mit == methodFns_.end()) continue;
            if (mit->second != eqFn && mit->second != hashFn) continue;
            if (!ms->genericParams.empty() || isAsyncMethod(ms)) return false;
            if (mit->second == eqFn) {
                auto* ps = ms->params.size() == 1
                               ? dynamic_cast<sema::ParameterSymbol*>(
                                     ms->params[0])
                               : nullptr;
                if (!ps || !ps->modifier.empty() || ps->hasDefault)
                    return false;
                if (!returnsExactly(ms, sema::PrimitiveType::Bool))
                    return false;
                eqOk = true;
            } else {
                if (!ms->params.empty() ||
                    !returnsExactly(ms, sema::PrimitiveType::Int))
                    return false;
                hashOk = true;
            }
        }
        if (!eqOk || !hashOk) return false;
        llvm::FunctionType* ety = eqFn->getFunctionType();
        llvm::FunctionType* hty = hashFn->getFunctionType();
        return ety->getReturnType() == i1() && ety->getNumParams() == 2 &&
               hty->getReturnType() == i32() && hty->getNumParams() == 1;
    };

    for (const sema::TypeSymbol* ts : boxSupersKeys) {
        auto& supers = supersOf[ts];
        std::unordered_set<const sema::TypeSymbol*> superSet(supers.begin(),
                                                             supers.end());

        // Build itab$box$C$I for each interface I that this record implements.
        std::vector<llvm::Constant*> itmapElems;
        // fix #10612 (§11.1 / §11.2, v0.361): the CONCRETE instantiations of
        // the generic interfaces this record implements — `record R: IA<Item>,
        // IA<string>` reaches IA at TWO arguments, each with its own witness
        // (§11.1) — the per-instantiation itabs below. The ITAB-level
        // predicate (`itabRelaxed`) is the one the class path uses
        // (fix #10561, §12.7): a function-typed argument is concrete for the
        // itab even though the runtime descriptor collapses it (§12.7).
        std::vector<std::pair<const sema::TypeSymbol*,
                              std::vector<const sema::TypeRef*>>>
            boxInsts = types_->concreteGenericBases(
                ts, nullptr, /*itabRelaxed=*/true);
        for (const sema::TypeSymbol* iface : supers) {
            if (iface->kind != ast::TypeDeclKind::Interface) continue;

            // Collect iface's non-static methods in declaration order.
            std::vector<sema::MethodSymbol*> ifaceMethods;
            for (sema::Symbol* m : iface->members) {
                auto* ms = dynamic_cast<sema::MethodSymbol*>(m);
                if (ms && !symbol_queries::isStaticMethod(ms)) ifaceMethods.push_back(ms);
            }
            // §24 (#477 B7): collect iface's sync events in declaration order
            // (after the methods, matching ifaceEventIndex_'s numbering). Even
            // though records cannot declare events themselves, an interface that
            // a record implements may declare events; their slots must be
            // present (as null entries) to keep the property-slot offsets
            // consistent with ifacePropertyGetIndex_.
            // fix #2421 (§24/§2.8.2): eventIsAsync (decl-null fallback) —
            // mirrors the class-side Pass D fix so a record implementing an
            // IMPORTED interface classifies its events identically.
            std::vector<sema::EventSymbol*> ifaceEvents;
            for (sema::Symbol* m : iface->members) {
                auto* es = dynamic_cast<sema::EventSymbol*>(m);
                if (!es) continue;
                if (!eventIsAsync(es)) ifaceEvents.push_back(es);
            }
            // #481 / §13 / §23: collect iface's properties in declaration order
            // (after the events, matching ifacePropertyGetIndex_'s numbering).
            // This was the root cause of the block-form-getter SIGSEGV: Pass C
            // only handled methods, so property slots were absent from the
            // record's box itable and bz_itable_lookup + GEP reached null.
            // #730 / §23.4: include indexers — same member order as Pass 0, so
            // record-box itable slot offsets stay consistent with the class
            // path's ifacePropertyGetIndex_ numbering.
            std::vector<sema::PropertySymbol*> ifaceProps;
            for (sema::Symbol* m : iface->members) {
                auto* ps = dynamic_cast<sema::PropertySymbol*>(m);
                if (ps) ifaceProps.push_back(ps);
            }
            // Skip a wholly empty interface (no methods, events, or properties).
            if (ifaceMethods.empty() && ifaceEvents.empty() &&
                ifaceProps.empty())
                continue;

            // Helper lambda: build a box→record thunk that GEPs past the two
            // header words (vtable*, rc) in the box and tail-calls `realFn`.
            // Signature: (box ptr, extra params…) → return type of realFn.
            // Records are never enums, so only the GEP path is needed here.
            auto makeBoxThunk = [&](llvm::Function* realFn,
                                    const std::string& thunkName) -> llvm::Function* {
                llvm::FunctionType* realFnTy = realFn->getFunctionType();
                // Replace the first param (record ptr) with ptrTy() (box ptr).
                std::vector<llvm::Type*> thunkParamTys;
                thunkParamTys.push_back(ptrTy());  // box ptr
                for (unsigned pi = 1; pi < realFnTy->getNumParams(); ++pi)
                    thunkParamTys.push_back(realFnTy->getParamType(pi));
                auto* thunkFnTy = llvm::FunctionType::get(
                    realFnTy->getReturnType(), thunkParamTys, /*isVarArg=*/false);
                auto* thunk = llvm::Function::Create(
                    thunkFnTy, llvm::Function::InternalLinkage,
                    thunkName, module_.get());
                auto* bb = llvm::BasicBlock::Create(llvm_, "entry", thunk);
                llvm::IRBuilder<> tb(bb);
                // GEP to the record bytes: box + 2 * sizeof(ptr) = +16.
                auto ai = thunk->arg_begin();
                llvm::Value* valSlot = tb.CreateGEP(
                    ptrTy(), &*ai,
                    {llvm::ConstantInt::get(i32(), 2)}, "box.valptr");
                std::vector<llvm::Value*> callArgs{valSlot};
                ++ai;
                for (; ai != thunk->arg_end(); ++ai) callArgs.push_back(&*ai);
                llvm::Value* r = tb.CreateCall(realFnTy, realFn, callArgs);
                if (realFnTy->getReturnType()->isVoidTy())
                    tb.CreateRetVoid();
                else
                    tb.CreateRet(r);
                return thunk;
            };

            // fix #10612 (§11.1 / §11.2, v0.361): the METHOD slot of the box
            // itable for interface method `im` — the box thunk over the
            // record's OWN witness `impl` (§8.6's box receiver: the thunk
            // adapts the box pointer to the record pointer). `suffix` tells
            // the PER-INSTANTIATION itab's thunk from the shared one: the
            // same witness may serve several instantiations, and two
            // instantiations of one interface may need two different
            // witnesses (§11.1: "A generic interface may be listed at two or
            // more instantiations … §11.2's matching rule is applied once
            // per obligation, each under its own instantiation's
            // substitution").
            auto boxMethodSlot = [&](sema::MethodSymbol* im,
                                     sema::MethodSymbol* impl,
                                     const std::string& suffix)
                -> llvm::Constant* {
                llvm::Constant* fp = llvm::ConstantPointerNull::get(ptrTy());
                // fix #6015 (§9.2 / §14.2, v0.338): an interface member
                // spelled as one of `Object`'s virtual members is witnessed
                // by the member filling that `Object` slot. For `Equals` that
                // is the kind's OWN-TYPED member, declared or generated —
                // which findInterfaceImpl's name-and-arity pick handed to the
                // box thunk below as if it took the interface's `Object?`:
                // the thunk forwarded the argument's BOX POINTER into a
                // parameter lowered as the enum's integer or the choice's
                // struct, so an equal payload compared unequal, `null`
                // compared equal to the zero constant, and a choice's body
                // matched on a garbage tag. A kind with no declared member
                // (the generated one is no MethodSymbol) left the entry null,
                // and so did a generated `GetHashCode`/`ToString`: the call
                // jumped to address 0. All three reach the slot instead. A
                // member declared AT the slot's own signature keeps the
                // direct thunk: a declared `GetHashCode()`/`ToString()`, and
                // an `Equals` declared at `Object?` (the spelling §9.2
                // rejects on a value kind, #5924 item 1, while it is still
                // accepted).
                if (unsigned slot = objectSlotSpelling(im)) {
                    if (slot == kEqualsSlot) {
                        impl = nullptr;
                        for (sema::Symbol* m : ts->members) {
                            auto* ms = dynamic_cast<sema::MethodSymbol*>(m);
                            if (ms && !symbol_queries::isStaticMethod(ms) &&
                                ms->name == "Equals" && takesOneObject(ms) &&
                                methodFns_.count(ms)) {
                                impl = ms;
                                break;
                            }
                        }
                    }
                    if (!impl) {
                        return llvm::cast<llvm::Constant>(
                            objectSlotForwarder(slot));
                    }
                }
                if (impl) {
                    auto mit = methodFns_.find(impl);
                    if (mit != methodFns_.end()) {
                        llvm::Function* real = mit->second;
                        llvm::FunctionType* realFnTy = real->getFunctionType();
                        // §10 / §8.6 / §13 / #435: box thunks adapt
                        // interface dispatch (box ptr as `this`) to the
                        // underlying method's calling convention.
                        //
                        // For RECORDS: `this` is a pointer to the bare
                        // record bytes. The box is { vtable*, i64 rc,
                        // record-bytes }; record bytes start two words in
                        // (offset 16). The thunk GEPs past the two header
                        // words and passes the resulting pointer.
                        //
                        // For ENUMS: `this` is the i32 enum value itself
                        // (§10, CG30). The box stores the i32 at offset 16
                        // (two words from the box base, same layout).
                        // The thunk must LOAD the i32 from that slot and
                        // pass it by value — a GEP with an i32 base is
                        // malformed IR (IR verifier failure, #435).
                        //
                        // In both cases the thunk's external signature
                        // (seen by the interface caller) has ptrTy() as the
                        // first parameter, matching the interface method ABI.
                        bool isEnumImpl =
                            ts->kind == ast::TypeDeclKind::Enum;
                        // Build the thunk's own function type: replace the
                        // first param with ptrTy() (box pointer). Param
                        // types 1..N are unchanged.
                        std::vector<llvm::Type*> thunkParamTys;
                        thunkParamTys.push_back(ptrTy());  // box ptr
                        for (unsigned pi = 1;
                             pi < realFnTy->getNumParams(); ++pi)
                            thunkParamTys.push_back(
                                realFnTy->getParamType(pi));
                        auto* thunkFnTy = llvm::FunctionType::get(
                            realFnTy->getReturnType(), thunkParamTys,
                            /*isVarArg=*/false);
                        auto* thunk = llvm::Function::Create(
                            thunkFnTy, llvm::Function::InternalLinkage,
                            "bz$boxthunk$" + std::string(ts->name) + "$" +
                                std::string(im->name) + suffix,
                            module_.get());
                        auto* bb = llvm::BasicBlock::Create(llvm_, "entry",
                                                            thunk);
                        llvm::IRBuilder<> tb(bb);
                        std::vector<llvm::Value*> callArgs;
                        auto ai = thunk->arg_begin();
                        // GEP to the value slot: box + 2 * sizeof(ptr) = +16.
                        llvm::Value* valSlot = tb.CreateGEP(
                            ptrTy(), &*ai,
                            {llvm::ConstantInt::get(i32(), 2)}, "box.valptr");
                        if (isEnumImpl) {
                            // §10 / §10.3 / #435 (#740): enum `this` is its
                            // underlying integer by value (default i32) — load it
                            // from the box's value slot at that width.
                            llvm::Value* enumVal = tb.CreateLoad(
                                enumLlvmType(ts), valSlot, "box.enumval");
                            callArgs.push_back(enumVal);
                        } else {
                            // Record: pass the pointer to the value slot
                            // as the record `this`.
                            callArgs.push_back(valSlot);
                        }
                        ++ai;
                        for (; ai != thunk->arg_end(); ++ai)
                            callArgs.push_back(&*ai);
                        llvm::Value* r = tb.CreateCall(realFnTy, real,
                                                       callArgs);
                        if (realFnTy->getReturnType()->isVoidTy())
                            tb.CreateRetVoid();
                        else
                            tb.CreateRet(r);
                        fp = thunk;
                    }
                } else if (isSynthesizedIEquatableEquals(im, ts)) {
                    // fix #5068 (§9.1 / stdlib §2.9, v0.307): the record's
                    // `IEquatable<T>.Equals` witness is the SYNTHESIZED
                    // `Equals(T)` ("the synthesized `Equals(T)` is what
                    // satisfies a declared `IEquatable<T>` conformance"),
                    // which has no MethodSymbol for findInterfaceImpl to
                    // find. The slot used to stay null, so dispatch through
                    // an `IEquatable<Point>` reference called address 0
                    // (SIGSEGV). Fill it with a structural-equality thunk.
                    fp = boxRecordIEquatableEqualsThunk(
                        ts, "bz$boxieq$" + std::string(ts->name));
                }
                return fp;
            };
            std::vector<llvm::Constant*> itabElems;
            // The witness the SHARED itable holds per interface method — the
            // pick the per-instantiation itable below starts from (and the one
            // it keeps where an instantiation has no witness of its own).
            std::vector<sema::MethodSymbol*> sharedImpls;
            for (sema::MethodSymbol* im : ifaceMethods) {
                sema::MethodSymbol* impl = witnesses_->findInterfaceImpl(ts, im);
                sharedImpls.push_back(impl);
                itabElems.push_back(boxMethodSlot(im, impl, ""));
            }
            // §24 (#477 B7): append null slots for interface events. Records
            // cannot declare or back interface events; the slots must be present
            // so property GEP offsets (ifacePropertyGetIndex_) stay correct.
            for (sema::EventSymbol* ie : ifaceEvents) {
                (void)ie;  // slot present for index consistency; record has no event backing
                itabElems.push_back(llvm::ConstantPointerNull::get(ptrTy()));
            }
            // #481 / §13 / §23 (block-form getter fix): append getter (and
            // setter) box-thunks for each interface property. The thunk GEPs
            // past the box header to reach the record bytes, then calls the
            // uniform accessor function (ensurePropertyAccessorFn) which handles
            // arrow, block, and auto-property bodies. This mirrors Pass D (class
            // itable) but adapted for the record-box receiver shape.
            //
            // Ensure the record struct layout (and fieldIndex_) is populated
            // before calling ensurePropertyAccessorFn: block/arrow getter
            // bodies access fields via fieldIndex_, which recordStruct()
            // populates lazily. Pass C runs before method bodies are emitted,
            // so fieldIndex_ may not yet exist for this record type.
            // classStruct routes to recordStruct for records (§9.4) and, as
            // of fix #4114 (§35.1/§35.8), to choiceStruct for choices — this
            // loop also runs for `ts` a Choice (fix #3900 widened Pass C to
            // Record/Enum/Choice alike). Before #4114, classStruct had no
            // Choice branch and fell through to its generic class-layout
            // path, building and CACHING a bogus zero-field `{vtable*,
            // disposed-flag}` struct into the structs_ map that
            // choiceStruct() itself reads — poisoning every later
            // choiceStruct(ts) call for this type (e.g. boxToStringThunk's
            // default-ToString synthesis) for the rest of codegen.
            classStruct(ts);
            for (sema::PropertySymbol* ip : ifaceProps) {
                // #730 / §23.4: a record's interface-indexer slot holds a box
                // thunk over the record's concrete indexer accessor (the thunk
                // GEPs past the box header to the record bytes, then forwards
                // the index params / value). NOT routed through #2449's
                // indexerItableAccessor: §9.6 forbids a record from deriving
                // from a class ("records may only implement interfaces",
                // confirmed by probe — `record R: Base` where `Base` is a
                // class is a compile error), so #2442's base-class walk in
                // classIndexerImplementing never finds a base for a record
                // `ts` — `iimpl` here is always a member declared directly
                // on `ts`, which is always LOCAL, so `iimpl->decl` is always
                // a real ast::PropertyDecl and ensureIndexerGetterFn/
                // -SetterFn (below) always succeed on their own.
                if (ip->isIndexer) {
                    const sema::PropertySymbol* iimpl =
                        classIndexerImplementing(ts, ip);
                    llvm::Constant* getFp =
                        llvm::ConstantPointerNull::get(ptrTy());
                    if (iimpl)
                        if (llvm::Function* acc = ensureIndexerGetterFn(ts, iimpl))
                            getFp = makeBoxThunk(acc,
                                "bz$boxidxget$" + std::string(ts->name) + "$" +
                                std::string(iface->name));
                    itabElems.push_back(getFp);
                    if (propertyHasSetter(ip)) {
                        llvm::Constant* setFp =
                            llvm::ConstantPointerNull::get(ptrTy());
                        if (iimpl)
                            if (llvm::Function* acc =
                                    ensureIndexerSetterFn(ts, iimpl))
                                setFp = makeBoxThunk(acc,
                                    "bz$boxidxset$" + std::string(ts->name) +
                                    "$" + std::string(iface->name));
                        itabElems.push_back(setFp);
                    }
                    continue;
                }
                sema::PropertySymbol* impl =
                    classPropertyByName(ts, ip->name);
                llvm::Constant* getFp =
                    llvm::ConstantPointerNull::get(ptrTy());
                if (impl) {
                    if (llvm::Function* acc =
                            ensurePropertyAccessorFn(ts, impl, /*isSet=*/false)) {
                        // fix #4952: normalize BEFORE box-adapting — makeBoxThunk
                        // is a pure receiver-ABI adapter, a tail call that passes
                        // the return value through unchanged, so composing the
                        // two in this order gives a boxed-record interface
                        // getter the same +1 guarantee as a class's.
                        acc = ensureVirtualStringGetterOwnershipThunk(impl, acc,
                                           /*allowNullableResult=*/true);  // fix #5320
                        std::string thunkName =
                            "bz$boxpropget$" + std::string(ts->name) + "$" +
                            std::string(ip->name);
                        getFp = makeBoxThunk(acc, thunkName);
                    }
                } else if (sema::FieldSymbol* pfs =
                               classPositionalFieldProperty(ts, ip->name)) {
                    // #815 / §9.1: a POSITIONAL record field backs the interface
                    // property (it generates a public read-only property but is a
                    // FieldSymbol, not a PropertySymbol). Emit a struct-GEP+load
                    // getter and box-thunk it so interface dispatch reaches the
                    // field value instead of a null itable slot (which SIGSEGV'd).
                    if (llvm::Function* acc =
                            ensurePositionalFieldGetterFn(ts, pfs)) {
                        getFp = makeBoxThunk(
                            acc, "bz$boxposfieldget$" + std::string(ts->name) +
                                     "$" + std::string(ip->name));
                    }
                }
                itabElems.push_back(getFp);
                if (propertyHasSetter(ip)) {
                    llvm::Constant* setFp =
                        llvm::ConstantPointerNull::get(ptrTy());
                    if (impl) {
                        if (llvm::Function* acc = ensurePropertyAccessorFn(
                                ts, impl, /*isSet=*/true)) {
                            std::string thunkName =
                                "bz$boxpropset$" + std::string(ts->name) +
                                "$" + std::string(ip->name);
                            setFp = makeBoxThunk(acc, thunkName);
                        }
                    }
                    itabElems.push_back(setFp);
                }
            }
            // fix #2506 (§23.3/§28.9, v0.236): append the trailing owner-kind
            // flag — NULL here because a RECORD implementor's auto-property
            // setter body keeps the pre-fix PLAIN STORE (ensurePropertyAccessorFn's
            // retain/release is class-gated; §9/§9.7 — a record's reference
            // fields are borrows with no independent +1 and no disposer), so
            // lowerVirtualPropertySet's itable branch must NOT release a direct
            // +1 producer (that would drop the field's only reference → UAF,
            // the live failure #2490's own adversarial pass found for the
            // direct-set record case). The read site compares this word to
            // null; null ⇒ box/record ⇒ skip the release. Index ==
            // ifaceItabSlotCount_[iface] (== itabElems.size() before this
            // append), identical to the class itable's flag position.
            itabElems.push_back(llvm::ConstantPointerNull::get(ptrTy()));
            auto* itabArrTy = llvm::ArrayType::get(ptrTy(), itabElems.size());
            auto* itabGV = new llvm::GlobalVariable(
                *module_, itabArrTy, /*isConstant=*/true,
                llvm::GlobalValue::InternalLinkage,
                llvm::ConstantArray::get(itabArrTy, itabElems),
                "itab$box$" + std::string(ts->name) + "$" +
                    std::string(iface->name));

            // fix #10612 (§11.1 / §11.2, v0.361): a RECORD implementing a
            // generic interface at TWO OR MORE instantiations (`record R:
            // IA<Item>, IA<string>`) has a DIFFERENT witness per
            // instantiation — §11.1: "A generic interface may be listed at two
            // or more instantiations … §11.2's matching rule is applied once
            // per obligation, each under its own instantiation's
            // substitution" — but the single itab above holds ONE witness per
            // method, so a call through the SECOND instantiation ran the
            // FIRST one's witness (issue #10612: `b.Get("abcd")` through
            // `IA<string>` answered 3 — the `Item` witness reading the string
            // as an `Item` — where §11.2 requires 403).
            //
            // The CLASS path already answers this (fix #5115 / #10561,
            // §11.1 / §11.2, v0.313 / v0.361): one itab per instantiation,
            // keyed in the itmap by that instantiation's ITAB KEY
            // (ifaceInstItabKey, LinkOnceODR so the importer and the exporter
            // agree on one address), placed BEFORE the shared td$I entry. The
            // dispatch site asks for the instantiation's key first and falls
            // back to the shared entry (bz_itable_lookup_inst), so a
            // single-instantiation implementor is unaffected. The box itmap
            // now carries the same per-instantiation entries, so a call
            // through `IA<string>` reaches the `IA<string>` witness.
            if (!iface->genericParams.empty() && !ifaceMethods.empty()) {
                std::vector<std::pair<llvm::GlobalVariable*,
                                      std::vector<const sema::TypeRef*>>>
                    insts;
                std::unordered_set<llvm::GlobalVariable*> seenInst;
                for (auto& [bsym, bargs] : boxInsts) {
                    if (bsym != iface) continue;
                    llvm::GlobalVariable* instKey =
                        ifaceInstItabKey(iface, bargs);
                    if (!instKey) continue;
                    if (seenInst.insert(instKey).second)
                        insts.emplace_back(instKey, bargs);
                }
                // One instantiation alone keeps the shared itab: the shared
                // pick IS that instantiation's witness then (§11.2's matching
                // rule has one obligation to satisfy). Two or more need one
                // table each.
                if (insts.size() >= 2) {
                    unsigned instIdx = 0;
                    for (auto& [instKey, bargs] : insts) {
                        // The event / property / owner-kind slots are the
                        // shared ones (they do not depend on the
                        // instantiation); only the METHOD slots differ.
                        std::vector<llvm::Constant*> instElems = itabElems;
                        for (std::size_t mi = 0; mi < ifaceMethods.size();
                             ++mi) {
                            sema::MethodSymbol* im = ifaceMethods[mi];
                            // §9.2's `Object` slots are the kind's own, not
                            // the instantiation's — the shared slot stands.
                            if (objectSlotSpelling(im)) continue;
                            sema::MethodSymbol* impl =
                                witnesses_->findInterfaceImplAt(ts, im, bargs);
                            if (!impl) continue;   // keep the shared pick
                            if (impl == sharedImpls[mi]) continue;  // same one
                            instElems[mi] = boxMethodSlot(
                                im, impl, "$inst" + std::to_string(instIdx));
                        }
                        auto* instGV = new llvm::GlobalVariable(
                            *module_, itabArrTy, /*isConstant=*/true,
                            llvm::GlobalValue::InternalLinkage,
                            llvm::ConstantArray::get(itabArrTy, instElems),
                            "itab$box$" + std::string(ts->name) + "$" +
                                std::string(iface->name) + "$inst" +
                                std::to_string(instIdx));
                        itmapElems.push_back(instKey);
                        itmapElems.push_back(
                            llvm::ConstantExpr::getPointerCast(instGV,
                                                               ptrTy()));
                        ++instIdx;
                    }
                }
            }

            auto dit2 = descArray_.find(iface);
            if (dit2 != descArray_.end()) {
                itmapElems.push_back(
                    llvm::cast<llvm::Constant>(dit2->second));
                itmapElems.push_back(
                    llvm::ConstantExpr::getPointerCast(itabGV, ptrTy()));
            }
        }
        // Per §29.1: a boxed value that is a source names its `GetEnumerator`
        // as an instance of a class does (`itmapWithEnumerator`). Only a
        // type that IS a source gets the entry: a member called
        // `GetEnumerator` on a type that implements nothing is no reason.
        // `userEnumerable` does not take a value type, so the member is asked
        // for here.
        sema::TypeRef boxed;
        boxed.kind = sema::TypeRef::Kind::Named;
        boxed.declaration = const_cast<sema::TypeSymbol*>(ts);
        if (sema::userEnumerableElemType(&boxed, &ctx_)) {
            sema::MethodSymbol* get =
                witnesses_->getEnumeratorOf(ts, /*orAbstract=*/false);
            llvm::Function* getFn = nullptr;
            if (get && !isAsyncMethod(get)) {
                GenericRecvSubstGuard bindings(this, &boxed, get->parent);
                getFn = instanceMemberFn(get);
            }
            if (!ts->genericParams.empty()) {
                // The box of a generic record or choice has a wrong layout
                // (#6096, #6188), which its `GetEnumerator` would read. Its
                // entry stops the program and names the type; a consumer
                // that sees no other implementer is refused at compile time
                // (`userEnumerable`).
                auto [key, sourceTable] = enumerators_->refusedSource(
                    "itmap$box$" + std::string(ts->name),
                    "not yet implemented: a boxed `" + std::string(ts->name) +
                        "` cannot be enumerated through an interface, because "
                        "the box of a generic record or choice has a wrong "
                        "layout (#6096, #6188)");
                itmapElems.push_back(key);
                itmapElems.push_back(sourceTable);
            } else if (getFn && getFn->arg_size() == 1 &&
                       getFn->getReturnType()->isPointerTy()) {
                auto [key, sourceTable] = enumerators_->boxedSource(
                    "itmap$box$" + std::string(ts->name), getFn, 2);
                itmapElems.push_back(key);
                itmapElems.push_back(sourceTable);
            } else {
                // As for a class (`itmapWithEnumerator`): refused here, not
                // at run time.
                ctx_.diagnostics().report(
                    Severity::Error, ts->declLoc,
                    "not yet implemented: `" + std::string(ts->name) +
                        "` implements `IEnumerable<T>` and the compiler "
                        "cannot name its `GetEnumerator` for a value of an "
                        "interface type (§29.2)");
            }
        }
        // Null terminator.
        itmapElems.push_back(llvm::ConstantPointerNull::get(ptrTy()));
        auto* itmapArrTy = llvm::ArrayType::get(ptrTy(), itmapElems.size());
        auto* boxItmapGV = new llvm::GlobalVariable(
            *module_, itmapArrTy, /*isConstant=*/true,
            llvm::GlobalValue::InternalLinkage,
            llvm::ConstantArray::get(itmapArrTy, itmapElems),
            "itmap$box$" + std::string(ts->name));

        // Vtable (§8.6/§8.5 #417 + §9.6 #946): [0]=td, [1]=itmap$box$C,
        // [2]=Dispose (no-op), [3]=ToString (synthesized record/enum form, or
        // user override), [4]=Equals, [5]=GetHashCode (box defaults — see below).
        std::vector<llvm::Constant*> elems(kBoxVTableSlots,
                                           llvm::ConstantPointerNull::get(
                                               ptrTy()));
        elems[0] = descArray_[ts];
        elems[1] = llvm::ConstantExpr::getPointerCast(boxItmapGV, ptrTy());
        if (builtinDisposeFn_) elems[2] = builtinDisposeFn_;
        elems[kToStringSlot] = boxToStringThunk(ts);
        // §37.8: a generic declaration's boxes get theirs per instantiation
        // (specializedBoxVtableFor).
        if (ts->genericParams.empty()) {
            auto boxed = std::make_unique<sema::TypeRef>();
            boxed->kind = sema::TypeRef::Kind::Named;
            boxed->declaration = const_cast<sema::TypeSymbol*>(ts);
            elems[kBoxPayloadOwnerSlot] =
                boxPayloadOwner(types_->adopt(std::move(boxed)));
        }
        // §9.1 / §9.6 (#961): structural Equals / GetHashCode for boxed
        // records and enums so an Object-typed receiver gets value-semantics
        // equality (§9.1: field-by-field for records; underlying-integer for
        // enums) rather than reference identity (§8.3 default).
        //
        // fix #3900 (§35.7/§35.8, v0.294): a CHOICE's structural `=`/
        // `GetHashCode` is defined ONLY for an auto-hashable (value-like,
        // every payload admissible) choice — §35.7: "a homogeneous `=`/`<>`
        // overload disqualifies the choice … and [§25.2]'s co-declaration
        // rule then supplies the equality surface" and, separately, "[a]
        // choice that is not auto-hashable — any borrow-bearing or owning
        // choice … draws [§9.2]'s use-site compile error on `=`, `<>`, and
        // direct `Equals`/`GetHashCode` calls". So an auto-hashable choice
        // and a choice "declaring user equality" are mutually exclusive
        // (never both), and the direct-call surface for a choice that is
        // neither is a compile ERROR — a case the boxed dynamic-dispatch
        // path cannot reject at compile time the same way (the static
        // receiver type is `Object`/an interface). Route it to the ordinary
        // §8.3 Object default (reference/box identity) instead of guessing
        // at a structural comparison the direct-call surface itself never
        // allows: sound, never crashes, matches what any other type with no
        // Equals/GetHashCode override already gets at this slot. Calling a
        // user-declared homogeneous `Equals(T)`/`GetHashCode` pair from the
        // BOXED path (the "declares user equality" rescue) is a narrower,
        // separate gap left declined here — filed as a follow-up.
        bool choiceNeedsDefaultEquals =
            ts->kind == ast::TypeDeclKind::Choice &&
            !sema::isAutoEqualityBearingChoice(ts, ctx_);
        // narrow #5924 item 3 (§9.2 / §35.7, v0.338): a record's or a
        // choice's DECLARED own-typed `Equals` with `GetHashCode` fills the
        // box's `Object` slots — "the one member that fills the kind's
        // `Object` slot", and through the slot "the member runs only on a
        // `T` payload and any other argument compares unequal without the
        // body running" (§9.2). The structural thunks below consult no user
        // member, so a boxed value answered by its fields while a direct
        // call, a hash container and an interface-dispatched `GetHashCode`
        // answered by the declaration. An enum's thunks already reach its
        // declared members (emitEnumEquals / emitEnumHashCode, §10.5).
        // Non-generic kinds only: a generic record's slots are filled per
        // instantiation (specializedBoxVtableFor) and stay as they were.
        llvm::Function* declaredEq = nullptr;
        llvm::Function* declaredHash = nullptr;
        bool declaredPair =
            (ts->kind == ast::TypeDeclKind::Record ||
             ts->kind == ast::TypeDeclKind::Choice) &&
            ts->genericParams.empty() &&
            userValueEqualityPair(ts, declaredEq, declaredHash) &&
            declaredPairFillsObjectSlots(ts, declaredEq, declaredHash);
        if (declaredPair) {
            elems[kEqualsSlot]      = boxDeclaredEqualsThunk(ts, declaredEq);
            elems[kGetHashCodeSlot] = boxDeclaredHashThunk(ts, declaredHash);
        } else if (choiceNeedsDefaultEquals) {
            elems[kEqualsSlot]      = boxDefaultEqualsThunk();
            elems[kGetHashCodeSlot] = boxDefaultHashCodeThunk();
        } else {
            elems[kEqualsSlot]      = boxRecordEqualsThunk(ts);
            elems[kGetHashCodeSlot] = boxRecordHashThunk(ts);
        }
        auto* arrTy = llvm::ArrayType::get(ptrTy(), elems.size());
        // fix #2797 (§2.8.3 rule 4, v0.240): for a record/enum LOCAL to this
        // module that is PUBLIC and NON-GENERIC, promote the box vtable to
        // ExternalLinkage and give it a module-QUALIFIED name. Without this,
        // the exporter's `bvt$box$<R>` is `d` (Internal) in the .o,
        // unreachable from any other artifact, and the consumer's
        // `bz$vtable$table` cannot list it — so a value the dependency boxed
        // is misreported as a string at every discriminator site
        // (`is`/§19 pattern/`ToString`/`Equals` wrong; the same mechanism as
        // #2792, but no escape hatch because a box vtable has no inherent
        // "declare me in the importer" path). The qualified name avoids the
        // "two modules both boxing same-named records" collision #1488's
        // `vt$<module>.<Type>` already resolves for class vtables.
        // Visibility matches the gate Pass D applies when it DEFINES the
        // corresponding class vtable (#2792): non-public and generic vtables
        // stay internal (their symbols are not exported anywhere).
        //
        // IMPORTANT — gate on LOCAL types only. The IMPORTER side of #2796's
        // box-vtable fix also walks this loop (the `importedSymbols` arm of
        // `boxCandidates`), minting its OWN box vtable for an imported record
        // so a local boxing site has a vtable to point at. That local copy
        // must stay InternalLinkage (the consumer declares the EXPORTER's
        // `bvt$box$<module>.<R>` separately, in declareVtables below), so
        // giving the importer's local copy ExternalLinkage here would
        // produce a duplicate-symbol error at link time.
        llvm::GlobalValue::LinkageTypes boxLinkage =
            llvm::GlobalValue::InternalLinkage;
        std::string boxVtName =
            "bvt$box$" + std::string(ts->name);
        if (!ctx_.isImported(ts) &&
            ts->visibility == ast::Visibility::Public &&
            ts->genericParams.empty()) {
            boxLinkage = llvm::GlobalValue::ExternalLinkage;
            boxVtName = "bvt$box$" + type_identity::mangledTypeName(ts);
        }
        boxVtable_[ts] = new llvm::GlobalVariable(
            *module_, arrTy, /*isConstant=*/true,
            boxLinkage,
            llvm::ConstantArray::get(arrTy, elems),
            boxVtName);
        allVtables_.push_back(boxVtable_[ts]);  // §8.6 #417
    }

    // --- Primitives: descriptor + box vtable ------------------------------
    // Each boxable value primitive gets a 2-element descriptor [self, null] and
    // a vtable matching the uniform class/box prefix (§8.6/§8.5 #417):
    //   [0]=descriptor (read by emitIsA for `o is int`),
    //   [1]=itmap (null — primitives implement no user interface),
    //   [2]=Dispose (no-op — boxed primitives are runtime-managed, §28.9),
    //   [3]=ToString (loads the box payload, formats it).
    // (string is included so the descriptor exists for `o is string`'s target,
    // but a string is NOT boxed — it stays a bare bz_string* in an Object slot,
    // recognized via bz_obj_is_string; see lowerTypeTest / lowerObjectToString.)
    using P = sema::PrimitiveType;
    // #2793: derived from the ONE box-primitive table next to primBoxName, not
    // re-listed here — the two copies drifted and `decimal` fell out of this one.
    static const P prims[] = {
#define BZ_BOX_PRIM_ELEM(E, N) P::E,
        BZ_BOX_PRIMITIVES(BZ_BOX_PRIM_ELEM)
#undef BZ_BOX_PRIM_ELEM
    };
    for (P p : prims) {
        const char* nm = primBoxName(p);
        if (!nm || primBoxDesc_.count(nm)) continue;
        auto* descTy = llvm::ArrayType::get(ptrTy(), 2);
        // #2301 / §2.8.3 rule 4 / §8.6 / §28.9: LinkOnceODR (not Internal) —
        // every compilation unit previously minted its OWN private `ptd$int`
        // (etc.); §2.8.3 rule 4 wants ONE runtime type identity program-wide,
        // and two InternalLinkage copies are two distinct addresses. ODR-
        // safety: the initializer is `{self, null}` — deterministic and
        // identical in every module (a compiler-fixed primitive name, not a
        // user declaration, so no cross-module name collision risk either;
        // mirrors the btd$<name> LinkOnceODR precedent above). The address
        // stays significant (no unnamed_addr) — every reader must land on the
        // SAME storage.
        //
        // VERIFICATION NOTE (honest, not a closure claim): applying ONLY this
        // linkage change and re-running #2301's own repro (LibX.MakeBox/
        // TakeBox boxing/testing `int` across two artifacts) still prints
        // `0|1|0`, not the expected `1|1|1` — confirmed via `nm` that both
        // objects now emit `ptd$int` as `V` (weak/ODR, merges at link) and the
        // link succeeds with no duplicate-definition error, so THIS specific
        // descriptor is provably deduplicated — yet the observable symptom is
        // UNCHANGED. The box VTABLE `pvt$<nm>` (below) was the residual —
        // every compilation unit emitted its OWN `pvt$Int_<module>` with
        // `InternalLinkage`, and `bz_obj_is_string`'s `bz$vtable$table`
        // discriminator is per-module, so a box carrying another module's
        // `pvt$Int_<module>` was mis-classified as a string and `emitIsA`
        // never ran for it. The #2301 fix pairs THIS descriptor's
        // `LinkOnceODRLinkage` with the matching `LinkOnceODRLinkage` on
        // `pvt$<nm>` itself AND on every thunk the vtable's initializer
        // references (Dispose, ToString, Equals, GetHashCode — their bodies
        // are deterministic per primitive, so ODR-mergeable; see each thunk's
        // matching comment). One address per box vtable program-wide → both
        // modules' `bz$vtable$table`s list that merged address → the
        // discriminator correctly identifies cross-module boxes as not-string
        // → `emitIsA` walks the (already-merged) `ptd$<prim>` chain → match.
        // (The matching comment on the `pvt$<nm>` creation below carries the
        // ODR-safety derivation; the comment on each thunk lists its
        // byte-identicality rationale.)
        auto* desc = new llvm::GlobalVariable(
            *module_, descTy, /*isConstant=*/true,
            llvm::GlobalValue::LinkOnceODRLinkage, nullptr,
            std::string("ptd$") + nm);
        desc->setInitializer(llvm::ConstantArray::get(
            descTy, {desc, llvm::ConstantPointerNull::get(ptrTy())}));
        primBoxDesc_[nm] = desc;
        // ToString thunk for every boxable primitive (not string — string has
        // no box payload; its ToString-through-Object is identity, handled
        // separately). The null at slot 3 for string keeps the prefix uniform.
        llvm::Constant* tostr =
            (p == P::String)
                ? static_cast<llvm::Constant*>(
                      llvm::ConstantPointerNull::get(ptrTy()))
                : primBoxToStringThunk(p, nm);
        // §9.1 / §9.6 (#961): primitive box vtable with structural Equals /
        // GetHashCode so an Object-typed receiver gets value-semantics equality
        // and hash rather than reference identity. String has no box payload
        // (it stays a bare bz_string* in an Object slot) so it keeps the
        // default reference/identity thunks (the box vtable exists only for
        // the descriptor but the vtable is never dispatched through for a
        // string operand — lowerObjectEquals/GetHashCode's bz_obj_is_string
        // branch intercepts it first).
        llvm::Constant* eqThunk  = (p == P::String)
            ? boxDefaultEqualsThunk()
            : primBoxEqualsThunk(p, nm);
        llvm::Constant* hashThunk = (p == P::String)
            ? boxDefaultHashCodeThunk()
            : primBoxHashThunk(p, nm);
        // §8.6 / §5.1 (#1311): a boxable VALUE primitive (not string — string
        // is a class reaching Object/interface through the class itable path)
        // implements IComparable<T>/IEquatable<T> (stdlib §9.1–§9.5). Build an
        // itable/itmap so dispatch on a builtin generic interface variable
        // holding the boxed primitive reaches a real CompareTo/Equals; null
        // itmap (the previous behaviour) crashed itable lookup (bz_itable_lookup
        // dereferenced the null vtable[1]). Mirrors ensureSpanBoxVtable.
        llvm::Constant* itmapSlot = llvm::ConstantPointerNull::get(ptrTy());
        if (p != P::String) {
            if (llvm::GlobalVariable* itmap = buildPrimBoxItmap(p, nm))
                itmapSlot = llvm::ConstantExpr::getPointerCast(itmap, ptrTy());
        }
        std::vector<llvm::Constant*> vtElems(kBoxVTableSlots,
            llvm::ConstantPointerNull::get(ptrTy()));
        vtElems[0] = desc;
        vtElems[1] = itmapSlot;  // itmap (interfaces the primitive implements)
        if (builtinDisposeFn_)
            vtElems[2] = llvm::cast<llvm::Constant>(builtinDisposeFn_);  // Dispose
        vtElems[3] = tostr;          // ToString
        vtElems[4] = eqThunk;        // Equals
        vtElems[5] = hashThunk;      // GetHashCode
        auto* vtTy = llvm::ArrayType::get(ptrTy(), kBoxVTableSlots);
        // #2301 (§8.6 / §2.8.3 rule 4): LinkOnceODR (matching the descriptor
        // above and the per-slot thunks — `builtinDisposeFn_`,
        // `primBox{ToString,Equals,Hash}Thunk`, and the empty itmap all now
        // emit as LinkOnceODR). The vtable initializer `{descriptor, itmap,
        // Dispose, ToString, Equals, GetHashCode}` is byte-identical in every
        // compilation unit (the descriptor is shared; the thunks' bodies are
        // deterministic; the itmap is empty/constant), so ODR-mergeable. ONE
        // address per box vtable program-wide → `bz$vtable$table` lists that
        // merged address in BOTH modules → `bz_obj_is_string` correctly
        // recognises a cross-module box → `emitIsA` runs and `o is int`
        // answers true (the headline #2301 symptom). `pvt$<nm>` is therefore
        // the load-bearing piece, not just slot [0] as the original issue
        // hypothesised — every reader (the discriminator AND `emitIsA`) must
        // land on the SAME storage.
        primBoxVtable_[nm] = new llvm::GlobalVariable(
            *module_, vtTy, /*isConstant=*/true,
            llvm::GlobalValue::LinkOnceODRLinkage,
            llvm::ConstantArray::get(vtTy, vtElems),
            std::string("pvt$") + nm);
        allVtables_.push_back(primBoxVtable_[nm]);  // §8.6 #417
    }

    // --- Value-builtins: descriptor + box vtable (#1945) ------------------
    // §8.6 / §2.5–§2.6: DateTime/TimeSpan/DateOnly/TimeOnly/Guid are scalar/struct
    // value types (i64 / i32 / {i64,i64}) that box into Object exactly like a
    // record. Each gets a descriptor and a box vtable, keyed into primBoxDesc_ /
    // primBoxVtable_ by name (the keys never collide with the primitive
    // spellings).
    //
    // fix #11112 (§2.8.3 rule 4 / §12.7): the descriptor is the ONE
    // `ptd$<nm>` of the program, LinkOnceODR like the primitives' above. The
    // sema class symbol of the built-in (builtinClassSym) is made to answer with
    // it, so a type test that resolves by declaration or by name reads the
    // same global as the box. Its module-local `td$<nm>` used to be the box's
    // tag: every module had its own, and the linker kept one of the box vtables
    // that named them, so `is Guid` was False for a value boxed in another
    // module.
    //
    // The vtable interface slot points at a shared empty (null-terminated) itmap
    // so a stray itable lookup finds nothing rather than dereferencing a null
    // itmap (§26.5 crash the primitive block warns about).
    static const char* const kValueBuiltins[] = {
        "DateTime", "TimeSpan", "DateOnly", "TimeOnly", "Guid"};
    // One shared empty itmap `[null]` for every value-builtin box vtable.
    llvm::GlobalVariable* vbEmptyItmap = nullptr;
    for (const char* nm : kValueBuiltins) {
        if (primBoxDesc_.count(nm)) continue;
        auto* descTy = llvm::ArrayType::get(ptrTy(), 2);
        auto* desc = new llvm::GlobalVariable(
            *module_, descTy, /*isConstant=*/true,
            llvm::GlobalValue::LinkOnceODRLinkage, nullptr,
            std::string("ptd$") + nm);
        desc->setInitializer(llvm::ConstantArray::get(
            descTy, {desc, llvm::ConstantPointerNull::get(ptrTy())}));
        descArray_[ctx_.builtinClassSym(nm)] = desc;
        primBoxDesc_[nm] = desc;
        if (!vbEmptyItmap) {
            auto* itmapTy = llvm::ArrayType::get(ptrTy(), 1);
            // #2301 (§8.6 / §2.8.3 rule 4): LinkOnceODR — the empty itmap
            // initializer is the single null pointer, byte-identical in every
            // compilation unit, so ODR-mergeable. This is the value-builtin
            // twin of the `pvt$<nm>` LinkOnceODR change: both modules'
            // `pvt$<DateTime>` etc. must reference the SAME itmap global so
            // the vtable initializer is byte-identical and the vtable itself
            // can be LinkOnceODR.
            vbEmptyItmap = new llvm::GlobalVariable(
                *module_, itmapTy, /*isConstant=*/true,
                llvm::GlobalValue::LinkOnceODRLinkage,
                llvm::ConstantArray::get(
                    itmapTy, {llvm::ConstantPointerNull::get(ptrTy())}),
                "itmap$box$valuebuiltin");
        }
        std::vector<llvm::Constant*> vtElems(
            kBoxVTableSlots, llvm::ConstantPointerNull::get(ptrTy()));
        vtElems[0] = desc;                                        // type descriptor
        vtElems[1] = llvm::ConstantExpr::getPointerCast(vbEmptyItmap, ptrTy());
        if (builtinDisposeFn_)
            vtElems[2] = llvm::cast<llvm::Constant>(builtinDisposeFn_);  // Dispose
        vtElems[kToStringSlot]    = valueBuiltinBoxToStringThunk(nm);
        vtElems[kEqualsSlot]      = boxDefaultEqualsThunk();
        vtElems[kGetHashCodeSlot] = boxDefaultHashCodeThunk();
        auto* vtTy = llvm::ArrayType::get(ptrTy(), kBoxVTableSlots);
        // #2301 (§8.6 / §2.8.3 rule 4): LinkOnceODR — the value-builtin
        // box vtable is the twin of the primitive one. All six slots are
        // LinkOnceODR (the descriptor is the `ptd$<nm>` above; the
        // itmap is the LinkOnceODR `itmap$box$valuebuiltin` above; Dispose is
        // the LinkOnceODR `builtinDisposeFn_`; ToString is the
        // LinkOnceODR `valueBuiltinBoxToStringThunk(nm)`; Equals / HashCode are
        // the LinkOnceODR `boxDefault{Equals,HashCode}Thunk`). The initializer
        // is byte-identical across compilations, so ODR-mergeable.
        primBoxVtable_[nm] = new llvm::GlobalVariable(
            *module_, vtTy, /*isConstant=*/true,
            llvm::GlobalValue::LinkOnceODRLinkage,
            llvm::ConstantArray::get(vtTy, vtElems),
            std::string("pvt$") + nm);
        allVtables_.push_back(primBoxVtable_[nm]);  // §8.6 #417
    }

    // --- Value-builtins: the REPLACEMENT box vtable (#7817 / #7844) --------
    //
    // fix #7817 / #7844 (§8 "The Object Class" / §8.5 / §8.6 / §8.3, stdlib
    // §2.5 / §2.6, v0.353): the boxed VALUE-BUILTIN's Object surface must speak
    // about the VALUE, not about the box — `o.ToString()` renders the value
    // (stdlib §2.5 / §2.6), `o.Equals(o2)` compares by value (§8.3), and
    // `o.GetHashCode()` hashes the value (§8.3) — instead of the box's
    // class-default answers (the type's qualified name; §8.3's reference
    // identity).
    //
    // ⚠ MINTED HERE, EAGERLY, FOR EVERY MODULE — NOT lazily in the module that
    // happens to box. `bz_obj_is_string` decides "is this Object a string?" by
    // asking whether the value's word 0 is listed in the CALLING module's
    // `bz$vtable$table`, and that table is built from THAT module's
    // `allVtables_`. A lazily-minted replacement is listed in the boxing
    // module's table only, so a box that CROSSES a module boundary was
    // answered "this is a string": `o is DateTime` answered False and
    // `o.ToString()` printed garbage bytes — a REGRESSION against the parent,
    // which answered correctly (§2.8.3 rule 4: program-wide type identity).
    // The base `pvt$<nm>` above is minted eagerly for every module for the same
    // reason; the replacement is its twin, and `valueBuiltinBoxVtableFor` repoints
    // the `primBoxVtable_` map entry — the ONE reader of which is
    // `boxVtableFor` — at it, so every box of this type gets it.
    for (const char* nm : kValueBuiltins)
        valueBuiltinBoxVtableFor(nm);
}

namespace {

// §8.5 / §8.6 (#417): RAII helper to emit a function body at SETUP time (no
// active Bezel function). Saves/restores currentFn_ + the builder's insert
// point, and positions the builder at a fresh "entry" block of `fn`. The body
// emitters (emitRecordToString, emitPrimitiveToString, …) use the member
// builder_ and currentFn_ (e.g. via entryAlloca), so a thunk must set them up.
struct ThunkScope {
    llvm::Function*& curFn;
    llvm::IRBuilder<>& b;
    llvm::Function* saved;
    llvm::BasicBlock* savedBB;
    llvm::BasicBlock::iterator savedIt;
    bool hadInsert;
    ThunkScope(llvm::Function*& cf, llvm::IRBuilder<>& bb, llvm::Function* fn,
               llvm::BasicBlock* entry)
        : curFn(cf), b(bb), saved(cf), hadInsert(b.GetInsertBlock() != nullptr) {
        if (hadInsert) { savedBB = b.GetInsertBlock(); savedIt = b.GetInsertPoint(); }
        curFn = fn;
        b.SetInsertPoint(entry);
    }
    ~ThunkScope() {
        curFn = saved;
        if (hadInsert) b.SetInsertPoint(savedBB, savedIt);
        else b.ClearInsertionPoint();
    }
};

}  // namespace


// §8.6 / §2.5 (#1945): the ToString thunk for a boxed VALUE-BUILTIN. A boxed
// DateTime/Guid/… has no user ToString and no per-type formatter here (formatting
// belongs to the value-type's own methods, out of scope for the box-descriptor
// fix), so the box-vtable slot returns the type's name — mirroring the class
// default (§8.5 "the type's qualified name"). This exists so vtable slot 3 is a
// valid function (a null slot would fault if `Object.ToString()` is dispatched on
// a boxed value-builtin). Signature is the vtable-uniform `ptr(ptr this)`.
//
// fix #3119 (spec §8.5, v0.252; stdlib §2.13 rule 1): render the QUALIFIED
// module path ("System.DateTime", "System.Guid", …) rather than the bare
// identifier. The `common::builtinClassModulePathOf` lookup is the single
// authority for the qualified rendering — see its BuiltinRegistry.cpp comment
// for which entries it covers. No generic-args rendering at this site: the
// boxed value-builtins in this revision carry no generic parameters.
llvm::Constant* Emitter::valueBuiltinBoxToStringThunk(const char* name) {
    auto* fnTy = llvm::FunctionType::get(ptrTy(), {ptrTy()}, /*isVarArg=*/false);
    // #2301 (§8.6 / §2.8.3 rule 4): LinkOnceODR — the per-name value-builtin
    // ToString thunk returns the type's qualified-name literal; the body is
    // `ret <global string literal>` regardless of which module emitted it, so
    // byte-identical across modules. ODR-merging makes the value-builtin
    // `pvt$<nm>` (slot [3] = this thunk) byte-identical across compilations,
    // which is what lets `pvt$<nm>` itself be LinkOnceODR.
    auto* thunk = llvm::Function::Create(
        fnTy, llvm::Function::LinkOnceODRLinkage,
        std::string("bz$vbtostr$") + name, module_.get());
    auto* entry = llvm::BasicBlock::Create(llvm_, "entry", thunk);
    {
        ThunkScope scope(currentFn_, builder_, thunk, entry);
        ThunkUnwindIsolation unwindIso(*this);  // fix-forward #8142
        std::string_view mod = common::builtinClassModulePathOf(name);
        std::string rendered = mod.empty()
                                   ? std::string(name)
                                   : (std::string(mod) + "." + std::string(name));
        builder_.CreateRet(
            lowerStringLiteral(std::string("\"") + rendered + "\"", false));
    }
    return thunk;
}


// fix #7817 / #7844 (§8 "The Object Class" / §8.5 / §8.6 / §8.3, stdlib §2.5 /
// §2.6, v0.353): the REPLACEMENT box vtable `pvtvb$<nm>` for a boxed built-in
// VALUE type (DateTime / TimeSpan / DateOnly / TimeOnly / Guid).
//
// THE DEFECTS (MEASURED on this fix's parent, `c4600284`):
//   #7817 — `var o: Object := ts; o.ToString()` printed "System.TimeSpan" (and
//     "System.Guid" / "System.DateTime" for the other two). The value-builtin
//     box vtable's slot 3 is `valueBuiltinBoxToStringThunk`, which returns the
//     type's QUALIFIED NAME — §8.5's "the type's qualified name" default, the
//     answer for a CLASS with no ToString. stdlib §2.5 / §2.6 give these value
//     types their OWN ToString (the ISO-8601 / canonical / "c" rendering), and
//     the UNBOXED spelling (`ts.ToString()`) already rendered the value: two
//     spellings of one value disagreed inside one program. The issue's own
//     SECOND repro — an `extension Object` body's `this.ToString()` — showed the
//     same.
//   #7844 — `var o1: Object := DateTime.FromTicks(0L); var o2: Object :=
//     DateTime.FromTicks(0L); o1.Equals(o2)` answered FALSE. The value-builtin
//     box vtable's slot 4 is `boxDefaultEqualsThunk`, the §8.3 REFERENCE-
//     IDENTITY default, while stdlib §2.5 gives DateTime (and every other
//     §2.5 / §2.6 value type) VALUE equality. The PRIMITIVE box vtable already
//     answered by value (`primBoxEqualsThunk`, #961); the value-builtin box was
//     the outlier.
//
// THE FIX. For a built-in value type ONLY, the box's vtable is REPLACED by one
// whose three Object slots read the box's PAYLOAD:
//
//   slot 3 (ToString)    → `emitValueToString(payload, &type)` — the very
//                           renderer the UNBOXED value's own ToString uses, so
//                           ONE authority answers and the two spellings cannot
//                           drift;
//   slot 4 (Equals)      → `emitValueEquality(selfPayload, otherPayload,
//                           &type)` — the same helper `=` and a record field's
//                           equality use, so the boxed answer agrees with the
//                           unboxed one (and, for DateTime, with the §2.5
//                           tick-order equality that ignores the Kind bits);
//   slot 5 (GetHashCode) → `emitValueHashCode(payload, &type)` — so §8.3's
//                           "a.Equals(b) ⇒ a.GetHashCode() = b.GetHashCode()"
//                           invariant holds for the boxed surface too.
//
// The replacement keeps the base vtable's slot 0 (the type descriptor), slot 1
// (the itmap) and slot 2 (Dispose) VERBATIM, so the box's TYPE TAG is
// unchanged: `o is Guid` (§12.7) / `case o of Guid` (§19.3) still walk the same
// descriptor chain (`emitIsA` reads vtable[0]), the box is still disposed by
// the same routine, and the box's LAYOUT is untouched (the payload still lives
// two words in — the offset every payload accessor already reads).
//
// WHY A NEW GLOBAL AND NOT A MUTATED ONE. `pvt$<nm>` is LinkOnceODR (§2.8.3
// rule 4) and its initializer is byte-identical across compilation units;
// replacing slots 3/4/5 in place would make the two units' initializers differ.
// The replacement is therefore a SEPARATE global (`pvtvb$<nm>`), also
// LinkOnceODR, whose slots 0/1/2 are the SAME descriptor / itmap / Dispose
// constants the base vtable carries (so the two initializers agree on
// everything except the three thunk addresses, which are themselves LinkOnceODR
// and merge to one address program-wide — the same derivation the primitive box
// vtable records). The base vtable stays in the runtime's vtable table: it is
// dead for boxing, but the runtime's `bz_obj_is_string` must still not mistake
// it for a string's data pointer.
//
// ⚠ WHY THIS IS MINTED EAGERLY, IN EVERY MODULE — AND NOT LAZILY, IN THE
// MODULE THAT BOXES. `bz_obj_is_string` (src/runtime/
// bezel_runtime_refcounting.cpp) answers "is this Object a string?" by asking
// whether the value's word 0 is listed in the CALLING MODULE's
// `bz$vtable$table` — a per-module `InternalLinkage` array built by
// `finalizeVtableTable` from THAT module's `allVtables_`. A vtable minted
// lazily (only where a box is actually built) is absent from every OTHER
// module's table, so a cross-module box was answered "this is a string": the
// type test `o is DateTime` answered False and `o.ToString()` printed garbage
// bytes — a REGRESSION against the parent, which answered correctly (§2.8.3
// rule 4: program-wide type identity). The base `pvt$<nm>` is already minted
// eagerly for EVERY module (see setupBoxDescriptors), so the replacement is
// minted the same way and the `primBoxVtable_` map entry — the ONE reader of
// which is `boxVtableFor` — is repointed at it.
//
// THE EQUALITY THUNK'S TYPE GUARD. The Equals thunk compares the two boxes'
// VTABLE WORDS before touching a payload (`other` may be a bare `bz_string*`,
// whose word 0 is the char-data pointer — the same one-load device
// `primBoxEqualsThunk` uses after #2980), so a box never compares its payload
// against a non-box.
llvm::GlobalVariable* Emitter::valueBuiltinBoxVtableFor(const char* name) {
    auto it = primBoxVtable_.find(name);
    if (it == primBoxVtable_.end() || !it->second) return nullptr;
    llvm::GlobalVariable* base = it->second;
    // Idempotent: the map entry already names the replacement.
    if (base->getName() == ("pvtvb$" + std::string(name))) return base;

    // The value-builtin's OWN TypeRef — the compiler-intrinsic builtin class
    // symbol, the very shape a value-builtin expression's type carries
    // (`builtinClassSym("DateTime")` etc.) — and, from it, the payload's LLVM
    // type. Both come from the ONE authority the box itself uses, so the
    // thunk's payload type cannot drift from the box's.
    sema::TypeRef vbTy;
    vbTy.kind = sema::TypeRef::Kind::Named;
    vbTy.declaration = ctx_.builtinClassSym(name);
    llvm::Type* payloadTy = lowerTypeRef(&vbTy);
    if (!payloadTy) return nullptr;

    // --- slot 3: ToString — `ptr(ptr this)` ---
    auto* tostrFn = llvm::Function::Create(
        llvm::FunctionType::get(ptrTy(), {ptrTy()}, /*isVarArg=*/false),
        llvm::Function::LinkOnceODRLinkage,
        std::string("bz$vbstr$") + name, module_.get());
    {
        auto* entry = llvm::BasicBlock::Create(llvm_, "entry", tostrFn);
        // The thunk body is emitted with NO active Bezel function: the
        // `ThunkScope` RAII helper (above) saves the caller's function +
        // insertion point and restores them afterwards (the §8.5/§8.6 thunk
        // pattern every other thunk in this file uses).
        ThunkScope scope(currentFn_, builder_, tostrFn, entry);
        ThunkUnwindIsolation unwindIso(*this);  // fix-forward #8142
        llvm::Value* pay = builder_.CreateGEP(
            ptrTy(), tostrFn->getArg(0), {builder_.getInt32(2)}, "vb.pay");
        llvm::Value* val = builder_.CreateLoad(payloadTy, pay, "vb.val");
        llvm::Value* str = emitValueToString(val, &vbTy);
        builder_.CreateRet(str);
    }
    // --- slot 4: Equals — `i1(ptr this, ptr other)` ---
    auto* eqFn = llvm::Function::Create(
        llvm::FunctionType::get(i1(), {ptrTy(), ptrTy()}, /*isVarArg=*/false),
        llvm::Function::LinkOnceODRLinkage,
        std::string("bz$vbeq$") + name, module_.get());
    {
        auto* entry = llvm::BasicBlock::Create(llvm_, "entry", eqFn);
        ThunkScope scope(currentFn_, builder_, eqFn, entry);
        ThunkUnwindIsolation unwindIso(*this);  // fix-forward #8142
        llvm::Value* self  = eqFn->getArg(0);
        llvm::Value* other = eqFn->getArg(1);
        auto* nullP = llvm::ConstantPointerNull::get(ptrTy());
        auto* notNullBB = llvm::BasicBlock::Create(llvm_, "vbeq.nonnull", eqFn);
        auto* checkBB   = llvm::BasicBlock::Create(llvm_, "vbeq.check", eqFn);
        auto* endBB     = llvm::BasicBlock::Create(llvm_, "vbeq.end", eqFn);
        builder_.CreateCondBr(
            builder_.CreateICmpEQ(other, nullP), endBB, notNullBB);
        // ONE load each: compare word 0 of `other` against word 0 of `self`
        // (the same device `primBoxEqualsThunk` uses after #2980): `other` may
        // be a bare bz_string* whose word 0 is the char-data pointer, so the
        // vtable word must never be DEREFERENCED here.
        builder_.SetInsertPoint(notNullBB);
        llvm::Value* otherVtbl = builder_.CreateLoad(ptrTy(), other, "vbeq.ovt");
        llvm::Value* selfVtbl  = builder_.CreateLoad(ptrTy(), self, "vbeq.svt");
        builder_.CreateCondBr(
            builder_.CreateICmpEQ(otherVtbl, selfVtbl), checkBB, endBB);
        builder_.SetInsertPoint(checkBB);
        llvm::Value* selfPay = builder_.CreateGEP(
            ptrTy(), self, {builder_.getInt32(2)}, "vbeq.spay");
        llvm::Value* otherPay = builder_.CreateGEP(
            ptrTy(), other, {builder_.getInt32(2)}, "vbeq.opay");
        llvm::Value* sv = builder_.CreateLoad(payloadTy, selfPay, "vbeq.sv");
        llvm::Value* ov = builder_.CreateLoad(payloadTy, otherPay, "vbeq.ov");
        llvm::Value* eq = emitValueEquality(sv, ov, &vbTy);
        llvm::BasicBlock* checkEnd = builder_.GetInsertBlock();
        builder_.CreateBr(endBB);
        builder_.SetInsertPoint(endBB);
        auto* phi = builder_.CreatePHI(i1(), 3, "vbeq.res");
        phi->addIncoming(builder_.getFalse(), entry);      // other null
        phi->addIncoming(builder_.getFalse(), notNullBB);  // other type
        phi->addIncoming(eq, checkEnd);                    // value equality
        builder_.CreateRet(phi);
    }
    // --- slot 5: GetHashCode — `i32(ptr this)` ---
    auto* hashFn = llvm::Function::Create(
        llvm::FunctionType::get(i32(), {ptrTy()}, /*isVarArg=*/false),
        llvm::Function::LinkOnceODRLinkage,
        std::string("bz$vbhash$") + name, module_.get());
    {
        auto* entry = llvm::BasicBlock::Create(llvm_, "entry", hashFn);
        ThunkScope scope(currentFn_, builder_, hashFn, entry);
        ThunkUnwindIsolation unwindIso(*this);  // fix-forward #8142
        llvm::Value* pay = builder_.CreateGEP(
            ptrTy(), hashFn->getArg(0), {builder_.getInt32(2)}, "vbh.pay");
        llvm::Value* val = builder_.CreateLoad(payloadTy, pay, "vbh.val");
        llvm::Value* h = emitValueHashCode(val, &vbTy);
        if (h->getType() != i32())
            h = builder_.CreateZExtOrTrunc(h, i32());
        builder_.CreateRet(h);
    }
    // --- the replacement vtable ---
    auto* vtTy = llvm::cast<llvm::ArrayType>(base->getValueType());
    std::vector<llvm::Constant*> elems(
        vtTy->getNumElements(), llvm::ConstantPointerNull::get(ptrTy()));
    if (auto* baseArr = llvm::dyn_cast<llvm::ConstantArray>(
            base->getInitializer())) {
        for (unsigned i = 0;
             i < elems.size() && i < baseArr->getType()->getNumElements(); ++i)
            if (llvm::Constant* c = baseArr->getAggregateElement(i))
                elems[i] = c;
    }
    // fix #7875 (§14.2 conformance / §8.6 "Boxing" / §12.7, v0.357; stdlib
    // §2.5 `DateTime: IComparable<DateTime>, IEquatable<DateTime>` and the
    // TimeSpan / DateOnly / TimeOnly twins): a boxed value-builtin viewed
    // through `IComparable<T>` / `IEquatable<T>` must DISPATCH. The base
    // vtable's itmap is the shared EMPTY `itmap$box$valuebuiltin`, so the
    // interface call's `bz_itable_lookup` found nothing and the call jumped
    // through a null itable slot (SEGV). Build the itmap the way
    // `buildPrimBoxItmap` does for primitives: one-slot itables holding
    // thunks `int(ptr this, T other)` / `i1(ptr this, T other)` that load the
    // scalar payload and run the type's own CompareTo / Equals order.
    // Guid is excluded: a `{i64,i64}` struct needing a structural compare
    // (tracked by #8288; sema does not admit the conversion today).
    llvm::Constant* vbItmap = nullptr;
    {
        std::string_view nmv(name);
        const bool temporal = nmv == "DateTime" || nmv == "TimeSpan" ||
                              nmv == "DateOnly" || nmv == "TimeOnly";
        auto* cmpSym = ctx_.builtinInterfaceSym("IComparable");
        auto* eqSym  = ctx_.builtinInterfaceSym("IEquatable");
        auto cmpDescIt = cmpSym ? descArray_.find(cmpSym) : descArray_.end();
        auto eqDescIt  = eqSym ? descArray_.find(eqSym) : descArray_.end();
        // Like buildPrimBoxItmap, only the builtin interfaces whose
        // descriptor this module declared (i.e. that it uses) get a pair.
        const bool haveCmp = cmpDescIt != descArray_.end();
        const bool haveEq  = eqDescIt != descArray_.end();
        // fix #8288 (stdlib §2.6 `Guid: IComparable<Guid>, IEquatable<Guid>`,
        // v0.357): Guid's payload is the `{i64,i64}` struct; its order is the
        // runtime's `bz_guid_compare` (a memcmp over the 16 canonical bytes).
        const bool isGuidVb = nmv == "Guid" && payloadTy == runtimeTypes_.guidStructType();
        if (((temporal && payloadTy->isIntegerTy()) || isGuidVb) &&
            (haveCmp || haveEq)) {
            auto* cmpFn = llvm::Function::Create(
                llvm::FunctionType::get(i32(), {ptrTy(), payloadTy}, false),
                llvm::Function::LinkOnceODRLinkage,
                std::string("bz$vbcmpT$") + name, module_.get());
            {
                auto* entry = llvm::BasicBlock::Create(llvm_, "entry", cmpFn);
                ThunkScope scope(currentFn_, builder_, cmpFn, entry);
                ThunkUnwindIsolation unwindIso(*this);
                llvm::Value* pay = builder_.CreateGEP(
                    ptrTy(), cmpFn->getArg(0), {builder_.getInt32(2)},
                    "vbc.pay");
                llvm::Value* a = builder_.CreateLoad(payloadTy, pay, "vbc.a");
                llvm::Value* b = cmpFn->getArg(1);
                if (isGuidVb) {
                    // stdlib §2.6: lexicographic over the 16 canonical bytes;
                    // `bz_guid_compare` takes the ADDRESS of each value.
                    auto* sa = entryAlloca(payloadTy);
                    auto* sb = entryAlloca(payloadTy);
                    builder_.CreateStore(a, sa);
                    builder_.CreateStore(b, sb);
                    auto* gcmp = runtime_.declare("bz_guid_compare", i32(),
                                                  {ptrTy(), ptrTy()});
                    builder_.CreateRet(
                        builder_.CreateCall(gcmp, {sa, sb}, "vbc.gcmp"));
                } else {
                // per stdlib §2.5: DateTime's CompareTo is tick order (Kind
                // not normalized); the others order their signed scalar.
                if (nmv == "DateTime") {
                    a = dtTicksOf(a);
                    b = dtTicksOf(b);
                }
                llvm::Value* gt = builder_.CreateZExt(
                    builder_.CreateICmpSGT(a, b), i32(), "vbc.gt");
                llvm::Value* lt = builder_.CreateZExt(
                    builder_.CreateICmpSLT(a, b), i32(), "vbc.lt");
                builder_.CreateRet(builder_.CreateSub(gt, lt, "vbc.res"));
                }
            }
            auto* eqTFn = llvm::Function::Create(
                llvm::FunctionType::get(i1(), {ptrTy(), payloadTy}, false),
                llvm::Function::LinkOnceODRLinkage,
                std::string("bz$vbeqT$") + name, module_.get());
            {
                auto* entry = llvm::BasicBlock::Create(llvm_, "entry", eqTFn);
                ThunkScope scope(currentFn_, builder_, eqTFn, entry);
                ThunkUnwindIsolation unwindIso(*this);
                llvm::Value* pay = builder_.CreateGEP(
                    ptrTy(), eqTFn->getArg(0), {builder_.getInt32(2)},
                    "vbe.pay");
                llvm::Value* a = builder_.CreateLoad(payloadTy, pay, "vbe.a");
                builder_.CreateRet(
                    emitValueEquality(a, eqTFn->getArg(1), &vbTy));
            }
            auto mkItab = [&](llvm::Function* fn, const char* iname) {
                auto* arrTy = llvm::ArrayType::get(ptrTy(), 1);
                return new llvm::GlobalVariable(
                    *module_, arrTy, /*isConstant=*/true,
                    llvm::GlobalValue::LinkOnceODRLinkage,
                    llvm::ConstantArray::get(
                        arrTy, {llvm::cast<llvm::Constant>(fn)}),
                    std::string("itab$vb$") + name + "$" + iname);
            };
            std::vector<llvm::Constant*> pairs;
            if (haveCmp) {
                pairs.push_back(llvm::cast<llvm::Constant>(cmpDescIt->second));
                pairs.push_back(llvm::ConstantExpr::getPointerCast(
                    mkItab(cmpFn, "IComparable"), ptrTy()));
            }
            if (haveEq) {
                pairs.push_back(llvm::cast<llvm::Constant>(eqDescIt->second));
                pairs.push_back(llvm::ConstantExpr::getPointerCast(
                    mkItab(eqTFn, "IEquatable"), ptrTy()));
            }
            pairs.push_back(llvm::ConstantPointerNull::get(ptrTy()));
            auto* itmapArrTy = llvm::ArrayType::get(ptrTy(), pairs.size());
            vbItmap = llvm::ConstantExpr::getPointerCast(
                new llvm::GlobalVariable(
                    *module_, itmapArrTy, /*isConstant=*/true,
                    llvm::GlobalValue::LinkOnceODRLinkage,
                    llvm::ConstantArray::get(itmapArrTy, pairs),
                    std::string("itmap$vb$") + name +
                        (haveCmp ? "$C" : "") + (haveEq ? "$E" : "")),
                ptrTy());
        }
    }
    if (vbItmap) elems[1] = vbItmap;
    elems[kToStringSlot]    = tostrFn;
    elems[kEqualsSlot]      = eqFn;
    elems[kGetHashCodeSlot] = hashFn;
    auto* vt = new llvm::GlobalVariable(
        *module_, vtTy, /*isConstant=*/true,
        llvm::GlobalValue::LinkOnceODRLinkage,
        llvm::ConstantArray::get(vtTy, elems),
        "pvtvb$" + std::string(name));
    // ⚠ THE BASE VTABLE STAYS IN `allVtables_`. It is dead for boxing (the map
    // entry below now names the replacement) but it is still a vtable the
    // runtime's `bz_obj_is_string` must NOT mistake for a string's data
    // pointer, so it stays listed. The replacement is listed too — THAT is what
    // lets a module that CONSUMES a box recognise it (§2.8.3 rule 4).
    allVtables_.push_back(vt);   // §8.6 #417 — bz_obj_is_string
    primBoxVtable_[name] = vt;   // the ONE box vtable for this type
    return vt;
}


// fix #2947 (§8.5 "ToString" / §12 "Inheritance and Dispatch" / §14.1 "Generic
// declarations" / §2.8.3 rule 4, v0.240): resolve the user `ToString(): string`
// the fixed vtable slot 3 thunk forwards to — the class-chain walk that used to
// be inline in `classToStringThunk`.
//
// It is FACTORED OUT, not duplicated, because `specializedVtableFor` must ask
// the slot the question the slot's own content answers. A second, re-derived
// walk is this family's recurring failure shape (a correct predicate fed by a
// population that is not the one in the slot, #2908/#2928); one walk, two
// callers, cannot drift.
sema::MethodSymbol* Emitter::classSlotToStringImpl(
        const sema::TypeSymbol* ts) const {
    for (const sema::TypeSymbol* cur = ts; cur;) {
        for (sema::Symbol* sym : cur->members) {
            auto* ms = dynamic_cast<sema::MethodSymbol*>(sym);
            if (ms && !symbol_queries::isStaticMethod(ms) && ms->name == "ToString" &&
                ms->params.empty())
                return ms;
        }
        const sema::TypeSymbol* nxt = nullptr;
        for (const sema::TypeSymbol* b : cur->baseTypes)
            if (b && b->kind == ast::TypeDeclKind::Class) { nxt = b; break; }
        cur = nxt;
    }
    return nullptr;
}


// fix #2947: emit slot 3's body into `thunk`, forwarding to `target` when one
// was resolved. `target` is a PARAMETER rather than a `methodFns_` lookup so the
// per-instantiation caller can hand in `buildSpecializedMethodFn`'s re-lowered
// body — the thunk is a trivial forwarder, and what had to change was what it
// forwards TO. §8.5: the compiler-generated default "For classes: the type's
// qualified name".
void Emitter::emitClassToStringThunkBody(const sema::TypeSymbol* ts,
                                         llvm::Function* thunk,
                                         llvm::Function* target) {
    auto* entry = llvm::BasicBlock::Create(llvm_, "entry", thunk);
    ThunkScope scope(currentFn_, builder_, thunk, entry);
    ThunkUnwindIsolation unwindIso(*this);  // fix-forward #8142
    llvm::Value* result = nullptr;
    if (target)
        // Call the real user ToString non-virtually (the thunk IS the
        // dispatch target; calling it directly avoids re-entry).
        result = builder_.CreateCall(target->getFunctionType(), target,
                                     {thunk->getArg(0)});
    if (!result && hasBuiltinExceptionBase(ts)) {
        // fix #3302 (§31.4, v0.357): a class deriving from a built-in
        // exception INHERITS `Exception`'s `ToString()` — §31.4: "`Exception`
        // overrides §8.1's virtual `Object.ToString`, replacing §8.5's
        // compiler-generated class default for `Exception` and for every type
        // deriving from it". So the inherited slot-3 thunk is the §31.4
        // RENDERING, not the §8.5 class default: the receiver's qualified type
        // name (this class's own — the rendering's name is the RECEIVER's),
        // its `Message` when non-empty, and every `CauseChain` entry.
        //
        // The user's own `ToString` override (the `target` above) still wins —
        // §31.4: "a derived class may override further, as any class may".
        //
        // The rendering is built by the runtime helper (bz_exc_tostring), which
        // reads the §31.4 header (Message@8, CauseChain@24) and the type's
        // qualified name out of the object's own type descriptor — the same
        // name `spec85QualifiedTypeName` renders here (§8.5's class default).
        auto* renderFn = runtime_.declare("bz_exc_tostring", ptrTy(), {ptrTy()});
        result = builder_.CreateCall(renderFn, {thunk->getArg(0)});
    }
    if (!result)
        // fix #2934 (§8.5, v0.252): the class default is the MODULE-PATH-
        // QUALIFIED name (stdlib §2.13's `Type.FullName` rendering), not the
        // bare identifier. This thunk is vtable slot 3, i.e. the answer every
        // dynamic consumer sees — `Object.ToString()`, an interface receiver,
        // a boxed receiver, and `$"{o}"` on an `Object`-typed hole.
        result = lowerStringLiteral(
            std::string("\"") + spec85QualifiedTypeName(ts) + "\"", false);
    builder_.CreateRet(result);
}


// §8.5 / §8.6 (#417): the uniform ToString thunk for a CLASS. Returns the user
// `ToString()` override if one exists anywhere on the class chain (§8.5 "via
// virtual dispatch"); otherwise a default that returns the class's name (§8.5
// "For classes: the type's qualified name"). The thunk's signature is the
// vtable-uniform `ptr(ptr this)`.
llvm::Constant* Emitter::classToStringThunk(const sema::TypeSymbol* ts) {
    auto it = classToStringFns_.find(ts);
    if (it != classToStringFns_.end()) return it->second;

    // The most-derived override wins; vtableSlot_ already routes virtual
    // overrides, but the thunk is what slot 3 points at for THIS exact class's
    // vtable, so resolve the override visible from `ts`.
    sema::MethodSymbol* userToStr = classSlotToStringImpl(ts);

    auto* fnTy = llvm::FunctionType::get(ptrTy(), {ptrTy()}, /*isVarArg=*/false);
    // fix #3543 (§2.8.3 rule 3, v0.286): mint-qualify the thunk name with
    // `mangledTypeName(ts)` (was `std::string(ts->name)`) so two enclosing
    // types with the same simple name (`Outer1.Ord` and `Outer2.Ord`) do
    // not emit the SAME `bz$tostr$Ord`. InternalLinkage so this is
    // #3536-style benign-by-accident, but a misleading stack frame in a
    // crash makes the bug harder to diagnose — see the bz$iter$ precedent.
    auto* thunk = llvm::Function::Create(
        fnTy, llvm::Function::InternalLinkage,
        "bz$tostr$" + type_identity::mangledTypeName(ts), module_.get());
    classToStringFns_[ts] = thunk;
    llvm::Function* target = nullptr;
    if (userToStr)
        if (auto fit = methodFns_.find(userToStr); fit != methodFns_.end())
            target = fit->second;
    emitClassToStringThunkBody(ts, thunk, target);
    return thunk;
}


// fix #2947: resolve the user `Equals` the fixed vtable slot 4 thunk forwards
// to — the class-chain walk that used to be inline in `classEqualsThunk`, and
// deliberately NOT `classEqualsOverride` (LlvmBackend_Calls.cpp), which answers
// a neighbouring but different question for collection element comparison and
// scans the chain with different continuation semantics. `specializedVtableFor`
// must ask about the accessor that IS in the slot, so it calls this one.
sema::MethodSymbol* Emitter::classSlotEqualsImpl(
        const sema::TypeSymbol* ts) const {
    for (const sema::TypeSymbol* cur = ts; cur;) {
        for (sema::Symbol* sym : cur->members) {
            auto* ms = dynamic_cast<sema::MethodSymbol*>(sym);
            if (!(ms && !ms->isOperator && !symbol_queries::isStaticMethod(ms) &&
                  ms->name == "Equals" && ms->params.size() == 1))
                continue;
            // #1115/#1151: only an `Equals` whose parameter is a REFERENCE —
            // its compiled param[1] lowers to a pointer (e.g. `Equals(Object?)`)
            // — is the §8.4 Object.Equals override bound into the uniform
            // `i1(ptr, ptr)` slot-4 thunk. A VALUE-typed `Equals(other: int)`
            // (the IEquatable<int> contract impl) has an i32 param[1]; binding
            // it here would pass the thunk's ptr argument to an i32 parameter →
            // malformed IR ("Call parameter type does not match"). Such an
            // Equals fills only its IEquatable itable slot; the class keeps the
            // §8.3 reference-identity default for the Object.Equals thunk. (Only
            // skip when we can prove the param is non-pointer; an uncompiled
            // method conservatively keeps the prior accept behavior.)
            auto fit = methodFns_.find(ms);
            if (fit != methodFns_.end() &&
                fit->second->getFunctionType()->getNumParams() >= 2 &&
                !fit->second->getFunctionType()->getParamType(1)->isPointerTy())
                continue;
            return ms;
        }
        const sema::TypeSymbol* nxt = nullptr;
        for (const sema::TypeSymbol* b : cur->baseTypes)
            if (b && b->kind == ast::TypeDeclKind::Class) { nxt = b; break; }
        cur = nxt;
    }
    return nullptr;
}


// fix #10818 (§8.3, v0.363): the descriptor the slot-4 thunk's argument must
// be an instance of — the class that DECLARED the own-typed `Equals` — or
// nullptr when no test applies.
//
// §8.3: "Through the slot an argument that is not a `C`, `null` included,
// compares unequal without the body running, so a `C?`- or `Object?`-typed
// argument reaches the member the same way". The slot's own-typed spelling
// takes the DECLARING class's own type, so the argument must be an instance
// of that class before the body runs; the class's `override Equals(other:
// Object?)` spelling takes the slot's universal parameter and answers every
// argument itself, so no test applies to it.
//
// The descriptor is the class's RUNTIME IDENTITY (§2.8.3 rule 4):
//   * a NON-generic declaring class — the shared `descArray_` entry, which is
//     the entry its own instances' descriptor chains carry;
//   * a GENERIC declaring class — the PER-MONOMORPHIZATION descriptor
//     (#1843), which the shared entry does NOT name: a generic class's
//     instances carry `td$<C>$<args>`, and the shared `td$<C>` is in no
//     instantiation's chain. It resolves where the instantiation is known:
//     the specialized vtable's thunk, minted under the active substitution
//     (the declaring class IS the receiver's own class), or the receiver's
//     own chain (a generic declaring class ABOVE it — fix-forward #10818).
llvm::GlobalVariable* Emitter::classEqualsArgumentDescriptor(
        sema::MethodSymbol* userEq, const sema::TypeSymbol* recvClass) {
    if (!userEq || !userEq->parent || userEq->params.size() != 1) return nullptr;
    const sema::TypeSymbol* declCls = userEq->parent;
    // The OWN-TYPED spelling: the one parameter is the declaring class's own
    // type (§8.3: "an `Equals` whose one parameter is the declaring class's
    // own type, `C` or `C?`"). The `Object?` spelling's parameter declares
    // the built-in `Object`, not the class, so it is not this member's own
    // type and no test applies to it.
    auto* ps = dynamic_cast<const sema::ParameterSymbol*>(userEq->params[0]);
    if (!ps) return nullptr;
    const sema::TypeRef* paramTy =
        ps->declType ? ctx_.resolvedType(*ps->declType) : ps->resolvedDeclType;
    if (!paramTy || paramTy->kind != sema::TypeRef::Kind::Named ||
        paramTy->declaration != declCls)
        return nullptr;
    if (declCls->genericParams.empty()) {
        auto dit = descArray_.find(declCls);
        return dit != descArray_.end() ? dit->second : nullptr;
    }
    // A GENERIC declaring class.
    if (declCls == recvClass) {
        // The declaring class IS the receiver's class: its own arguments. They
        // resolve only under the ACTIVE substitution — the one the specialized
        // vtable's thunk is minted under (the instantiation's own arguments).
        // Without it (the shared template thunk) no descriptor is named and no
        // test is made: naming the SHARED descriptor would answer "not an
        // instance" for every argument, which is the wrong answer in the
        // "unequal" direction.
        if (genericSubstSemaTy_.empty()) return nullptr;
        sema::TypeRef rt;
        rt.kind = sema::TypeRef::Kind::Named;
        rt.declaration = const_cast<sema::TypeSymbol*>(declCls);
        for (const sema::Symbol* gp : declCls->genericParams) {
            auto it = genericSubstSemaTy_.find(gp->name);
            if (it == genericSubstSemaTy_.end()) return nullptr;
            rt.genericArgs.push_back(const_cast<sema::TypeRef*>(it->second));
        }
        return perInstDescriptorForTarget(&rt);
    }
    // A GENERIC declaring class ABOVE the receiver's class: the concrete
    // instantiation of it that the receiver's own chain carries (#1939's walk,
    // which substitutes the receiver's arguments through the base chain).
    //
    // fix-forward #10818 (§8.3, v0.363): the walk needs NO active
    // substitution of its own — it reads the CONCRETE instantiation the
    // receiver's chain already carries (`class Derived: Base<int>` reaches
    // `Base<int>`), and #1939 leg 3 appends that very instantiation's
    // per-monomorphization descriptor to the receiver's descriptor chain (the
    // chain builder calls `instanceDescriptorFor` with the same arguments, so
    // the global named here IS the one the chain carries). The guard that
    // stood here (`if (genericSubstSemaTy_.empty()) return nullptr;`) fired
    // for EVERY receiver that is not itself a monomorphization — a
    // non-generic class deriving from a generic instantiation above all — and
    // so the slot's §8.3 test was never made for them: a foreign argument
    // still reached the own-typed body. The guard now sits in the branch that
    // genuinely needs the substitution (the declaring class IS the receiver's
    // own class, whose arguments are the ACTIVE ones).
    for (const auto& [bsym, bargs] :
            types_->concreteGenericBases(recvClass, &genericSubstSemaTy_))
        if (bsym == declCls)
            return instanceDescriptorFor(declCls, bargs);
    return nullptr;
}


// fix #2947: emit slot 4's body into `thunk`, forwarding to `target` when one
// was resolved (see the ToString twin for why `target` is a parameter). With no
// target, §8.3's compiler-generated default for a Class — the table there reads
// "Reference equality" — which this emits as a pointer comparison.
void Emitter::emitClassEqualsThunkBody(llvm::Function* thunk,
                                       llvm::Function* target,
                                       sema::MethodSymbol* userEq,
                                       const sema::TypeSymbol* recvClass) {
    auto* entry = llvm::BasicBlock::Create(llvm_, "entry", thunk);
    ThunkScope scope(currentFn_, builder_, thunk, entry);
    ThunkUnwindIsolation unwindIso(*this);  // fix-forward #8142
    llvm::Value* result = nullptr;
    // fix #10818 (§8.3, v0.363): the slot's argument must be an instance of
    // the class that DECLARED the own-typed `Equals` before the body runs.
    // The thunk forwards the slot's argument RAW otherwise, so a foreign
    // argument reached the body — which then read a field of an unrelated
    // object (or dereferenced `null`) — and the answer was the body's.
    //
    // The test is made HERE, at the slot's boundary, because the slot is the
    // one place every route through it passes: an `Object`-typed receiver
    // (§9.6's `lowerObjectEquals` → `vtable[kEqualsSlot]`), an interface
    // receiver, and the `Object`-typed argument of #10619's call-site arm.
    llvm::GlobalVariable* argDesc =
        target ? classEqualsArgumentDescriptor(userEq, recvClass) : nullptr;
    if (target && argDesc &&
        target->getFunctionType()->getReturnType()->isIntegerTy()) {
        llvm::Value* other = thunk->getArg(1);
        // §12.7's runtime type test, guarded for a STRING operand
        // (`bz_obj_is_string`), which carries no descriptor chain.
        llvm::Value* isOwn = emitStringGuardedIsA(other, argDesc, nullptr);
        auto* yesBB = llvm::BasicBlock::Create(llvm_, "eqslot.yes", thunk);
        auto* noBB = llvm::BasicBlock::Create(llvm_, "eqslot.no", thunk);
        auto* joinBB = llvm::BasicBlock::Create(llvm_, "eqslot.join", thunk);
        builder_.CreateCondBr(isOwn, yesBB, noBB);
        builder_.SetInsertPoint(yesBB);
        // Call the real user Equals non-virtually (the thunk IS the
        // dispatch target; calling it directly avoids re-entry).
        llvm::Value* r = builder_.CreateCall(
            target->getFunctionType(), target,
            {thunk->getArg(0), other});
        // Coerce to i1 (a bool result may be a wider integer).
        if (r->getType()->isIntegerTy() && !r->getType()->isIntegerTy(1))
            r = builder_.CreateICmpNE(
                r, llvm::ConstantInt::get(r->getType(), 0));
        llvm::BasicBlock* yesEnd = builder_.GetInsertBlock();
        builder_.CreateBr(joinBB);
        builder_.SetInsertPoint(noBB);
        builder_.CreateBr(joinBB);
        builder_.SetInsertPoint(joinBB);
        auto* phi = builder_.CreatePHI(i1(), 2, "eqslot.res");
        phi->addIncoming(r->getType()->isIntegerTy(1) ? r : builder_.getFalse(),
                         yesEnd);
        phi->addIncoming(builder_.getFalse(), noBB);
        result = phi;
    } else if (target) {
        // Call the real user Equals non-virtually (the thunk IS the
        // dispatch target; calling it directly avoids re-entry).
        llvm::Value* r = builder_.CreateCall(
            target->getFunctionType(), target,
            {thunk->getArg(0), thunk->getArg(1)});
        // Coerce to i1 (a bool result may be a wider integer).
        if (r->getType()->isIntegerTy() && !r->getType()->isIntegerTy(1))
            r = builder_.CreateICmpNE(
                r, llvm::ConstantInt::get(r->getType(), 0));
        if (r->getType()->isIntegerTy(1)) result = r;
    }
    if (!result)
        // §8.3 default: reference identity.
        result = builder_.CreateICmpEQ(thunk->getArg(0), thunk->getArg(1));
    builder_.CreateRet(result);
}


// §9.6 (#946/#947/#948): the uniform Equals thunk for a CLASS. Returns the user
// `Equals(other: Object?)` override if one exists anywhere on the class chain
// (§8.4 "via virtual dispatch"); otherwise the §8.3 reference-identity default
// (`this == other`). The thunk's signature is the vtable-uniform
// `i1(ptr this, ptr other)`, so an Object-typed receiver reaches the override.
llvm::Constant* Emitter::classEqualsThunk(const sema::TypeSymbol* ts) {
    auto it = classEqualsFns_.find(ts);
    if (it != classEqualsFns_.end()) return it->second;

    sema::MethodSymbol* userEq = classSlotEqualsImpl(ts);

    auto* fnTy = llvm::FunctionType::get(i1(), {ptrTy(), ptrTy()},
                                         /*isVarArg=*/false);
    // fix #3543: see the bz$tostr$ twin comment above for the rationale.
    auto* thunk = llvm::Function::Create(
        fnTy, llvm::Function::InternalLinkage,
        "bz$eq$" + type_identity::mangledTypeName(ts), module_.get());
    classEqualsFns_[ts] = thunk;
    llvm::Function* target = nullptr;
    if (userEq)
        if (auto fit = methodFns_.find(userEq); fit != methodFns_.end())
            target = fit->second;
    // fix #10818 (§8.3, v0.363): the member the thunk forwards to, so the
    // thunk can make §8.3's "an argument that is not a `C` ... compares
    // unequal without the body running" test itself.
    emitClassEqualsThunkBody(thunk, target, userEq, ts);
    return thunk;
}


// fix #2947: resolve the user `GetHashCode` the fixed vtable slot 5 thunk
// forwards to — the class-chain walk that used to be inline in
// `classHashCodeThunk` (see the ToString twin for why it is factored out).
sema::MethodSymbol* Emitter::classSlotHashCodeImpl(
        const sema::TypeSymbol* ts) const {
    for (const sema::TypeSymbol* cur = ts; cur;) {
        for (sema::Symbol* sym : cur->members) {
            auto* ms = dynamic_cast<sema::MethodSymbol*>(sym);
            if (ms && !ms->isOperator && !symbol_queries::isStaticMethod(ms) &&
                ms->name == "GetHashCode" && ms->params.empty())
                return ms;
        }
        const sema::TypeSymbol* nxt = nullptr;
        for (const sema::TypeSymbol* b : cur->baseTypes)
            if (b && b->kind == ast::TypeDeclKind::Class) { nxt = b; break; }
        cur = nxt;
    }
    return nullptr;
}


// fix #2947: emit slot 5's body into `thunk`, forwarding to `target` when one
// was resolved (see the ToString twin for why `target` is a parameter).
void Emitter::emitClassHashCodeThunkBody(llvm::Function* thunk,
                                         llvm::Function* target) {
    auto* entry = llvm::BasicBlock::Create(llvm_, "entry", thunk);
    ThunkScope scope(currentFn_, builder_, thunk, entry);
    ThunkUnwindIsolation unwindIso(*this);  // fix-forward #8142
    llvm::Value* result = nullptr;
    if (target) {
        llvm::Value* r = builder_.CreateCall(target->getFunctionType(), target,
                                             {thunk->getArg(0)});
        if (r->getType()->isIntegerTy())
            result = builder_.CreateZExtOrTrunc(r, i32());
    }
    if (!result)
        // §8.3 (v0.204, #2055): identity hash assigned on first request
        // from a per-domain deterministic sequence — never derived from
        // the object's storage address.
        result = builder_.CreateCall(
            runtime_.declare("bz_obj_identity_hash", i32(), {ptrTy()}),
            {thunk->getArg(0)});
    builder_.CreateRet(result);
}


// §9.6 (#946/#947/#948): the uniform GetHashCode thunk for a CLASS. Returns the
// user `GetHashCode(): int` override if one exists on the class chain; otherwise
// the §8.3 identity-hash default (the receiver pointer bits truncated to i32).
// Signature: the vtable-uniform `i32(ptr this)`.
llvm::Constant* Emitter::classHashCodeThunk(const sema::TypeSymbol* ts) {
    auto it = classHashCodeFns_.find(ts);
    if (it != classHashCodeFns_.end()) return it->second;

    sema::MethodSymbol* userHash = classSlotHashCodeImpl(ts);

    auto* fnTy = llvm::FunctionType::get(i32(), {ptrTy()}, /*isVarArg=*/false);
    // fix #3543: see the bz$tostr$ twin comment above for the rationale.
    auto* thunk = llvm::Function::Create(
        fnTy, llvm::Function::InternalLinkage,
        "bz$hash$" + type_identity::mangledTypeName(ts), module_.get());
    classHashCodeFns_[ts] = thunk;
    llvm::Function* target = nullptr;
    if (userHash)
        if (auto fit = methodFns_.find(userHash); fit != methodFns_.end())
            target = fit->second;
    emitClassHashCodeThunkBody(thunk, target);
    return thunk;
}


// §9.6 (#946/#947/#948): the shared default Equals thunk `i1(ptr this, ptr other)`
// installed in BOX vtables. A boxed value reached through an Object receiver uses
// reference identity (the §8.3 default) — keeping the uniform slot read in bounds
// and never crashing. Proper structural/value equality for a boxed value type
// through Object is a separate follow-up (see the filed issue).
llvm::Constant* Emitter::boxDefaultEqualsThunk() {
    if (boxDefaultEqualsFn_) return boxDefaultEqualsFn_;
    auto* fnTy = llvm::FunctionType::get(i1(), {ptrTy(), ptrTy()},
                                         /*isVarArg=*/false);
    // #2301 (§8.6 / §2.8.3 rule 4): LinkOnceODR — the default identity-equals
    // thunk is a one-instruction body, byte-identical in every module, so
    // ODR-mergeable. See the matching comment on `builtinDisposeFn_` and on
    // the `pvt$<nm>` construction for the discriminator / cross-module `is`
    // rationale.
    auto* thunk = llvm::Function::Create(
        fnTy, llvm::Function::LinkOnceODRLinkage, "bz$box$eq", module_.get());
    boxDefaultEqualsFn_ = thunk;
    auto* entry = llvm::BasicBlock::Create(llvm_, "entry", thunk);
    {
        ThunkScope scope(currentFn_, builder_, thunk, entry);
        ThunkUnwindIsolation unwindIso(*this);  // fix-forward #8142
        builder_.CreateRet(
            builder_.CreateICmpEQ(thunk->getArg(0), thunk->getArg(1)));
    }
    return thunk;
}


// §9.6 (#946/#947/#948): the shared default GetHashCode thunk `i32(ptr this)`
// installed in BOX vtables — identity hash. Per §8.3 (v0.204, #2055) the value
// is assigned on first request from the per-domain deterministic sequence via
// bz_obj_identity_hash, never derived from the box pointer bits.
llvm::Constant* Emitter::boxDefaultHashCodeThunk() {
    if (boxDefaultHashCodeFn_) return boxDefaultHashCodeFn_;
    auto* fnTy = llvm::FunctionType::get(i32(), {ptrTy()}, /*isVarArg=*/false);
    // #2301 (§8.6 / §2.8.3 rule 4): LinkOnceODR — the default identity-hash
    // thunk is a one-call body (`bz_obj_identity_hash`, ExternalLinkage),
    // byte-identical in every module, so ODR-mergeable. See the matching
    // comment on `builtinDisposeFn_` and on the `pvt$<nm>` construction for
    // the discriminator / cross-module `is` rationale.
    auto* thunk = llvm::Function::Create(
        fnTy, llvm::Function::LinkOnceODRLinkage, "bz$box$hash", module_.get());
    boxDefaultHashCodeFn_ = thunk;
    auto* entry = llvm::BasicBlock::Create(llvm_, "entry", thunk);
    {
        ThunkScope scope(currentFn_, builder_, thunk, entry);
        ThunkUnwindIsolation unwindIso(*this);  // fix-forward #8142
        builder_.CreateRet(builder_.CreateCall(
            runtime_.declare("bz_obj_identity_hash", i32(), {ptrTy()}),
            {thunk->getArg(0)}));
    }
    return thunk;
}


// §9.1 / §9.6 (#961): per-type structural Equals thunk `i1(ptr this, ptr other)`
// for a boxed RECORD or boxed ENUM. `this` is the box pointer (the receiver);
// `other` is the Object? argument. The thunk:
//   1. Returns false if `other` is null.
//   2. Compares `other`'s word 0 (its vtable pointer) against `self`'s word 0
//      — ONE load each, no second dereference (fix #2980, the bz$uniteq
//      defect class). A mismatch returns false (different type or a non-box
//      object in the other slot). For a generic record each instantiation
//      mints its own vtable (specializedBoxVtableFor), so #1939 leg 2's
//      invariant — same-instantiation boxes match, siblings do not — holds
//      under vtable identity exactly as it did under descriptor identity.
//   3. Loads both payloads (two words past the box header, BZ_BOX layout) and
//      runs emitStructEquality (record) or an integer ICmpEQ (enum), mirroring
//      the statically-typed §8.3 value-equality path.
//
// `fnName` lets the per-instantiation variant (#2176, boxRecordEqualsThunkFor)
// emit under a distinct name without touching the per-declaration cache. The
// RECORD branch depends on the ACTIVE genericSubst_ (recordStruct resolves the
// substituted concrete struct and recordMemberTypeResolved resolves each
// field's concrete type); for the per-declaration shared thunk no subst is
// active, so for a generic record it yields the TEMPLATE (erased) layout — the
// per-instantiation variant installs the subst before calling this core.
llvm::Function* Emitter::boxRecordEqualsThunkCore(const sema::TypeSymbol* ts,
                                                  const std::string& fnName) {
    if (ts->kind == ast::TypeDeclKind::Record) {
        llvm::StructType* st = recordStruct(ts);
        return boxEqualsThunkOver(
            fnName, st, [&](llvm::Value* a, llvm::Value* b) {
                return emitStructEquality(a, b, st, ts);
            });
    }
    // fix #3900 (§35.7/§35.8, v0.294): structural tag+active-payload
    // equality for a boxed choice. The caller (setupBoxDescriptors)
    // only routes an auto-hashable choice's Equals slot to THIS
    // thunk — a non-auto-hashable choice's slot is
    // `boxDefaultEqualsThunk()` instead (see that call site's
    // comment) — so `emitChoiceEquality` is always applied to a
    // choice for which §35.7 actually defines `=`.
    if (ts->kind == ast::TypeDeclKind::Choice)
        return boxEqualsThunkOver(
            fnName, choiceStruct(ts), [&](llvm::Value* a, llvm::Value* b) {
                return emitChoiceEquality(a, b, ts);
            });
    // per §10.5 (v0.183): a user `Equals(E)` replaces the §8.3 default
    // (underlying-integer comparison) for boxed dispatch.
    return boxEqualsThunkOver(
        fnName, enumLlvmType(ts), [&](llvm::Value* a, llvm::Value* b) {
            return emitEnumEquals(a, b, ts);
        });
}

llvm::Function* Emitter::boxEqualsThunkOver(
        const std::string& fnName, llvm::Type* payloadTy,
        llvm::function_ref<llvm::Value*(llvm::Value*, llvm::Value*)> equal) {
    auto* fnTy = llvm::FunctionType::get(i1(), {ptrTy(), ptrTy()},
                                         /*isVarArg=*/false);
    auto* thunk = llvm::Function::Create(
        fnTy, llvm::Function::InternalLinkage, fnName, module_.get());
    auto* entry = llvm::BasicBlock::Create(llvm_, "entry", thunk);
    {
        ThunkScope scope(currentFn_, builder_, thunk, entry);
        ThunkUnwindIsolation unwindIso(*this);  // fix-forward #8142
        llvm::Value* self  = thunk->getArg(0);
        llvm::Value* other = thunk->getArg(1);
        auto* nullP = llvm::ConstantPointerNull::get(ptrTy());

        // Block 1: check other != null.
        auto* notNullBB = llvm::BasicBlock::Create(llvm_, "beq.nonnull", thunk);
        auto* checkBB   = llvm::BasicBlock::Create(llvm_, "beq.check",   thunk);
        auto* endBB     = llvm::BasicBlock::Create(llvm_, "beq.end",     thunk);

        builder_.CreateCondBr(
            builder_.CreateICmpEQ(other, nullP), endBB, notNullBB);

        // other is non-null: compare word 0 of `other` against word 0 of
        // `self` — ONE load each, no second dereference.
        // ⚠ fix #2980 (spec §8.3, the bz$uniteq defect class): pre-fix this
        // loaded word 0 of `other` as a vtable and then DEREFERENCED IT to
        // read vtable[0] (the descriptor) — a global-buffer-overflow under
        // ASan when `other` is a `%bz.string` (whose word 0 is the char-data
        // pointer, not a vtable), invisible to the plain oracle. `Equals` per
        // §8.3 dispatches through `lowerObjectEquals`, which sends a NON-string,
        // non-null `other` of ANY Object kind here, so a `%bz.string` operand
        // reaches this thunk (confirmed via IR: `bz$boxeq$<T>` is the indirect
        // callee at the vtable Equals slot). Comparing the loaded vtable
        // pointers is exactly as discriminating as comparing the loaded
        // descriptors they point to: a box's word 0 IS its vtable, and the
        // vtable uniquely identifies the type (for a generic record each
        // instantiation mints its own vtable via specializedBoxVtableFor, so
        // #1939 leg 2's invariant — same-instantiation boxes match, sibling
        // instantiations do not — holds under vtable identity exactly as it
        // did under descriptor identity). Same one-load fix bz$uniteq already
        // took (it compared against a static global because the unit type has
        // no instantiations; `self`'s own word 0 is the general form).
        builder_.SetInsertPoint(notNullBB);
        llvm::Value* otherVtbl = builder_.CreateLoad(ptrTy(), other, "beq.ovtbl");
        llvm::Value* selfVtbl = builder_.CreateLoad(ptrTy(), self, "beq.svtbl");
        builder_.CreateCondBr(
            builder_.CreateICmpEQ(otherVtbl, selfVtbl), checkBB, endBB);

        // Types match: load both payloads (offset 2 words) and compare.
        builder_.SetInsertPoint(checkBB);
        llvm::Value* selfPayload  = builder_.CreateGEP(
            ptrTy(), self,  {builder_.getInt32(2)}, "beq.spay");
        llvm::Value* otherPayload = builder_.CreateGEP(
            ptrTy(), other, {builder_.getInt32(2)}, "beq.opay");
        llvm::Value* eq = equal(
            builder_.CreateLoad(payloadTy, selfPayload,  "beq.sv"),
            builder_.CreateLoad(payloadTy, otherPayload, "beq.ov"));
        llvm::BasicBlock* checkEnd = builder_.GetInsertBlock();
        builder_.CreateBr(endBB);

        builder_.SetInsertPoint(endBB);
        auto* phi = builder_.CreatePHI(i1(), 3, "beq.res");
        phi->addIncoming(builder_.getFalse(), entry);     // other was null
        phi->addIncoming(builder_.getFalse(), notNullBB); // descriptor mismatch
        phi->addIncoming(eq, checkEnd);                   // structural result
        builder_.CreateRet(phi);
    }
    return thunk;
}

// fix #5068 (§9.1 / §9.2 / stdlib §2.9, v0.307): the `IEquatable<T>.Equals`
// itable slot of a boxed record whose witness is the SYNTHESIZED `Equals(T)`.
// Signature `i1(ptr box, <record struct> other)`: the interface caller passes
// `this` as the box and the `T`-typed argument BY VALUE, exactly as a
// user-written `Equals(other: Point)` box thunk forwards it. Loads the
// receiver's payload (two words past the box header, the slot every box thunk
// reads) and runs the same emitStructEquality the `=` operator and the
// universal `bz$boxeq$` thunk use, so the three spellings of §8.3 equality can
// never disagree. Depends on the ACTIVE genericSubst_ exactly like
// boxRecordEqualsThunkCore: the per-instantiation variant installs the
// substitution first (specializedBoxVtableFor).
llvm::Function* Emitter::boxRecordIEquatableEqualsThunk(
        const sema::TypeSymbol* ts, const std::string& fnName) {
    llvm::StructType* st = recordStruct(ts);
    auto* fnTy = llvm::FunctionType::get(i1(), {ptrTy(), st},
                                         /*isVarArg=*/false);
    auto* thunk = llvm::Function::Create(
        fnTy, llvm::Function::InternalLinkage, fnName, module_.get());
    auto* entry = llvm::BasicBlock::Create(llvm_, "entry", thunk);
    {
        ThunkScope scope(currentFn_, builder_, thunk, entry);
        ThunkUnwindIsolation unwindIso(*this);  // fix-forward #8142
        llvm::Value* selfPayload = builder_.CreateGEP(
            ptrTy(), thunk->getArg(0), {builder_.getInt32(2)}, "bieq.spay");
        llvm::Value* sv = builder_.CreateLoad(st, selfPayload, "bieq.sv");
        builder_.CreateRet(
            emitStructEquality(sv, thunk->getArg(1), st, ts));
    }
    return thunk;
}

llvm::Constant* Emitter::boxRecordEqualsThunk(const sema::TypeSymbol* ts) {
    auto it = boxRecordEqualsFns_.find(ts);
    if (it != boxRecordEqualsFns_.end()) return it->second;
    llvm::Function* thunk = boxRecordEqualsThunkCore(
        ts, "bz$boxeq$" + std::string(ts->name));
    boxRecordEqualsFns_[ts] = thunk;
    return thunk;
}

// #2176 (§9.1/§9.6, spec v0.226): per-instantiation Equals thunk for a
// constructed GENERIC RECORD. Installs genericSubst_ + genericSubstSemaTy_
// from `args` (one entry per ts->genericParams, positional) around the core
// emit so recordStruct/recordMemberTypeResolved resolve the SUBSTITUTED
// concrete field layout, then restores the caller's substitution. The sole
// caller (specializedBoxVtableFor) is cached per instantiation, so this runs
// exactly once per (record, instantiation) and needs no extra cache.
llvm::Constant* Emitter::boxRecordEqualsThunkFor(
        const sema::TypeSymbol* ts,
        const std::vector<const sema::TypeRef*>& args,
        const std::string& suffix) {
    auto savedLLVM = genericSubst_;
    auto savedSema = genericSubstSemaTy_;
    for (std::size_t i = 0; i < ts->genericParams.size() && i < args.size();
         ++i) {
        const sema::Symbol* gp = ts->genericParams[i];
        if (!gp || !args[i]) continue;
        genericSubst_[gp->name] = lowerTypeRef(args[i]);
        genericSubstSemaTy_[gp->name] = args[i];
    }
    llvm::Function* thunk = boxRecordEqualsThunkCore(
        ts, "bz$boxeq$" + std::string(ts->name) + "$" + suffix);
    genericSubst_ = std::move(savedLLVM);
    genericSubstSemaTy_ = std::move(savedSema);
    return thunk;
}


// §9.1 / §9.6 (#961): per-type structural GetHashCode thunk `i32(ptr this)` for
// a boxed RECORD or boxed ENUM. Loads the payload (two words past the box
// header) and runs emitRecordHashCode (record) or emitValueHashCode (enum).
//
// `fnName` lets the per-instantiation variant (#2176, boxRecordHashThunkFor)
// emit under a distinct name. The RECORD branch depends on the ACTIVE
// genericSubst_ (recordStruct resolves the substituted concrete struct and
// recordMemberTypeResolved resolves each field's concrete type); the
// per-declaration shared thunk is emitted with no subst active.
llvm::Function* Emitter::boxRecordHashThunkCore(const sema::TypeSymbol* ts,
                                                const std::string& fnName) {
    auto* fnTy = llvm::FunctionType::get(i32(), {ptrTy()}, /*isVarArg=*/false);
    auto* thunk = llvm::Function::Create(
        fnTy, llvm::Function::InternalLinkage, fnName, module_.get());
    auto* entry = llvm::BasicBlock::Create(llvm_, "entry", thunk);
    {
        ThunkScope scope(currentFn_, builder_, thunk, entry);
        ThunkUnwindIsolation unwindIso(*this);  // fix-forward #8142
        llvm::Value* self = thunk->getArg(0);
        llvm::Value* payload = builder_.CreateGEP(
            ptrTy(), self, {builder_.getInt32(2)}, "bhash.pay");
        llvm::Value* h;
        if (ts->kind == ast::TypeDeclKind::Record) {
            llvm::StructType* st = recordStruct(ts);
            llvm::Value* rv = builder_.CreateLoad(st, payload, "bhash.rv");
            h = emitRecordHashCode(rv, ts);
        } else if (ts->kind == ast::TypeDeclKind::Choice) {
            // fix #3900 (§35.7/§35.8, v0.294): tag + active-payload hash for
            // a boxed choice — see boxRecordEqualsThunkCore's Choice branch
            // for why this is unconditionally the auto-hashable form (the
            // caller diverts a non-auto-hashable choice's slot elsewhere).
            llvm::StructType* st = choiceStruct(ts);
            llvm::Value* cv = builder_.CreateLoad(st, payload, "bhash.cv");
            h = emitChoiceHashCode(cv, ts);
        } else {
            // per §10.5 (v0.183): a user `GetHashCode(): int` replaces the §8.3
            // default (hash of the underlying integer) for boxed dispatch.
            llvm::Type* ety = enumLlvmType(ts);
            llvm::Value* ev = builder_.CreateLoad(ety, payload, "bhash.ev");
            h = emitEnumHashCode(ev, ts);
        }
        if (h->getType() != i32())
            h = builder_.CreateZExtOrTrunc(h, i32());
        builder_.CreateRet(h);
    }
    return thunk;
}

llvm::Constant* Emitter::boxRecordHashThunk(const sema::TypeSymbol* ts) {
    auto it = boxRecordHashFns_.find(ts);
    if (it != boxRecordHashFns_.end()) return it->second;
    llvm::Function* thunk = boxRecordHashThunkCore(
        ts, "bz$boxhash$" + std::string(ts->name));
    boxRecordHashFns_[ts] = thunk;
    return thunk;
}

// #2176 (§9.1/§9.6, spec v0.226): per-instantiation GetHashCode thunk for a
// constructed GENERIC RECORD. Installs genericSubst_ + genericSubstSemaTy_
// from `args` (one entry per ts->genericParams, positional) around the core
// emit so recordStruct/recordMemberTypeResolved resolve the SUBSTITUTED
// concrete field layout, then restores the caller's substitution. See
// boxRecordEqualsThunkFor — same shape, sole cached caller.
llvm::Constant* Emitter::boxRecordHashThunkFor(
        const sema::TypeSymbol* ts,
        const std::vector<const sema::TypeRef*>& args,
        const std::string& suffix) {
    auto savedLLVM = genericSubst_;
    auto savedSema = genericSubstSemaTy_;
    for (std::size_t i = 0; i < ts->genericParams.size() && i < args.size();
         ++i) {
        const sema::Symbol* gp = ts->genericParams[i];
        if (!gp || !args[i]) continue;
        genericSubst_[gp->name] = lowerTypeRef(args[i]);
        genericSubstSemaTy_[gp->name] = args[i];
    }
    llvm::Function* thunk = boxRecordHashThunkCore(
        ts, "bz$boxhash$" + std::string(ts->name) + "$" + suffix);
    genericSubst_ = std::move(savedLLVM);
    genericSubstSemaTy_ = std::move(savedSema);
    return thunk;
}


// §9.1 / §9.6 (#961): per-primitive structural Equals thunk `i1(ptr this, ptr other)`
// for a boxed PRIMITIVE (int, bool, char, …). Guards `other` is a box of the
// same primitive (same vtable pointer — fix #2980, the bz$uniteq one-load
// device, no second dereference), then loads both scalar payloads and compares
// by value (ICmpEQ for integers, FCmpOEQ for floats).
llvm::Constant* Emitter::primBoxEqualsThunk(sema::PrimitiveType prim,
                                            const char* nm) {
    auto it = primBoxEqualsFns_.find(nm);
    if (it != primBoxEqualsFns_.end()) return it->second;

    auto* fnTy = llvm::FunctionType::get(i1(), {ptrTy(), ptrTy()},
                                         /*isVarArg=*/false);
    // #2301 (§8.6 / §2.8.3 rule 4): LinkOnceODR — the per-primitive box
    // Equals thunk body is deterministic (a load/compare/branch on the payload
    // via `lowerPrimitive(prim)`, which is module-independent), so
    // byte-identical across compilations. ODR-merging makes `pvt$<nm>` slot [4]
    // byte-identical, which is what lets `pvt$<nm>` itself be LinkOnceODR.
    auto* thunk = llvm::Function::Create(
        fnTy, llvm::Function::LinkOnceODRLinkage,
        std::string("bz$primeq$") + nm, module_.get());
    primBoxEqualsFns_[nm] = thunk;
    auto* entry = llvm::BasicBlock::Create(llvm_, "entry", thunk);
    {
        ThunkScope scope(currentFn_, builder_, thunk, entry);
        ThunkUnwindIsolation unwindIso(*this);  // fix-forward #8142
        llvm::Value* self  = thunk->getArg(0);
        llvm::Value* other = thunk->getArg(1);
        auto* nullP = llvm::ConstantPointerNull::get(ptrTy());

        auto* notNullBB = llvm::BasicBlock::Create(llvm_, "peq.nonnull", thunk);
        auto* checkBB   = llvm::BasicBlock::Create(llvm_, "peq.check",   thunk);
        auto* endBB     = llvm::BasicBlock::Create(llvm_, "peq.end",     thunk);

        builder_.CreateCondBr(
            builder_.CreateICmpEQ(other, nullP), endBB, notNullBB);

        // ONE load each: compare word 0 of `other` against word 0 of `self`.
        // ⚠ fix #2980 (spec §8.3, the bz$uniteq defect class): pre-fix this
        // loaded word 0 of `other` as a vtable and then DEREFERENCED IT to
        // read vtable[0] (the descriptor) — a global-buffer-overflow under ASan
        // when `other` is a `%bz.string` (whose word 0 is the char-data pointer,
        // not a vtable). `Equals` per §8.3 dispatches through lowerObjectEquals,
        // which sends a non-string, non-null `other` of ANY Object kind here,
        // so a `%bz.string` operand reaches this thunk (confirmed via IR:
        // `bz$primeq$int` is the indirect callee at the vtable Equals slot).
        // Comparing the loaded vtable pointers is exactly as discriminating as
        // comparing the descriptors: `self`'s word 0 IS this primitive's box
        // vtable, and a matching `other` carries the same vtable. Same one-load
        // fix bz$uniteq already took.
        builder_.SetInsertPoint(notNullBB);
        llvm::Value* otherVtbl = builder_.CreateLoad(ptrTy(), other, "peq.ovtbl");
        llvm::Value* selfVtbl = builder_.CreateLoad(ptrTy(), self, "peq.svtbl");
        builder_.CreateCondBr(
            builder_.CreateICmpEQ(otherVtbl, selfVtbl), checkBB, endBB);

        // Same primitive type: load both payloads and compare.
        builder_.SetInsertPoint(checkBB);
        llvm::Type* valTy = lowerPrimitive(prim);
        llvm::Value* selfPayload  = builder_.CreateGEP(
            ptrTy(), self,  {builder_.getInt32(2)}, "peq.spay");
        llvm::Value* otherPayload = builder_.CreateGEP(
            ptrTy(), other, {builder_.getInt32(2)}, "peq.opay");
        llvm::Value* sv = builder_.CreateLoad(valTy, selfPayload,  "peq.sv");
        llvm::Value* ov = builder_.CreateLoad(valTy, otherPayload, "peq.ov");
        llvm::Value* eq;
        if (valTy->isFloatingPointTy())
            eq = builder_.CreateFCmpOEQ(sv, ov);
        else if (valTy->isIntegerTy())
            eq = builder_.CreateICmpEQ(sv, ov);
        else {
            // #2793 (§8.3 "Primitive → Value comparison"): a payload the scalar
            // predicates cannot express. `decimal` lowers to a 16-byte
            // {i32×4} struct, on which CreateICmpEQ is not merely wrong but
            // INVALID IR (ICmpInst accepts only int/ptr operands) — and a byte
            // compare would be a silent wrong answer besides: per §4.4 decimal
            // is an "Exact representation of finite decimal fractions", so
            // 12.5m and 12.50m are one value carrying different scale bits.
            // Route through emitValueEquality — the same canonical per-value
            // helper `=` and record-field equality use, which calls
            // bz_decimal_cmp for decimal (#663/#685) — so box Equals agrees with
            // `=` and with bz_decimal_hash, keeping §8.3's invariant "if
            // a.Equals(b) then a.GetHashCode() = b.GetHashCode()".
            sema::TypeRef primRef;
            primRef.kind      = sema::TypeRef::Kind::Primitive;
            primRef.primitive = prim;
            eq = emitValueEquality(sv, ov, &primRef);
        }
        llvm::BasicBlock* checkEnd = builder_.GetInsertBlock();
        builder_.CreateBr(endBB);

        builder_.SetInsertPoint(endBB);
        auto* phi = builder_.CreatePHI(i1(), 3, "peq.res");
        phi->addIncoming(builder_.getFalse(), entry);     // other was null
        phi->addIncoming(builder_.getFalse(), notNullBB); // descriptor mismatch
        phi->addIncoming(eq, checkEnd);                   // value equality
        builder_.CreateRet(phi);
    }
    return thunk;
}


// §9.1 / §9.6 (#961): per-primitive GetHashCode thunk `i32(ptr this)` for a
// boxed PRIMITIVE. Loads the scalar payload and runs emitValueHashCode with
// the primitive's TypeRef so equal values produce equal hashes.
llvm::Constant* Emitter::primBoxHashThunk(sema::PrimitiveType prim,
                                          const char* nm) {
    auto it = primBoxHashFns_.find(nm);
    if (it != primBoxHashFns_.end()) return it->second;

    auto* fnTy = llvm::FunctionType::get(i32(), {ptrTy()}, /*isVarArg=*/false);
    // #2301 (§8.6 / §2.8.3 rule 4): LinkOnceODR — the per-primitive box
    // GetHashCode thunk body is deterministic (load payload via
    // `lowerPrimitive(prim)`, dispatch to `emitValueHashCode` with a fixed
    // TypeRef), so byte-identical across compilations. ODR-merging makes
    // `pvt$<nm>` slot [5] byte-identical, which is what lets `pvt$<nm>`
    // itself be LinkOnceODR.
    auto* thunk = llvm::Function::Create(
        fnTy, llvm::Function::LinkOnceODRLinkage,
        std::string("bz$primhash$") + nm, module_.get());
    primBoxHashFns_[nm] = thunk;
    auto* entry = llvm::BasicBlock::Create(llvm_, "entry", thunk);
    {
        ThunkScope scope(currentFn_, builder_, thunk, entry);
        ThunkUnwindIsolation unwindIso(*this);  // fix-forward #8142
        llvm::Value* self = thunk->getArg(0);
        llvm::Value* payload = builder_.CreateGEP(
            ptrTy(), self, {builder_.getInt32(2)}, "phash.pay");
        llvm::Type* valTy = lowerPrimitive(prim);
        llvm::Value* val = builder_.CreateLoad(valTy, payload, "phash.val");
        sema::TypeRef primRef;
        primRef.kind      = sema::TypeRef::Kind::Primitive;
        primRef.primitive = prim;
        llvm::Value* h = emitValueHashCode(val, &primRef);
        if (h->getType() != i32())
            h = builder_.CreateZExtOrTrunc(h, i32());
        builder_.CreateRet(h);
    }
    return thunk;
}


// §8.6 / §5.1 (#1311): build the interface itable/itmap for a boxed PRIMITIVE
// so dispatch through a builtin generic interface it implements
// (IComparable<T>/IEquatable<T>, stdlib §9.1–§9.5) reaches a real
// CompareTo/Equals. Each boxable primitive (other than Boolean, which
// implements IEquatable<bool> only — §9.4) implements IComparable<T> AND
// IEquatable<T> where T is the primitive's own alias. The itable slots hold
// freshly-built thunks whose signature is `int/bool(ptr this, T other)`: they
// load the scalar payload from the box (offset 16, the same slot
// primBoxEqualsThunk reads) and run the same signed/unsigned/ordered-FP
// comparison the DIRECT primitive CompareTo/Equals lowering uses
// (LlvmBackend_Exprs.cpp, fix #586 / #863). At dispatch time the itable
// call's needsConcrete reconciliation builds the matching fnTy from the real
// arg types, so the i32-erased interface signature never mis-types the call.
// Mirrors ensureSpanBoxVtable's itable/itmap assembly. Returns nullptr when
// the builtin interface descriptors are unavailable (so the box vtable keeps
// its null itmap and dispatch on the interface bails rather than crashes).
llvm::GlobalVariable* Emitter::buildPrimBoxItmap(sema::PrimitiveType prim,
                                                 const char* nm) {
    using P = sema::PrimitiveType;
    // Boolean implements IEquatable<bool> only (§9.4 — no IComparable<bool>).
    bool hasCmp = prim != P::Bool;

    // Locate the builtin interface TypeSymbols and their descriptors.
    auto* cmpSym = ctx_.builtinInterfaceSym("IComparable");
    auto* eqSym  = ctx_.builtinInterfaceSym("IEquatable");
    auto cmpDescIt = hasCmp && cmpSym ? descArray_.find(cmpSym) : descArray_.end();
    auto eqDescIt  = eqSym ? descArray_.find(eqSym) : descArray_.end();
    bool haveCmp = hasCmp && cmpDescIt != descArray_.end();
    bool haveEq  = eqDescIt != descArray_.end();
    if (!haveCmp && !haveEq) return nullptr;

    llvm::Type* valTy = lowerPrimitive(prim);
    if (!valTy) return nullptr;

    // Comparison class — mirrors the direct primitive CompareTo/Equals lowering.
    // #2793: the FP and non-scalar tests are driven by the LOWERED payload shape,
    // not by a name list, so a primitive whose payload is not a scalar can never
    // silently fall into the signed-integer default below. `decimal` lowers to a
    // {i32×4} struct: ICmpSGT on it is invalid IR, and its BYTES are not ordered
    // at all — per §4.4 decimal is an "Exact representation of finite decimal
    // fractions", so 12.5m and 12.50m are one value carrying different scale
    // bits. bz_decimal_cmp is decimal's only ordering (#663/#685), and stdlib
    // §9.3 declares `Decimal: IComparable<decimal>, IEquatable<decimal>` — these
    // itable slots are the boxed spelling of exactly those two members.
    // Signedness among INTEGER payloads stays a name test: it is a genuine
    // per-primitive property with no LLVM-type witness (i32 is both int and uint).
    bool isFP          = valTy->isFloatingPointTy();
    bool isDecimal     = prim == P::Decimal;
    bool isUnsignedInt = prim == P::UInt  || prim == P::ULong ||
                         prim == P::UShort|| prim == P::Byte;
    // Category-blind backstop: any future payload shape that is neither an
    // ordered scalar nor decimal gets NO itmap (the box vtable keeps its null
    // itmap and interface dispatch bails) rather than malformed comparison IR.
    if (!isFP && !isDecimal && !valTy->isIntegerTy()) return nullptr;

    // Helper: load the scalar payload from the box (offset 16 = GEP index 2 on
    // a byte-strided ptr, the same slot primBoxEqualsThunk/primBoxHashThunk
    // read). `tb` is a standalone builder positioned at the thunk's entry.
    auto loadPayload = [&](llvm::IRBuilder<>& tb,
                           llvm::Value* box) -> llvm::Value* {
        llvm::Value* pay = tb.CreateGEP(
            ptrTy(), box, {llvm::ConstantInt::get(i32(), 2)}, "pbcmp.pay");
        return tb.CreateLoad(valTy, pay, "pbcmp.val");
    };
    // #2793: the decimal thunks want the payload's ADDRESS (bz_decimal_* take
    // pointers), not a loaded struct — the same offset-16 slot, unloaded.
    auto decPayloadPtr = [&](llvm::IRBuilder<>& tb,
                             llvm::Value* box) -> llvm::Value* {
        return tb.CreateGEP(ptrTy(), box,
                            {llvm::ConstantInt::get(i32(), 2)}, "pbdec.pay");
    };
    // …and a stack slot for the by-value `other` argument, for the same reason.
    auto decByValSlot = [&](llvm::IRBuilder<>& tb,
                            llvm::Value* v) -> llvm::Value* {
        llvm::Value* slot = tb.CreateAlloca(valTy, nullptr, "pbdec.oslot");
        tb.CreateStore(v, slot);
        return slot;
    };

    // --- CompareTo thunk: i32(ptr this, T other) — (a>b) - (a<b) → -1/0/1 ---
    llvm::Function* cmpFn = nullptr;
    if (haveCmp) {
        auto* fnTy = llvm::FunctionType::get(i32(), {ptrTy(), valTy}, false);
        // #2301 (§8.6 / §2.8.3 rule 4): LinkOnceODR — the per-primitive box
        // CompareTo thunk body is deterministic (load payload, then signed-/
        // unsigned-/FP-compare or bz_decimal_cmp), byte-identical across
        // compilations. ODR-merging makes the IComparable itable byte-
        // identical, which is what lets the itmap (and ultimately `pvt$<nm>`)
        // itself be LinkOnceODR.
        cmpFn = llvm::Function::Create(
            fnTy, llvm::Function::LinkOnceODRLinkage,
            std::string("bz$primcmp$") + nm, module_.get());
        auto* entry = llvm::BasicBlock::Create(llvm_, "entry", cmpFn);
        llvm::IRBuilder<> tb(entry);
        llvm::Value* self  = cmpFn->getArg(0);
        llvm::Value* other = cmpFn->getArg(1);
        if (isDecimal) {
            // #2793 / §4.4: bz_decimal_cmp already yields exactly -1/0/1 (it
            // aligns the two scales before comparing mantissas), so it IS
            // CompareTo's result. Read `this`'s payload in place (the box's value
            // bytes, offset 16 — the same slot loadPayload reads) and give the
            // by-value `other` a stack slot, since the runtime takes pointers.
            llvm::Value* selfPay = decPayloadPtr(tb, self);
            llvm::Value* oSlot = decByValSlot(tb, other);
            auto* decCmp = runtime_.declare("bz_decimal_cmp", i32(), {ptrTy(), ptrTy()});
            tb.CreateRet(tb.CreateCall(decCmp, {selfPay, oSlot}, "pbcmp.dec"));
        } else {
            llvm::Value* a = loadPayload(tb, self);
            llvm::Value* b = other;
            llvm::Value* gt, *lt;
            if (isFP) {
                gt = tb.CreateFCmpOGT(a, b, "pbcmp.gt");
                lt = tb.CreateFCmpOLT(a, b, "pbcmp.lt");
            } else if (isUnsignedInt) {
                gt = tb.CreateICmpUGT(a, b, "pbcmp.gt");
                lt = tb.CreateICmpULT(a, b, "pbcmp.lt");
            } else {
                gt = tb.CreateICmpSGT(a, b, "pbcmp.gt");
                lt = tb.CreateICmpSLT(a, b, "pbcmp.lt");
            }
            llvm::Value* gtI = tb.CreateZExt(gt, i32(), "pbcmp.gti");
            llvm::Value* ltI = tb.CreateZExt(lt, i32(), "pbcmp.lti");
            tb.CreateRet(tb.CreateSub(gtI, ltI, "pbcmp.res"));
        }
    }

    // --- Equals thunk: i1(ptr this, T other) — payload == other ---
    llvm::Function* eqFn = nullptr;
    if (haveEq) {
        auto* fnTy = llvm::FunctionType::get(i1(), {ptrTy(), valTy}, false);
        // #2301 (§8.6 / §2.8.3 rule 4): LinkOnceODR — the per-primitive
        // IEquatable.Equals thunk body is deterministic, byte-identical across
        // compilations. ODR-merging makes the IEquatable itable byte-
        // identical, which is what lets the itmap (and `pvt$<nm>`) itself be
        // LinkOnceODR. See `cmpFn` above for the matching rationale.
        eqFn = llvm::Function::Create(
            fnTy, llvm::Function::LinkOnceODRLinkage,
            std::string("bz$primeqT$") + nm, module_.get());
        auto* entry = llvm::BasicBlock::Create(llvm_, "entry", eqFn);
        llvm::IRBuilder<> tb(entry);
        llvm::Value* self  = eqFn->getArg(0);
        llvm::Value* other = eqFn->getArg(1);
        if (isDecimal) {
            // #2793 / §4.4 / §8.3: `IEquatable<decimal>.Equals` is
            // `bz_decimal_cmp(a, b) = 0` — the SAME arbiter the boxed
            // `Object.Equals` (primBoxEqualsThunk) and `bz_decimal_hash` use, so
            // 12.5m and 12.50m are equal and hash alike on every path. A raw
            // ICmpEQ here would be invalid IR on the {i32×4} payload.
            llvm::Value* selfPay = decPayloadPtr(tb, self);
            llvm::Value* oSlot = decByValSlot(tb, other);
            auto* decCmp = runtime_.declare("bz_decimal_cmp", i32(), {ptrTy(), ptrTy()});
            llvm::Value* c = tb.CreateCall(decCmp, {selfPay, oSlot}, "pbeq.dec");
            tb.CreateRet(tb.CreateICmpEQ(
                c, llvm::ConstantInt::get(i32(), 0), "pbeq.eq"));
        } else {
            llvm::Value* a = loadPayload(tb, self);
            llvm::Value* r = isFP ? tb.CreateFCmpOEQ(a, other, "pbcmp.eq")
                                  : tb.CreateICmpEQ(a, other, "pbcmp.eq");
            tb.CreateRet(r);
        }
    }

    // --- Assemble itables + itmap (mirrors ensureSpanBoxVtable) ---
    auto buildItable = [&](llvm::Function* fn,
                           const char* iname) -> llvm::GlobalVariable* {
        auto* arrTy = llvm::ArrayType::get(ptrTy(), 1);
        // #2301 (§8.6 / §2.8.3 rule 4): LinkOnceODR — the itable is a
        // single-function array; with the thunk itself LinkOnceODR
        // (`cmpFn`/`eqFn` above), the itable's initializer is byte-identical
        // across compilations. Lets the itmap (and `pvt$<nm>`) itself be
        // LinkOnceODR.
        return new llvm::GlobalVariable(
            *module_, arrTy, /*isConstant=*/true,
            llvm::GlobalValue::LinkOnceODRLinkage,
            llvm::ConstantArray::get(
                arrTy, {llvm::cast<llvm::Constant>(fn)}),
            std::string("itab$prim$") + nm + "$" + iname);
    };

    std::vector<llvm::Constant*> pairs;  // [td$I, itab, …]
    if (haveCmp) {
        auto* itab = buildItable(cmpFn, "IComparable");
        pairs.push_back(llvm::cast<llvm::Constant>(cmpDescIt->second));
        pairs.push_back(llvm::ConstantExpr::getPointerCast(itab, ptrTy()));
    }
    if (haveEq) {
        auto* itab = buildItable(eqFn, "IEquatable");
        pairs.push_back(llvm::cast<llvm::Constant>(eqDescIt->second));
        pairs.push_back(llvm::ConstantExpr::getPointerCast(itab, ptrTy()));
    }
    pairs.push_back(llvm::ConstantPointerNull::get(ptrTy()));  // null terminator

    auto* itmapArrTy = llvm::ArrayType::get(ptrTy(), pairs.size());
    // #2301 (§8.6 / §2.8.3 rule 4): LinkOnceODR — the itmap is the
    // descriptor→itable pair list; the descriptor pointers (built-in
    // interface `btd$IComparable`/`btd$IEquatable`) are ExternalLinkage and
    // already shared; the itables themselves are LinkOnceODR above; so the
    // itmap's initializer is byte-identical across compilations, and the
    // itmap can be merged. The merged itmap is what `pvt$<nm>` slot [1]
    // then references — a single address per binary, used by every
    // module's `bz$vtable$table` discriminator.
    auto* itmapGV = new llvm::GlobalVariable(
        *module_, itmapArrTy, /*isConstant=*/true,
        llvm::GlobalValue::LinkOnceODRLinkage,
        llvm::ConstantArray::get(itmapArrTy, pairs),
        std::string("itmap$prim$") + nm);
    return itmapGV;
}


// per §10.5 (v0.183): find a user-declared plain (non-static, non-override)
// enum member `name` of the given arity — `ToString()`/`GetHashCode()` (0
// params) or `Equals(E)` (1 param). Returns null when the enum declares no such
// member (so the caller emits the §8.5/§8.3 default).
sema::MethodSymbol* Emitter::enumUserMember(const sema::TypeSymbol* ts,
                                            std::string_view name,
                                            size_t nParams) {
    if (!ts || ts->kind != ast::TypeDeclKind::Enum) return nullptr;
    for (sema::Symbol* sym : ts->members) {
        auto* ms = dynamic_cast<sema::MethodSymbol*>(sym);
        if (ms && !symbol_queries::isStaticMethod(ms) && ms->name == name &&
            ms->params.size() == nParams)
            return ms;
    }
    return nullptr;
}

// per §10.5 (v0.183): `enumVal` (the enum's underlying integer, §10.3) → its
// string form. A user `ToString(): string` replaces the §8.5 default (the
// type's qualified name) for the interpolation and boxed-dispatch consumers,
// matching the direct-call behavior.
llvm::Value* Emitter::emitEnumToString(llvm::Value* enumVal,
                                       const sema::TypeSymbol* ts) {
    if (sema::MethodSymbol* user = enumUserMember(ts, "ToString", 0)) {
        auto fit = methodFns_.find(user);
        if (fit != methodFns_.end()) {
            llvm::FunctionType* fty = fit->second->getFunctionType();
            llvm::Type* thisTy = fty->getParamType(0);
            if (enumVal->getType() != thisTy &&
                enumVal->getType()->isIntegerTy() && thisTy->isIntegerTy())
                enumVal = builder_.CreateZExtOrTrunc(enumVal, thisTy);
            return builder_.CreateCall(fty, fit->second, {enumVal});
        }
    }
    // fix #2934 (§8.5, v0.252): "for … enums: the type's qualified name (the
    // stdlib §2.13 `FullName` rendering, as for classes)".
    return lowerStringLiteral(
        std::string("\"") + spec85QualifiedTypeName(ts) + "\"", false);
}

// per §10.5 (v0.183): equality of two enum values (`a`, `b` are the underlying
// integers). A user `Equals(E): bool` replaces the §8.3 default (integer
// comparison) for the boxed-dispatch and hash-container consumers.
llvm::Value* Emitter::emitEnumEquals(llvm::Value* a, llvm::Value* b,
                                     const sema::TypeSymbol* ts) {
    // fix #6202 (§10.5 / §9.2, v0.338): only the own-typed `Equals(other: E)`
    // fills the enum's equality; an `Equals(other: int)` is a different
    // member and must not run on the enumerator integers. Scan for the
    // own-typed one (plain, preferred over a moded overload as in #6263).
    sema::MethodSymbol* user = nullptr;
    for (sema::Symbol* sym : ts->members) {
        auto* ms = dynamic_cast<sema::MethodSymbol*>(sym);
        if (!ms || ms->isOperator || symbol_queries::isStaticMethod(ms) ||
            ms->name != "Equals" || ms->params.size() != 1)
            continue;
        auto* ps = dynamic_cast<sema::ParameterSymbol*>(ms->params[0]);
        const sema::TypeRef* pt =
            !ps ? nullptr
                : (ps->declType ? ctx_.resolvedType(*ps->declType)
                                : ps->resolvedDeclType);
        if (!pt || pt->kind != sema::TypeRef::Kind::Named || pt->nullable ||
            pt->declaration != ts)
            continue;
        bool plain = ps->modifier.empty() && !ps->hasDefault;
        if (plain || !user) user = ms;
        if (plain) break;
    }
    if (user) {
        auto fit = methodFns_.find(user);
        if (fit != methodFns_.end()) {
            llvm::FunctionType* fty = fit->second->getFunctionType();
            llvm::Type* selfTy  = fty->getParamType(0);
            llvm::Type* otherTy = fty->getParamType(1);
            // §10.5's sanctioned form is `Equals(E)`: both `this` and the
            // parameter lower to the enum's underlying integer. Dispatch only
            // when that holds (a non-integer parameter — e.g. an `Object?`
            // signature — would need boxing; leave that to the default rather
            // than emit a type-mismatched call).
            if (selfTy->isIntegerTy() && otherTy->isIntegerTy()) {
                if (a->getType() != selfTy && a->getType()->isIntegerTy())
                    a = builder_.CreateZExtOrTrunc(a, selfTy);
                if (b->getType() != otherTy && b->getType()->isIntegerTy())
                    b = builder_.CreateZExtOrTrunc(b, otherTy);
                return builder_.CreateCall(fty, fit->second, {a, b});
            }
        }
    }
    if (a->getType() != b->getType() && a->getType()->isIntegerTy() &&
        b->getType()->isIntegerTy())
        b = builder_.CreateZExtOrTrunc(b, a->getType());
    // fix #4565 (§10.5, v0.306): defense-in-depth. §10.5 defines enum
    // equality as integer comparison ("`a`, `b` are the underlying
    // integers" — the doc comment above), and §10.3's colon-list gate (fix
    // #4565, TypeResolution_Names.cpp) now guarantees a locally-declared
    // enum's underlying representation is always one of the eight integer
    // primitives — so `a`/`b` should always be integer-typed by the time
    // they reach this unconditional `CreateICmpEQ`. Before that gate,
    // `enum Ratio: double` carried a `double` underlying type all the way
    // here and this call emitted `icmp eq double %beq.sv, %beq.ov`, which
    // `ICmpInst::AssertOK` rejects — a verifier abort (malformed IR) rather
    // than a compile-time diagnostic. This is the same "icmp reached with
    // operands no arm claims" class as #4511 and #4553's `s17_5_0004`. Guard
    // the instruction itself so this function can never emit malformed IR,
    // regardless of what other route might one day reach it with a
    // non-integer pair — a codegen path able to emit unverifiable IR at all
    // is a latent miscompile wherever such a route exists.
    if (!a->getType()->isIntegerTy() || !b->getType()->isIntegerTy()) {
        ctx_.diagnostics().report(
            Severity::Error, ts ? ts->declLoc : SourceLocation{},
            std::string("internal: emitEnumEquals: enum `") +
                (ts ? std::string(ts->name) : std::string("<unknown>")) +
                "` reached equality codegen with a non-integer underlying "
                "representation — §10.5 defines enum equality as integer "
                "comparison, and §10.3's colon-list gate should make this "
                "unreachable (#4565)");
        return llvm::ConstantInt::getFalse(llvm_);
    }
    return builder_.CreateICmpEQ(a, b);
}

// per §10.5 (v0.183): hash of an enum value (`enumVal` is the underlying
// integer) → i32. A user `GetHashCode(): int` replaces the §8.3 default (a
// hash of the integer value) for the boxed-dispatch and hash-container
// consumers.
llvm::Value* Emitter::emitEnumHashCode(llvm::Value* enumVal,
                                       const sema::TypeSymbol* ts) {
    if (sema::MethodSymbol* user = enumUserMember(ts, "GetHashCode", 0)) {
        auto fit = methodFns_.find(user);
        if (fit != methodFns_.end()) {
            llvm::FunctionType* fty = fit->second->getFunctionType();
            llvm::Type* thisTy = fty->getParamType(0);
            if (enumVal->getType() != thisTy &&
                enumVal->getType()->isIntegerTy() && thisTy->isIntegerTy())
                enumVal = builder_.CreateZExtOrTrunc(enumVal, thisTy);
            llvm::Value* h = builder_.CreateCall(fty, fit->second, {enumVal});
            if (h->getType() != i32())
                h = builder_.CreateZExtOrTrunc(h, i32());
            return h;
        }
    }
    // §8.3 default: hash by the underlying integer value (emitValueHashCode
    // folds a wide underlying type the same way the record/box path did).
    sema::TypeRef enumRef;
    enumRef.kind        = sema::TypeRef::Kind::Named;
    enumRef.declaration = const_cast<sema::TypeSymbol*>(ts);
    llvm::Value* h = emitValueHashCode(enumVal, &enumRef);
    if (h->getType() != i32())
        h = builder_.CreateZExtOrTrunc(h, i32());
    return h;
}

// §8.5 / §8.6 (#417): the uniform ToString thunk for a boxed RECORD or boxed
// ENUM. The receiver is the BOX pointer { vtable*, i64 rc, payload }; the
// payload starts two words in (offset 16, BZ_BOX layout). For a record the
// thunk prefers a user `ToString()` override and otherwise emits the
// synthesized §8.5/§9.1/§9.2 property-listing form. For an enum the thunk
// dispatches to a user `ToString()` (per §10.5) else returns the type name.
llvm::Constant* Emitter::boxToStringThunk(const sema::TypeSymbol* ts) {
    auto it = boxToStringFns_.find(ts);
    if (it != boxToStringFns_.end()) return it->second;

    auto* fnTy = llvm::FunctionType::get(ptrTy(), {ptrTy()}, /*isVarArg=*/false);
    auto* thunk = llvm::Function::Create(
        fnTy, llvm::Function::InternalLinkage,
        "bz$boxtostr$" + std::string(ts->name), module_.get());
    boxToStringFns_[ts] = thunk;
    auto* entry = llvm::BasicBlock::Create(llvm_, "entry", thunk);
    {
        ThunkScope scope(currentFn_, builder_, thunk, entry);
        ThunkUnwindIsolation unwindIso(*this);  // fix-forward #8142
        llvm::Value* result = nullptr;
        if (ts->kind == ast::TypeDeclKind::Enum) {
            // per §10.5 (v0.183): a user `ToString(): string` replaces the §8.5
            // default (the type's qualified name) for boxed dispatch too. Load
            // the enum's underlying integer from the box payload (two words in)
            // and route through the shared user-or-default helper.
            llvm::Value* boxPtr = thunk->getArg(0);
            llvm::Value* payload = builder_.CreateGEP(
                ptrTy(), boxPtr, {builder_.getInt32(2)}, "box.valptr");
            llvm::Value* enumVal = builder_.CreateLoad(
                enumLlvmType(ts), payload, "box.enumval");
            result = emitEnumToString(enumVal, ts);
        } else if (ts->kind == ast::TypeDeclKind::Choice) {
            // fix #3900 (§35.7/§35.8/§8.5, v0.294): payload is the choice
            // struct (tag + active-case payload) two words into the box,
            // mirroring the record layout. §35.7: "Methods … other than a
            // homogeneous `=`/`<>` neither qualify nor disqualify" a choice
            // from auto-hashable, so a `ToString()` override is independent
            // of eligibility and must be preferred first, exactly as for a
            // record — reuse the SAME scan, not a choice-specific copy.
            llvm::Value* boxPtr = thunk->getArg(0);
            llvm::Value* payload = builder_.CreateGEP(
                ptrTy(), boxPtr, {builder_.getInt32(2)}, "box.valptr");
            sema::MethodSymbol* userToStr = nullptr;
            for (sema::Symbol* sym : ts->members) {
                auto* ms = dynamic_cast<sema::MethodSymbol*>(sym);
                if (ms && !symbol_queries::isStaticMethod(ms) && ms->name == "ToString" &&
                    ms->params.empty()) { userToStr = ms; break; }
            }
            if (userToStr) {
                auto fit = methodFns_.find(userToStr);
                if (fit != methodFns_.end())
                    result = builder_.CreateCall(fit->second->getFunctionType(),
                                                 fit->second, {payload});
            }
            if (!result) {
                if (sema::isAutoEqualityBearingChoice(ts, ctx_)) {
                    // §35.7's synthesized form: "TypeName.CaseName(field1:
                    // value1, …)" / "TypeName.CaseName" for a payload-free
                    // case — emitChoiceToString, the same renderer the
                    // unboxed `.ToString()` path (LlvmBackend_Calls2.cpp's
                    // lowerValueSemMethodOn Choice branch) uses.
                    llvm::StructType* st = choiceStruct(ts);
                    llvm::Value* chVal =
                        builder_.CreateLoad(st, payload, "cho");
                    result = emitChoiceToString(chVal, ts);
                } else {
                    // #2479 (§35.7, tracked as a genuine spec gap): a choice
                    // that is neither auto-hashable nor user-ToString-
                    // overridden (borrow-bearing, owning — unreachable here,
                    // §8.6 excludes it from boxing — or value-like with an
                    // inadmissible payload) has no §35.7-defined ToString.
                    // The unboxed direct-call surface reports a compile
                    // ERROR for this case (§9.2's use-site rule); the boxed
                    // dynamic-dispatch surface cannot reject at compile
                    // time (the static receiver type is Object/an
                    // interface), so fall back to the same sound default
                    // §8.5 already gives a non-auto-hashable BODY RECORD
                    // (spec85NameOnlyDefaultIsQualified's qualified-name
                    // default) rather than inventing a choice-specific one.
                    result = lowerStringLiteral(
                        std::string("\"") + spec85QualifiedTypeName(ts) + "\"",
                        false);
                }
            }
        } else {
            // Record: payload is the bare record struct two words into the box.
            llvm::Value* boxPtr = thunk->getArg(0);
            llvm::Value* payload = builder_.CreateGEP(
                ptrTy(), boxPtr, {builder_.getInt32(2)}, "box.valptr");
            // Prefer a user `ToString()` override (§8.5 via dispatch); the
            // synthesized property-listing form is the default (§9.1/§9.2).
            sema::MethodSymbol* userToStr = nullptr;
            for (sema::Symbol* sym : ts->members) {
                auto* ms = dynamic_cast<sema::MethodSymbol*>(sym);
                if (ms && !symbol_queries::isStaticMethod(ms) && ms->name == "ToString" &&
                    ms->params.empty()) { userToStr = ms; break; }
            }
            if (userToStr) {
                auto fit = methodFns_.find(userToStr);
                if (fit != methodFns_.end())
                    result = builder_.CreateCall(fit->second->getFunctionType(),
                                                 fit->second, {payload});
            }
            if (!result) {
                // fix #2934 (§8.5, v0.252): a body record that does NOT satisfy
                // §9.2's auto-equality conditions has no field listing — its
                // §8.5 default is the qualified type name — and the BOXED
                // spelling must answer what the unboxed `.ToString()` answers
                // (§8.6's boxed dispatch is the same member). Asked through the
                // shared predicate, not re-derived.
                if (spec85NameOnlyDefaultIsQualified(ts)) {
                    result = lowerStringLiteral(
                        std::string("\"") + spec85QualifiedTypeName(ts) + "\"",
                        false);
                } else {
                    // Load the record value and build the §9.1/§9.2 form.
                    llvm::StructType* recTy = recordStruct(ts);
                    llvm::Value* recVal =
                        builder_.CreateLoad(recTy, payload, "rec");
                    result = emitRecordToString(recVal, ts);
                }
            }
        }
        builder_.CreateRet(result);
    }
    return thunk;
}


// fix #4234 (§9.1, v0.298): a per-INSTANTIATION MEMOIZED helper wrapping
// emitRecordToString's UNBOXED field-listing body, so a record type reached
// as a FIELD from several sibling positions re-uses ONE function instead of
// re-expanding emitRecordToString's entire recursive body at every
// occurrence. Before this fix, `emitValueToString`'s Record-kind arm called
// `emitRecordToString(val, ts)` directly (inline C++ recursion, no
// memoization) for EVERY field whose type is itself a record — so a
// generic-record "diamond" (`Ri` with `branch` fields all of type
// `R(i-1)`, `branch` deep at each of `depth` levels) re-expanded the WHOLE
// shared subtree at each sibling occurrence: O(branch^depth) LLVM IR
// instructions from a program that only DECLARES the types (no use, no
// instantiation). Measured: one `bz$boxtostr$R4` body alone was 122,545 IR
// lines at branch=3/depth=4, growing ~3x per added level — 75.1s wall /
// 1.5GB RSS at depth=6 (#4234).
//
// ⚠ `recTy` is the CALLER's OWN already-correct struct type (`val->getType()`
// at the call site) — this function does NOT call `recordStruct(rec)` to
// re-derive it, and keys its cache on `recTy`, NOT on `rec`. A first version
// of this fix did both, and review caught it returning WRONG DATA (not just
// wasted work): `recordStruct(rec)` consults ambient generic-substitution
// state (`genericSubst_`) that is NOT re-scoped when recursing into a nested
// field, so for a generic record with more than one reachable instantiation
// (`Box<Box<int>>`'s outer vs. inner `Box<int>` field,
// tests/codegen/boxed_generic_record_equals_2176_test.cpp's
// nested_generic_record_equal_9_1) the FIRST-built cached function's
// `CreateLoad` silently reinterpreted a LATER, differently-laid-out
// instantiation's bytes using the FIRST instantiation's layout. The pre-fix
// direct-recursion code never had this problem because it always trusted the
// VALUE's own already-correct `l->getType()` rather than re-deriving one —
// keying (and loading) off the caller-supplied `recTy` restores exactly that
// guarantee while still memoizing: two calls presenting the SAME concrete
// type share a helper, and a different instantiation (different `recTy`)
// gets its own separate one, mirroring `recordStruct`'s own
// `specializedStructs_` granularity.
//
// Distinct from `boxToStringThunk` above: that thunk's receiver is a BOXED
// pointer (vtable + refcount header, payload two words in) and is keyed in
// `boxToStringFns_`; this helper's receiver is a plain pointer to the raw
// unboxed record struct, keyed in the separate `recordToStringHelperFns_`
// map, and exists purely so the NESTED (field-level) recursion inside
// `emitValueToString` can emit a `call` instead of inlining. The TOP-LEVEL
// direct-dispatch call sites (`LlvmBackend_Calls2.cpp`'s `.ToString()`
// dispatch, `boxToStringThunk` itself, and `LlvmBackend_Exprs.cpp`'s
// interpolation arm) are UNCHANGED — each still calls `emitRecordToString`
// directly for the outermost type, which is now only ONE level's worth of
// inline expansion (its own immediate fields), because any Record-kind
// field it touches is capped by this cache rather than re-expanding
// further.
llvm::Function* Emitter::recordToStringHelperFn(const sema::TypeSymbol* rec,
                                                llvm::StructType* recTy) {
    auto it = recordToStringHelperFns_.find(recTy);
    if (it != recordToStringHelperFns_.end()) return it->second;

    auto* fnTy = llvm::FunctionType::get(ptrTy(), {ptrTy()}, /*isVarArg=*/false);
    auto* fn = llvm::Function::Create(
        fnTy, llvm::Function::InternalLinkage,
        "bz$vtostr$" + std::string(rec->name) + "$" +
            std::to_string(recordToStringHelperFns_.size()),
        module_.get());
    // Memoize BEFORE building the body — mirrors every other thunk cache in
    // this file (boxToStringThunk above, classToStringThunk, …) so a
    // self-referential shape (already rejected at sema by
    // Resolver::recordValueContainsSelf, §9) could not recurse unboundedly
    // even if one slipped through.
    recordToStringHelperFns_[recTy] = fn;
    auto* entry = llvm::BasicBlock::Create(llvm_, "entry", fn);
    {
        ThunkScope scope(currentFn_, builder_, fn, entry);
        ThunkUnwindIsolation unwindIso(*this);  // fix-forward #8142
        llvm::Value* recVal =
            builder_.CreateLoad(recTy, fn->getArg(0), "vtostr.load");
        llvm::Value* result = emitRecordToString(recVal, rec);
        builder_.CreateRet(result);
    }
    return fn;
}

// fix #4234 (§9.1, v0.298): the equality sibling of recordToStringHelperFn
// just above — same rationale AND same per-instantiation `recTy` keying
// (see its comment for why bare `TypeSymbol*` is the wrong key). Type
// `i1(ptr, ptr)`: loads both operands' structs (as `recTy` — both operands
// share one type by construction, a well-typed `=`/`Equals` never compares
// across instantiations) from the incoming pointers and returns
// emitStructEquality's per-field AND-chain.
llvm::Function* Emitter::recordEqualityHelperFn(const sema::TypeSymbol* rec,
                                                llvm::StructType* recTy) {
    auto it = recordEqualityHelperFns_.find(recTy);
    if (it != recordEqualityHelperFns_.end()) return it->second;

    auto* fnTy = llvm::FunctionType::get(i1(), {ptrTy(), ptrTy()},
                                         /*isVarArg=*/false);
    auto* fn = llvm::Function::Create(
        fnTy, llvm::Function::InternalLinkage,
        "bz$veq$" + std::string(rec->name) + "$" +
            std::to_string(recordEqualityHelperFns_.size()),
        module_.get());
    recordEqualityHelperFns_[recTy] = fn;  // memoize before building the body
    auto* entry = llvm::BasicBlock::Create(llvm_, "entry", fn);
    {
        ThunkScope scope(currentFn_, builder_, fn, entry);
        ThunkUnwindIsolation unwindIso(*this);  // fix-forward #8142
        llvm::Value* lVal = builder_.CreateLoad(recTy, fn->getArg(0), "veq.l");
        llvm::Value* rVal = builder_.CreateLoad(recTy, fn->getArg(1), "veq.r");
        llvm::Value* result = emitStructEquality(lVal, rVal, recTy, rec);
        builder_.CreateRet(result);
    }
    return fn;
}

// fix #4234 (§9.1, v0.298): the GetHashCode sibling — wraps
// emitRecordHashCode, same per-instantiation `recTy` keying. Type `i32(ptr)`.
llvm::Function* Emitter::recordHashCodeHelperFn(const sema::TypeSymbol* rec,
                                                llvm::StructType* recTy) {
    auto it = recordHashCodeHelperFns_.find(recTy);
    if (it != recordHashCodeHelperFns_.end()) return it->second;

    auto* fnTy = llvm::FunctionType::get(i32(), {ptrTy()}, /*isVarArg=*/false);
    auto* fn = llvm::Function::Create(
        fnTy, llvm::Function::InternalLinkage,
        "bz$vhash$" + std::string(rec->name) + "$" +
            std::to_string(recordHashCodeHelperFns_.size()),
        module_.get());
    recordHashCodeHelperFns_[recTy] = fn;  // memoize before building the body
    auto* entry = llvm::BasicBlock::Create(llvm_, "entry", fn);
    {
        ThunkScope scope(currentFn_, builder_, fn, entry);
        ThunkUnwindIsolation unwindIso(*this);  // fix-forward #8142
        llvm::Value* recVal =
            builder_.CreateLoad(recTy, fn->getArg(0), "vhash.load");
        llvm::Value* result = emitRecordHashCode(recVal, rec);
        builder_.CreateRet(result);
    }
    return fn;
}

// §8.5 / §8.6 (#417): the uniform ToString thunk for a boxed PRIMITIVE. The
// receiver is the BOX pointer; the scalar value lives two words in. The thunk
// loads the value and formats it via emitPrimitiveToString (int → decimal,
// bool → "True"/"False" per stdlib bool.ToString(), etc.).
llvm::Constant* Emitter::primBoxToStringThunk(sema::PrimitiveType prim,
                                              const char* name) {
    auto it = primBoxToStringFns_.find(name);
    if (it != primBoxToStringFns_.end()) return it->second;

    auto* fnTy = llvm::FunctionType::get(ptrTy(), {ptrTy()}, /*isVarArg=*/false);
    // #2301 (§8.6 / §2.8.3 rule 4): LinkOnceODR — the per-primitive box
    // ToString thunk body is deterministic (load payload via
    // `lowerPrimitive(prim)`, dispatch to `emitPrimitiveToString`, which calls
    // only ExternalLinkage runtime helpers), so byte-identical across
    // compilations. ODR-merging makes `pvt$<nm>` slot [3] byte-identical,
    // which is what lets `pvt$<nm>` itself be LinkOnceODR.
    auto* thunk = llvm::Function::Create(
        fnTy, llvm::Function::LinkOnceODRLinkage,
        std::string("bz$primtostr$") + name, module_.get());
    primBoxToStringFns_[name] = thunk;
    auto* entry = llvm::BasicBlock::Create(llvm_, "entry", thunk);
    {
        ThunkScope scope(currentFn_, builder_, thunk, entry);
        ThunkUnwindIsolation unwindIso(*this);  // fix-forward #8142
        llvm::Value* boxPtr = thunk->getArg(0);
        llvm::Value* payload = builder_.CreateGEP(
            ptrTy(), boxPtr, {builder_.getInt32(2)}, "box.valptr");
        llvm::Type* valTy = lowerPrimitive(prim);
        llvm::Value* val = builder_.CreateLoad(valTy, payload, "boxval");
        llvm::Value* result = emitPrimitiveToString(val, prim);
        builder_.CreateRet(result);
    }
    return thunk;
}


// §8.6 / §12.7 (#417): publish (once) the null-terminated `bz$vtable$table`
// listing every vtable / box-vtable / exception-vtable global codegen emitted.
// bz_obj_is_string scans it: an Object holding a string has `char* data` (not a
// listed vtable) at word 0, so it is not found → recognized as a string. The
// table is built lazily on the first `is/as/ToString string-through-Object`
// site; all vtable globals already exist by the time any function body emits.
llvm::Value* Emitter::vtableTablePtr() {
    if (vtableTableGV_) return vtableTableGV_;
    // #1843 / §8.6 #417: the table must list EVERY vtable an object can carry —
    // including per-monomorphization specialized vtables (vt$C$specN), which are
    // created LAZILY during body lowering, AFTER a call site here would freeze an
    // eagerly-built table. bz_obj_is_string treats an object whose word-0 vtable
    // is NOT in the table as a string, so a missing specialized vtable makes
    // `is`/`as` on that instance silently fail (the #1843 first attempt regressed
    // the matching case this way). Emit a PLACEHOLDER global now (so body lowering
    // has a stable pointer to pass) and swap in the real, complete array at
    // finalizeVtableTable() once allVtables_ is fully populated.
    auto* emptyTy = llvm::ArrayType::get(ptrTy(), 0);
    vtableTableGV_ = new llvm::GlobalVariable(
        *module_, emptyTy, /*isConstant=*/true,
        llvm::GlobalValue::InternalLinkage,
        llvm::ConstantArray::get(emptyTy, {}), "bz$vtable$table$pending");
    return vtableTableGV_;
}


// #1843 / §8.6 #417: build the real `bz$vtable$table` from the now-complete
// allVtables_ and redirect every use of the placeholder to it. Called once at
// the end of run(), after all bodies/ctors/disposers (hence all lazily-created
// specialized/span/box vtables) exist. A no-op when no discriminator was ever
// needed (vtableTablePtr never called).
void Emitter::finalizeVtableTable() {
    // fix #10219: before the table is closed -- the guarded box
    // operations pass it to the runtime (vtableTablePtr()).
    installGuardedBoxOps();
    // fix #10219 (§28.9, §12.1, §2.8.3, v0.361): name every vtable this module
    // DEFINES in the `bz.vtables` named metadata. emitObjectFile turns the
    // ones that survive dead-global elimination into the module's entry in
    // the PROGRAM-WIDE vtable index (see VtableIndexPass in LlvmBackend.cpp),
    // which is what lets the runtime's guarded box operations
    // (bz_box_release_guarded) recognise a vtable NO MATTER WHICH MODULE
    // defines it. The per-module table built below lists only what THIS
    // module can name, so it cannot recognise the vtable of a class a LATER
    // module defines -- which is exactly the value a dispatched slot hands
    // back to its exporter.
    //
    // Metadata, not a global: a metadata reference does not keep a vtable
    // alive, so the unreferenced ones (and the thunks they point at) are
    // still dropped exactly as before (#10516). A declaration (an imported
    // class's vtable) is indexed by the module that defines it.
    {
        llvm::NamedMDNode* defined = nullptr;
        for (llvm::GlobalVariable* gv : allVtables_) {
            if (!gv || gv->isDeclaration()) continue;
            if (!defined)
                defined = module_->getOrInsertNamedMetadata("bz.vtables");
            defined->addOperand(llvm::MDNode::get(
                llvm_, {llvm::ConstantAsMetadata::get(gv)}));
        }
    }
    if (!vtableTableGV_) return;
    std::vector<llvm::Constant*> entries;
    for (llvm::GlobalVariable* gv : allVtables_)
        entries.push_back(llvm::ConstantExpr::getPointerCast(gv, ptrTy()));
    entries.push_back(llvm::ConstantPointerNull::get(ptrTy()));  // terminator
    auto* arrTy = llvm::ArrayType::get(ptrTy(), entries.size());
    auto* real = new llvm::GlobalVariable(
        *module_, arrTy, /*isConstant=*/true,
        llvm::GlobalValue::InternalLinkage,
        llvm::ConstantArray::get(arrTy, entries), "bz$vtable$table");
    // Both the placeholder and the real global are `ptr`-typed values (only ever
    // passed as an opaque pointer to bz_obj_is_string), so RAUW is well-typed.
    vtableTableGV_->replaceAllUsesWith(real);
    vtableTableGV_->eraseFromParent();
    vtableTableGV_ = real;
}


// fix #10219 (§28.9, §12.1, §8.6, v0.361): guard this module's box
// operations when one of its box producers is dispatched.
//
// A call whose static callee is in boxReturnMethods_ is read as a +1 box
// (isUserMethodBoxReturnCall), and every storage the result reaches -- a
// local, a reassigned local, a field, a pin, a temporary -- releases or
// retains it with `bz_box_release` / `bz_box_retain`. When the callee is
// `virtual`, the body that ran may be an override returning a CLASS reference
// (§12.1), and that operation then decrements the instance's disposed-flag
// word: "refcount over-release (box)", exit 134 (#10219; #10261 when the
// override is in a later module).
//
// Two attempts tracked "box or class" as state beside each storage and were
// refuted on a storage they had not enumerated. This keeps no state: the
// operation itself asks the operand (bz_box_release_guarded in
// src/runtime/bezel_runtime_refcounting.cpp carries the test, what counts as
// proof, and what is reported instead of skipped). And it enumerates no site:
// every use of the two runtime declarations in the module -- direct calls
// from any lowering, and any use as a function pointer -- is redirected to a
// module-internal wrapper here, after the last body has been lowered, so a
// site that is added later is covered without knowing about this.
//
// `bz$boxop$seen` is the module's memo of the vtables the guard has already
// classified (256 words, zero at start; the runtime's BZ_BOX_GUARD_SEEN).
//
// A module with no dispatched producer is left exactly as it was.
void Emitter::installGuardedBoxOps() {
    if (!dispatchedBoxProducerModule_ || !builtinDisposeFn_) return;
    auto objDesc = builtinDesc_.find("Object");
    if (objDesc == builtinDesc_.end() || !objDesc->second) return;
    auto* voidTy = llvm::Type::getVoidTy(llvm_);
    llvm::GlobalVariable* seen = nullptr;
    for (bool retain : {true, false}) {
        llvm::Function* raw =
            retain ? refs_->boxRetainFn() : refs_->boxReleaseFn();
        if (!raw || raw->use_empty()) continue;
        if (!seen) {
            auto* seenTy = llvm::ArrayType::get(i64(), 256);
            seen = new llvm::GlobalVariable(
                *module_, seenTy, /*isConstant=*/false,
                llvm::GlobalValue::InternalLinkage,
                llvm::ConstantAggregateZero::get(seenTy), "bz$boxop$seen");
        }
        llvm::Function* guarded = runtime_.declare(
            retain ? "bz_box_retain_guarded" : "bz_box_release_guarded",
            voidTy, {ptrTy(), ptrTy(), ptrTy(), ptrTy(), ptrTy()});
        auto* wrapper = llvm::Function::Create(
            raw->getFunctionType(), llvm::GlobalValue::InternalLinkage,
            retain ? "bz$boxop$retain" : "bz$boxop$release", module_.get());
        raw->replaceAllUsesWith(wrapper);
        llvm::IRBuilder<> b(llvm::BasicBlock::Create(llvm_, "entry", wrapper));
        b.CreateCall(guarded, {
            wrapper->getArg(0), vtableTablePtr(),
            llvm::ConstantExpr::getPointerCast(builtinDisposeFn_, ptrTy()),
            llvm::ConstantExpr::getPointerCast(objDesc->second, ptrTy()),
            seen});
        b.CreateRetVoid();
    }
}


// §33.3 / #1366: publish (once) a null-terminated table of the built-in
// exception vtables. bz_unhandled_exception uses it to gate the §31.4 field
// reads (message@8, CauseChain@24) to objects that actually have that layout.
llvm::Value* Emitter::builtinExcVtableTablePtr() {
    if (excVtableTableGV_) return excVtableTableGV_;
    // fix #5340 follow-up (§31.4 / §33.3 / §8.1 / §28.9, v0.315): the table is
    // the set of built-in EXCEPTION vtables, and `builtinVtable_` is no longer
    // that set — #5340 added `Object` to it (setupBuiltinObject, the root
    // class of §2.8.3), so iterating the map verbatim published `bvt$Object`
    // here as if it were an exception.
    //
    // That is a LAYOUT lie, and this table's only job is to gate §31.4 field
    // reads on objects that HAVE that layout. `bz_exc_reclaim_causechain`
    // (bezel_runtime_itable.cpp) matches obj's vtable against this table and,
    // on a hit, reads the CauseChain snapshot at BZ_EXC_CAUSE_OFFSET = 24 — a
    // §31.4 exception-instance field. A `new Object()` instance is EIGHT bytes
    // (lowerNew's `calloc(1, 8)`: the vtable pointer and nothing else — §8.1
    // gives Object no fields and no base), so that read runs 16 bytes past the
    // end of the allocation and dereferences heap garbage. MEASURED on
    // `var o := new Object(); Console.WriteLine(o.ToString());`: SIGSEGV
    // inside bz_exc_reclaim_causechain (backtrace frame #0), at the
    // `mov 0x18(%rdi),%rbx` — i.e. offset 24 — reached from #5437's
    // objectReclaim reclaim.
    //
    // `Object` is NOT exempt from disposal (§28.9's runtime-managed list is
    // exactly string / Type / boxed value types / function values), so #5437's
    // free is correct and stays; what is wrong is only this table ADVERTISING
    // an 8-byte object as carrying the §31.4 exception header. Excluding the
    // non-exception keys restores the table's meaning without touching the
    // reclaim.
    std::vector<llvm::Constant*> entries;
    for (const auto& [name, gv] : builtinVtable_) {
        // Membership in the §31.4 hierarchy, not `name != "Object"`: the
        // discriminator is "does this type HAVE the exception-instance
        // layout", so it must be read off the hierarchy that defines it.
        if (!isBuiltinExceptionName(name)) continue;
        entries.push_back(llvm::ConstantExpr::getPointerCast(gv, ptrTy()));
    }
    entries.push_back(llvm::ConstantPointerNull::get(ptrTy()));  // terminator
    auto* arrTy = llvm::ArrayType::get(ptrTy(), entries.size());
    excVtableTableGV_ = new llvm::GlobalVariable(
        *module_, arrTy, /*isConstant=*/true,
        llvm::GlobalValue::InternalLinkage,
        llvm::ConstantArray::get(arrTy, entries), "bz$exc$vtable$table");
    return excVtableTableGV_;
}

// §31.4/#2989/#2979: the null-terminated table of built-in exception TYPE
// DESCRIPTORS (btd$<name>), parallel to builtinExcVtableTablePtr's vtable
// table and over the same name set (builtinVtable_'s keys). The runtime's
// bz_exc_reclaim_causechain walks a USER exception subclass's descriptor chain
// (vtable[0] = td$<C>) against this table to recognize it as header-bearing
// when its vt$<C> vtable is absent from the vtable table — the same ancestor
// list setupBuiltinExceptions appends (builtinChainOf) and emitIsA walks for
// `o is Exception`. btd$<name> is LinkOnceODR (one canonical address per type
// across modules), so descriptor-POINTER equality is stable cross-module.
llvm::Value* Emitter::builtinExcDescTablePtr() {
    if (excDescTableGV_) return excDescTableGV_;
    std::vector<llvm::Constant*> entries;
    for (const auto& [name, gv] : builtinVtable_) {
        // Same §31.4-layout gate as builtinExcVtableTablePtr above, and for the
        // same reason: `Object`'s descriptor `btd$Object` is not an EXCEPTION
        // descriptor. It matters independently of the vtable table, because
        // bz_exc_reclaim_causechain falls back to THIS table when the vtable
        // misses — it walks obj's vtable[0] descriptor chain against these
        // entries to recognise a user exception subclass (§31.4 / #2989). An
        // `Object` instance reaching that walk would match on `btd$Object` and
        // read the same out-of-bounds offset-24 field.
        if (!isBuiltinExceptionName(name)) continue;
        auto it = builtinDesc_.find(name);
        if (it != builtinDesc_.end())
            entries.push_back(llvm::ConstantExpr::getPointerCast(it->second,
                                                                 ptrTy()));
    }
    entries.push_back(llvm::ConstantPointerNull::get(ptrTy()));  // terminator
    auto* arrTy = llvm::ArrayType::get(ptrTy(), entries.size());
    excDescTableGV_ = new llvm::GlobalVariable(
        *module_, arrTy, /*isConstant=*/true,
        llvm::GlobalValue::InternalLinkage,
        llvm::ConstantArray::get(arrTy, entries), "bz$exc$desc$table");
    return excDescTableGV_;
}


// §4.16 / §8.6 (#970): synthesize (or return cached) the box vtable for a span
// boxed into IReadOnlySpan<T>. `elemTy` is the concrete LLVM element type
// (i32 for int, ptr for string/class, i64 for long, etc.).
//
// Box layout (inherited from §8.6 record boxing):
//   { vtable*, i64 rc, bz.arrayspan{ptr,i32,i32} }
//   GEP(box, 2) → bz.arrayspan slot.
//
// Itable slot order (must match declareVtables Pass 0 for IReadOnlySpan):
//   [0] IndexOf       (ptr box, elemTy item) → i32
//   [1] Contains      (ptr box, elemTy item) → i1
//   [2] SequenceEqual (ptr box, ptr other)   → i1
//   [3] Length getter (ptr box) → i32
//   [4] IsEmpty getter (ptr box) → i1
//   [5] Indexer getter (ptr box, i32 i) → elemTy
//
// Each thunk loads the bz.arrayspan from `box+16`, extracts src/start/len.
// `src` is a bz_array_t* (NOT a raw element pointer). For element access,
// obtain the raw element buffer through the runtime accessor
// `bz_array_ptr_at(src, 0, 1)`, then GEP into that buffer. Never read a
// bz_array_t field at a fixed offset: since fix #6776 (§8.2, v0.340) the
// header is {vtable@0, type_desc@8, data@16, count@24, capacity@32, ...}
// (96 B), and word 0 is the runtime type tag, not `data`. Length/IsEmpty use
// `len` directly from the span struct (pre-computed by AsReadOnlySpan/AsSpan).
llvm::GlobalVariable* Emitter::ensureSpanBoxVtable(llvm::Type* elemTy,
                                                   std::string_view head) {
    const auto key = std::make_pair(elemTy, std::string(head));
    auto cached = spanBoxVtables_.find(key);
    if (cached != spanBoxVtables_.end()) return cached->second;

    // Locate the IReadOnlySpan TypeSymbol and its descriptor.
    sema::TypeSymbol* irsSym = ctx_.builtinInterfaceSym("IReadOnlySpan");
    auto descIt = irsSym ? descArray_.find(irsSym) : descArray_.end();
    if (!irsSym || descIt == descArray_.end()) {
        spanBoxVtables_[key] = nullptr;
        return nullptr;
    }
    llvm::GlobalVariable* irsDesc = descIt->second;

    auto* spanSt = runtimeTypes_.arraySpanStructType();  // {ptr, i32, i32}

    // Helper: build a standalone function body. Receives a builder already
    // positioned at the entry BB. Returns {src, start, len} from box arg 0.
    // `tb` is the builder; `boxArg` is the first arg (the box ptr).
    auto loadSpan = [&](llvm::IRBuilder<>& tb,
                        llvm::Value* boxArg) -> std::tuple<llvm::Value*,
                                                           llvm::Value*,
                                                           llvm::Value*> {
        // GEP past vtable*/rc to the span struct slot (offset = 2 pointers = 16B).
        llvm::Value* spanPtr = tb.CreateGEP(
            ptrTy(), boxArg, {llvm::ConstantInt::get(i32(), 2)}, "span.ptr");
        llvm::Value* spanVal = tb.CreateLoad(spanSt, spanPtr, "span");
        llvm::Value* src   = tb.CreateExtractValue(spanVal, {0u}, "src");
        llvm::Value* start = tb.CreateExtractValue(spanVal, {1u}, "start");
        llvm::Value* len   = tb.CreateExtractValue(spanVal, {2u}, "len");
        return {src, start, len};
    };

    // Helper: build an element-comparison predicate. For pointer elements
    // (class/interface/string) compare as pointers; for integers compare as
    // integers. Returns an i1.
    auto elemEq = [&](llvm::IRBuilder<>& tb,
                      llvm::Value* a, llvm::Value* b) -> llvm::Value* {
        if (elemTy->isPointerTy())
            return tb.CreateICmpEQ(a, b, "eq");
        return tb.CreateICmpEQ(a, b, "eq");
    };

    // --- [0] IndexOf(ptr box, elemTy item) → i32 ---
    // Linear scan: return k where src[start+k] == item, else -1.
    // src is bz_array_t*; its element buffer (`data`, behind the #6776 type
    // tag) is obtained once at entry through `bz_array_ptr_at`.
    llvm::Function* indexOfFn;
    {
        auto* fnTy = llvm::FunctionType::get(i32(), {ptrTy(), elemTy}, false);
        indexOfFn = llvm::Function::Create(fnTy, llvm::Function::InternalLinkage,
                                           "bzspan$IndexOf", module_.get());
        auto ai = indexOfFn->arg_begin();
        llvm::Value* boxArg  = &*ai++;
        llvm::Value* itemArg = &*ai;

        auto* entryBB   = llvm::BasicBlock::Create(llvm_, "entry",   indexOfFn);
        auto* loopBB    = llvm::BasicBlock::Create(llvm_, "loop",    indexOfFn);
        auto* bodyBB    = llvm::BasicBlock::Create(llvm_, "body",    indexOfFn);
        auto* contBB    = llvm::BasicBlock::Create(llvm_, "cont",    indexOfFn);
        auto* foundBB   = llvm::BasicBlock::Create(llvm_, "found",   indexOfFn);
        auto* notFndBB  = llvm::BasicBlock::Create(llvm_, "notfnd",  indexOfFn);

        llvm::IRBuilder<> tb(entryBB);
        auto [src, start, len] = loadSpan(tb, boxArg);
        // src = bz_array_t*; data = src->data. fix #6776 (§8.2, v0.340): the
        // header opens with its vtable and descriptor words, so `data` is read
        // through the runtime accessor, not at offset 0.
        llvm::Value* data = tb.CreateCall(
            runtime_.declare("bz_array_ptr_at", ptrTy(), {ptrTy(), i64(), i64()}),
            {src, tb.getInt64(0), tb.getInt64(1)}, "data");
        tb.CreateBr(loopBB);

        tb.SetInsertPoint(loopBB);
        auto* kPhi = tb.CreatePHI(i32(), 2, "k");
        kPhi->addIncoming(tb.getInt32(0), entryBB);
        llvm::Value* inRange = tb.CreateICmpULT(kPhi, len, "inrange");
        tb.CreateCondBr(inRange, bodyBB, notFndBB);

        tb.SetInsertPoint(bodyBB);
        llvm::Value* offset = tb.CreateAdd(start, kPhi, "off");
        llvm::Value* ptr    = tb.CreateGEP(elemTy, data, {offset}, "ep");
        llvm::Value* val    = tb.CreateLoad(elemTy, ptr, "v");
        llvm::Value* match  = elemEq(tb, val, itemArg);
        tb.CreateCondBr(match, foundBB, contBB);

        tb.SetInsertPoint(contBB);
        llvm::Value* k1 = tb.CreateAdd(kPhi, tb.getInt32(1), "k1");
        kPhi->addIncoming(k1, contBB);
        tb.CreateBr(loopBB);

        tb.SetInsertPoint(foundBB);
        tb.CreateRet(kPhi);

        tb.SetInsertPoint(notFndBB);
        tb.CreateRet(llvm::ConstantInt::get(i32(), -1));
    }

    // --- [1] Contains(ptr box, elemTy item) → i1 ---
    llvm::Function* containsFn;
    {
        auto* fnTy = llvm::FunctionType::get(i1(), {ptrTy(), elemTy}, false);
        containsFn = llvm::Function::Create(fnTy, llvm::Function::InternalLinkage,
                                            "bzspan$Contains", module_.get());
        auto ai = containsFn->arg_begin();
        llvm::Value* boxArg  = &*ai++;
        llvm::Value* itemArg = &*ai;
        auto* bb = llvm::BasicBlock::Create(llvm_, "entry", containsFn);
        llvm::IRBuilder<> tb(bb);
        // call IndexOf: result != -1
        auto* ioFnTy = indexOfFn->getFunctionType();
        llvm::Value* idx = tb.CreateCall(ioFnTy, indexOfFn, {boxArg, itemArg},
                                         "idx");
        llvm::Value* found = tb.CreateICmpNE(idx,
            llvm::ConstantInt::get(i32(), -1), "found");
        tb.CreateRet(found);
    }

    // --- [2] SequenceEqual(ptr box, ptr other_box) → i1 ---
    // Caller passes `other` as a ptr (IReadOnlySpan<T> box); needsConcrete
    // reconciles the i32-erased itable signature at dispatch time.
    llvm::Function* seqEqFn;
    {
        auto* fnTy = llvm::FunctionType::get(i1(), {ptrTy(), ptrTy()}, false);
        seqEqFn = llvm::Function::Create(fnTy, llvm::Function::InternalLinkage,
                                         "bzspan$SequenceEqual", module_.get());
        auto ai = seqEqFn->arg_begin();
        llvm::Value* selfBox  = &*ai++;
        llvm::Value* otherBox = &*ai;

        auto* entryBB  = llvm::BasicBlock::Create(llvm_, "entry",  seqEqFn);
        auto* loopBB   = llvm::BasicBlock::Create(llvm_, "loop",   seqEqFn);
        auto* bodyBB   = llvm::BasicBlock::Create(llvm_, "body",   seqEqFn);
        auto* trueBB   = llvm::BasicBlock::Create(llvm_, "ret1",   seqEqFn);
        auto* falseBB  = llvm::BasicBlock::Create(llvm_, "ret0",   seqEqFn);

        llvm::IRBuilder<> tb(entryBB);
        auto [sSrc, sStart, sLen] = loadSpan(tb, selfBox);
        auto [oSrc, oStart, oLen] = loadSpan(tb, otherBox);
        // src = bz_array_t*; data = src->data. fix #6776 (§8.2, v0.340): the
        // header opens with its vtable and descriptor words, so `data` is read
        // through the runtime accessor, as in IndexOf above and the indexer
        // below. A raw word-0 load here returned the two arrays' (identical)
        // `bz_array_vtable` words, and every equal-length pair compared EQUAL
        // (stdlib §4.15: equal length AND equal slots at every position).
        auto* ptrAtFn = runtime_.declare("bz_array_ptr_at", ptrTy(), {ptrTy(), i64(), i64()});
        llvm::Value* sData = tb.CreateCall(
            ptrAtFn, {sSrc, tb.getInt64(0), tb.getInt64(1)}, "sdata");
        llvm::Value* oData = tb.CreateCall(
            ptrAtFn, {oSrc, tb.getInt64(0), tb.getInt64(1)}, "odata");
        llvm::Value* lenEq = tb.CreateICmpEQ(sLen, oLen, "leneq");
        tb.CreateCondBr(lenEq, loopBB, falseBB);

        tb.SetInsertPoint(loopBB);
        auto* kPhi = tb.CreatePHI(i32(), 2, "k");
        kPhi->addIncoming(tb.getInt32(0), entryBB);
        llvm::Value* inRange = tb.CreateICmpULT(kPhi, sLen, "inrange");
        tb.CreateCondBr(inRange, bodyBB, trueBB);

        tb.SetInsertPoint(bodyBB);
        llvm::Value* sOff = tb.CreateAdd(sStart, kPhi, "soff");
        llvm::Value* oOff = tb.CreateAdd(oStart, kPhi, "ooff");
        llvm::Value* sEp  = tb.CreateGEP(elemTy, sData, {sOff}, "sep");
        llvm::Value* oEp  = tb.CreateGEP(elemTy, oData, {oOff}, "oep");
        llvm::Value* sV   = tb.CreateLoad(elemTy, sEp, "sv");
        llvm::Value* oV   = tb.CreateLoad(elemTy, oEp, "ov");
        llvm::Value* same = elemEq(tb, sV, oV);
        llvm::Value* k1   = tb.CreateAdd(kPhi, tb.getInt32(1), "k1");
        kPhi->addIncoming(k1, bodyBB);  // loop back when same
        tb.CreateCondBr(same, loopBB, falseBB);

        tb.SetInsertPoint(trueBB);
        tb.CreateRet(llvm::ConstantInt::get(i1(), 1));

        tb.SetInsertPoint(falseBB);
        tb.CreateRet(llvm::ConstantInt::get(i1(), 0));
    }

    // --- [3] Length getter (ptr box) → i32 ---
    llvm::Function* lenGetFn;
    {
        auto* fnTy = llvm::FunctionType::get(i32(), {ptrTy()}, false);
        lenGetFn = llvm::Function::Create(fnTy, llvm::Function::InternalLinkage,
                                          "bzspan$getLength", module_.get());
        auto ai = lenGetFn->arg_begin();
        llvm::Value* boxArg = &*ai;
        auto* bb = llvm::BasicBlock::Create(llvm_, "entry", lenGetFn);
        llvm::IRBuilder<> tb(bb);
        auto [src, start, len] = loadSpan(tb, boxArg);
        (void)src; (void)start;
        tb.CreateRet(len);
    }

    // --- [4] IsEmpty getter (ptr box) → i1 ---
    llvm::Function* isEmptyFn;
    {
        auto* fnTy = llvm::FunctionType::get(i1(), {ptrTy()}, false);
        isEmptyFn = llvm::Function::Create(fnTy, llvm::Function::InternalLinkage,
                                           "bzspan$getIsEmpty", module_.get());
        auto ai = isEmptyFn->arg_begin();
        llvm::Value* boxArg = &*ai;
        auto* bb = llvm::BasicBlock::Create(llvm_, "entry", isEmptyFn);
        llvm::IRBuilder<> tb(bb);
        auto [src, start, len] = loadSpan(tb, boxArg);
        (void)src; (void)start;
        llvm::Value* empty = tb.CreateICmpEQ(len, tb.getInt32(0), "empty");
        tb.CreateRet(empty);
    }

    // --- [5] Indexer getter (ptr box, i32 i) → elemTy ---
    // src = bz_array_t*; obtain its element buffer (`data`, behind the #6776
    // type tag) through `bz_array_ptr_at`, then GEP into it.
    llvm::Function* idxGetFn;
    {
        auto* fnTy = llvm::FunctionType::get(elemTy, {ptrTy(), i32()}, false);
        idxGetFn = llvm::Function::Create(fnTy, llvm::Function::InternalLinkage,
                                          "bzspan$getAt", module_.get());
        auto ai = idxGetFn->arg_begin();
        llvm::Value* boxArg = &*ai++;
        llvm::Value* idxArg = &*ai;
        auto* bb = llvm::BasicBlock::Create(llvm_, "entry", idxGetFn);
        llvm::IRBuilder<> tb(bb);
        auto [src, start, len] = loadSpan(tb, boxArg);
        (void)len;
        // fix #6776 (§8.2, v0.340): `data` through the accessor, as above.
        llvm::Value* data   = tb.CreateCall(
            runtime_.declare("bz_array_ptr_at", ptrTy(), {ptrTy(), i64(), i64()}),
            {src, tb.getInt64(0), tb.getInt64(1)}, "data");
        llvm::Value* offset = tb.CreateAdd(start, idxArg, "off");
        llvm::Value* ep     = tb.CreateGEP(elemTy, data, {offset}, "ep");
        llvm::Value* val    = tb.CreateLoad(elemTy, ep, "v");
        tb.CreateRet(val);
    }

    // --- ToString (vtable slot 3, NOT an itable entry) -------------------------
    // fix #2661 (spec §8.5 / §8.6, v0.252): slot 3 was left NULL here, so
    // `s.ToString()` on an `IReadOnlySpan<T>` receiver loaded a null function
    // pointer out of the box vtable and jumped through it — #2311's measured
    // SIGSEGV, ASan reporting "pc points to the zero page", on the receiver
    // shape §8.6 calls canonical ("The canonical sanctioned use is passing a
    // span to a parameter of type `IReadOnlySpan<TElement>`"). #2311's holding
    // position was a sema deferral diagnostic; the ruling on #2661 makes the
    // §8.5 positional-record default the answer, so the slot gets a real thunk.
    //
    // The payload is the `bz.arrayspan` two words into the box (box+16), the
    // same offset every other function above reads through `loadSpan`. The
    // rendering is the SHARED `emitSpanToString`, so the boxed spelling and the
    // unboxed `sp.ToString()` cannot disagree — §8.6's boxed dispatch is the
    // same member. The vtable is keyed by (elemTy, head) since this fix, so the
    // head rendered here is the head of the span that was actually boxed.
    llvm::Function* toStringFn;
    {
        auto* fnTy = llvm::FunctionType::get(ptrTy(), {ptrTy()}, false);
        toStringFn = llvm::Function::Create(
            fnTy, llvm::Function::InternalLinkage,
            "bzspan$ToString$" + std::string(head), module_.get());
        auto* entry = llvm::BasicBlock::Create(llvm_, "entry", toStringFn);
        ThunkScope scope(currentFn_, builder_, toStringFn, entry);
        ThunkUnwindIsolation unwindIso(*this);  // fix-forward #8142
        llvm::Value* spanPtr = builder_.CreateGEP(
            ptrTy(), toStringFn->getArg(0),
            {llvm::ConstantInt::get(i32(), 2)}, "span.ptr");
        llvm::Value* spanVal =
            builder_.CreateLoad(spanSt, spanPtr, "span");
        llvm::Value* rendered = emitSpanToString(spanVal, head);
        builder_.CreateRet(rendered ? rendered
                                    : lowerStringLiteral("\"\"", false));
    }

    // --- Build itable [IndexOf, Contains, SequenceEqual, Length, IsEmpty, Indexer] ---
    std::vector<llvm::Constant*> itabElems = {
        indexOfFn, containsFn, seqEqFn, lenGetFn, isEmptyFn, idxGetFn
    };
    auto* itabArrTy = llvm::ArrayType::get(ptrTy(), itabElems.size());
    auto* itabGV = new llvm::GlobalVariable(
        *module_, itabArrTy, /*isConstant=*/true,
        llvm::GlobalValue::InternalLinkage,
        llvm::ConstantArray::get(itabArrTy, itabElems),
        "itab$spanbox$irs");

    // --- Build itmap: [td$IReadOnlySpan, itab, null] ---
    std::vector<llvm::Constant*> itmapElems = {
        llvm::cast<llvm::Constant>(irsDesc),
        llvm::ConstantExpr::getPointerCast(itabGV, ptrTy()),
        llvm::ConstantPointerNull::get(ptrTy())
    };
    auto* itmapArrTy = llvm::ArrayType::get(ptrTy(), itmapElems.size());
    auto* itmapGV = new llvm::GlobalVariable(
        *module_, itmapArrTy, /*isConstant=*/true,
        llvm::GlobalValue::InternalLinkage,
        llvm::ConstantArray::get(itmapArrTy, itmapElems),
        "itmap$spanbox");

    // --- Build a minimal span-box descriptor: [self, null] ---
    // fix #3358 (§2.8.3 rule 4, §8.6, v0.240): `btd$spanbox` is the head of
    // every Span-typed box's descriptor chain. Without LinkOnceODR each
    // module's `btd$spanbox` is at a distinct InternalLinkage address; a
    // value a DEPENDENCY boxed carries the dependency's `btd$spanbox` in its
    // vtable[0], but the consumer compares against its OWN `btd$spanbox`
    // (different address) and the descriptor-chain walk in `emitIsA` silently
    // fails even when the discriminator's vtable-table entry is correct (the
    // 'string' mis-fire is the FIRST failure, but without LinkOnceODR the
    // second-stage `emitIsA` walk is also broken). LinkOnceODR unifies the
    // address across modules — the #2301 `ptd$<nm>` precedent.
    auto* descArrTy = llvm::ArrayType::get(ptrTy(), 2);
    auto* boxDesc = new llvm::GlobalVariable(
        *module_, descArrTy, /*isConstant=*/true,
        llvm::GlobalValue::LinkOnceODRLinkage, nullptr, "btd$spanbox");
    boxDesc->setInitializer(llvm::ConstantArray::get(
        descArrTy, {boxDesc, llvm::ConstantPointerNull::get(ptrTy())}));

    // --- Build box vtable ---
    std::vector<llvm::Constant*> vtElems(kBoxVTableSlots,
                                          llvm::ConstantPointerNull::get(ptrTy()));
    vtElems[0] = boxDesc;
    vtElems[1] = llvm::ConstantExpr::getPointerCast(itmapGV, ptrTy());
    if (builtinDisposeFn_) vtElems[2] = builtinDisposeFn_;
    vtElems[kToStringSlot]    = toStringFn;   // fix #2661 — was NULL (#2311 SEGV)
    vtElems[kEqualsSlot]      = boxDefaultEqualsThunk();
    vtElems[kGetHashCodeSlot] = boxDefaultHashCodeThunk();
    auto* vtArrTy = llvm::ArrayType::get(ptrTy(), vtElems.size());
    // fix #3358 (§2.8.3 rule 4, §8.6, v0.240): the SPAN analogue of #2797's
    // `bvt$box$<R>` fix. The span-box vtable `bvt$spanbox$<head>` was
    // InternalLinkage — each module's mint sat at a private address that no
    // other artifact could reference, so the consumer's `bz$vtable$table`
    // contained no entry for the dependency's span-box vtable and the
    // discriminator's "not in table ⇒ string" premise mis-fired for every
    // Span value arriving across a module boundary.
    //
    // The fix: ExternalLinkage + module-QUALIFIED name (mirroring #1488's
    // class-vtable mangling + #2797's `bvt$box$<M>.<R>`). The qualified name
    // carries the exporter identity and lets the consumer declare the
    // exporter's vtable in its own `bz$vtable$table` without colliding with
    // two modules' same-named Span records (§2.8.3 rule 3).
    //
    // The exporter's own name comes from `ctx_.module()` (a ModuleSymbol
    // populated by SymbolCollection from the SourceFile's ModuleDecl); the
    // ModuleSymbol's `name` is the dotted full name (`System.Collections.Generic`),
    // matching the `ts->moduleName` field used by `mangledTypeName`.
    std::string ownModName;
    if (auto* mdecl = dynamic_cast<const ast::ModuleDecl*>(ctx_.module()->decl)) {
        if (mdecl->name && !mdecl->name->parts.empty()) {
            for (std::size_t i = 0; i < mdecl->name->parts.size(); ++i) {
                if (i) ownModName += '.';
                ownModName += std::string(mdecl->name->parts[i]);
            }
        }
    }
    if (ownModName.empty()) ownModName = std::string(ctx_.module()->name);
    std::string spanBoxVtName =
        "bvt$spanbox$" + ownModName + "." + std::string(head);
    auto* vtGV = new llvm::GlobalVariable(
        *module_, vtArrTy, /*isConstant=*/true,
        llvm::GlobalValue::ExternalLinkage,
        llvm::ConstantArray::get(vtArrTy, vtElems),
        spanBoxVtName);
    allVtables_.push_back(vtGV);

    spanBoxVtables_[key] = vtGV;
    return vtGV;
}


// fix #2804 (§8.6 "Boxing of inline arrays" / §15.1, v0.240): the ONE predicate
// deciding whether a `[N]T` value has a runtime box identity.
//
// §8.6 states the rule and names its only exception:
//   "Non-owning inline arrays (`[N]T` and `[N]T?`) are ordinary value types and
//    box per the general rule."
//   "Move-only value types — owning inline arrays (`[N owned]T` and
//    `[N owned]T?`) and owning-classified choices — cannot be boxed."
//
// isBoxableValueType, boxVtableFor and boxDescriptorFor all route here rather
// than each re-deriving the condition — the #2793 lesson, where three
// hand-maintained lists had to agree and one name fell out of all three. The
// alignment is load-bearing rather than tidy: the §28.9 box-release machinery
// (isBoxFieldLvalue / collectBoxStorageFields / isPlusOneBoxProducer) fires on
// isBoxableValueType, so a type this predicate admitted but the minter could
// not build would have its RAW array bytes handed to bz_box_release — the
// #2796 SIGSEGV shape.
bool Emitter::inlineArrayBoxable(const sema::TypeRef* rt) {
    if (!rt || rt->kind != sema::TypeRef::Kind::InlineArray) return false;
    if (rt->arrayOwned) return false;                 // move-only (§8.6/§15.3)
    // §15.1: "The size N is part of the type. `[3]int` and `[4]int` are
    // distinct types that do not interconvert." An UNFOLDED size
    // (arraySizeValue < 0 — a size sema could not evaluate) carries no
    // distinguishing runtime tag, so a descriptor keyed on it would collapse
    // the two onto ONE identity: the #2001 type-confusion class (the object has
    // the small layout, an `as` would admit the large one). Leave such a value
    // unboxed; #2775's guard then reports the dropped test rather than letting
    // it read silently false.
    if (rt->arraySizeValue <= 0) return false;
    // Same reasoning one level down, using the predicate the per-monomorphization
    // descriptor factory already applies to a type argument: a `[3]T` under an
    // unsubstituted type parameter, or an element of runtime-erased function
    // type (#2012), is not distinguishable from its siblings.
    if (!type_identity::descTypeArgConcrete(rt->arrayElement)) return false;
    // Finally the type must actually LOWER to `[N x elem]`: lowerTypeRef needs
    // the AST size node, so a metadata-reconstructed ref carrying a folded size
    // but no `arraySize` lowers to a bare i32 and has no array payload to box.
    llvm::Type* lt = lowerTypeRef(rt);
    return lt && lt->isArrayTy();
}


// §8.5 (v0.240): the source spelling of a type. §8.5's inline-array row makes
// exactly this the boxed value's ToString: "For inline arrays (all forms,
// including move-only `[N owned]…` arrays …) and for the unit type: the type's
// name — `"[3]int"`-style for an inline array … (element-listing output is
// deliberately not synthesized — an inline array's elements may be class-typed
// borrows whose formatting is not the container's business)."
std::string Emitter::inlineArrayTypeSpelling(const sema::TypeRef* rt) {
    if (!rt) return "?";
    using K = sema::TypeRef::Kind;
    using P = sema::PrimitiveType;
    std::string s;
    switch (rt->kind) {
        case K::InlineArray:
            s = "[";
            s += rt->arraySizeValue >= 0 ? std::to_string(rt->arraySizeValue)
                                         : std::string("N");
            if (rt->arrayOwned) s += " owned";
            s += "]";
            s += inlineArrayTypeSpelling(rt->arrayElement);
            break;
        case K::Primitive:
            // Deliberately without a `default:` so a new sema::PrimitiveType
            // enumerator is a -Wswitch diagnostic here, not a silent "?".
            switch (rt->primitive) {
                case P::Bool:    s = "bool";    break;
                case P::Char:    s = "char";    break;
                case P::String:  s = "string";  break;
                case P::Byte:    s = "byte";    break;
                case P::SByte:   s = "sbyte";   break;
                case P::Short:   s = "short";   break;
                case P::UShort:  s = "ushort";  break;
                case P::Int:     s = "int";     break;
                case P::UInt:    s = "uint";    break;
                case P::Long:    s = "long";    break;
                case P::ULong:   s = "ulong";   break;
                case P::Float:   s = "float";   break;
                case P::Double:  s = "double";  break;
                case P::Decimal: s = "decimal"; break;
                case P::Object:  s = "Object";  break;
                case P::None:    s = "?";       break;
            }
            break;
        case K::Named:
            // fix #7794 (§8.5 v0.355; stdlib §2.13 rule 4): an element is
            // rendered in its FullName form, module-qualified like a bare class
            // or enum default, and a generic instantiation recurses into its
            // arguments. Keyword primitives never reach this arm. Nullability is
            // appended below, once, for every kind.
            s = spec85TypeRefQualifiedName(rt);
            if (s.empty()) s = "?";
            break;
        case K::Unit:
            s = "()";
            break;
        case K::Function:
            s = "function";
            break;
        case K::Error:
            s = "?";
            break;
    }
    // §15.1 parses `[3]int?` greedily as "inline array of `int?`", so the `?`
    // belongs to the ELEMENT spelling — which is where this lands, because the
    // inline-array arm above recurses into arrayElement before this runs.
    if (rt->nullable) s += "?";
    return s;
}


// fix #2804 (§8.6 "Boxing of inline arrays", v0.240): mint (or return the
// cached) box descriptor + box vtable for a boxable `[N]T`.
//
// Every other boxable kind is keyed by a stable NAME (primBoxName for the
// primitives, valueBuiltinBoxName for the value-builtins, the TypeSymbol* for
// records/enums). An inline array has none: §15.1 makes the size part of the
// type, so `[3]int` and `[4]int` — and `[3]int` and `[3]string` — must not
// share an identity. The key is therefore the STRUCTURAL identity key
// (typeRefIdentityKey → appendDescKey), which already encodes ownedness, the
// folded size and the element type for exactly this reason (#2001).
//
// LINKAGE: InternalLinkage, matching the span box (`btd$spanbox`) and the
// value-builtin fallback — deliberately NOT the LinkOnceODR the primitives use.
// A LinkOnceODR global merges by NAME at link time, and the readable name here
// is a lossy mangle of the type; two distinct inline-array types whose mangles
// collided would then become ONE runtime identity, which is the very confusion
// this keying exists to prevent. Cross-artifact box identity is separately
// broken for every boxable kind (#2301/#2797) and is not made worse here.
llvm::GlobalVariable* Emitter::ensureInlineArrayBoxVtable(
        const sema::TypeRef* rt) {
    if (!inlineArrayBoxable(rt)) return nullptr;
    const std::string key = type_identity::typeRefIdentityKey(rt);
    auto cached = inlineArrayBoxVtable_.find(key);
    if (cached != inlineArrayBoxVtable_.end()) return cached->second;

    auto* arrTy = llvm::cast<llvm::ArrayType>(lowerTypeRef(rt));
    const std::string spelling = inlineArrayTypeSpelling(rt);
    // A readable, LLVM-legal suffix for the globals (cosmetic — the identity is
    // `key`, and LLVM uniquifies these Internal names on collision).
    std::string sfx;
    for (char c : spelling)
        sfx += (std::isalnum(static_cast<unsigned char>(c)) ? c : '_');

    // The descriptor chain: `[self, null]`. An inline array has no base types
    // and implements no interfaces (§15.1.2), so `o is [3]int` matches exactly
    // this one element and nothing else.
    auto* descTy = llvm::ArrayType::get(ptrTy(), 2);
    auto* desc = new llvm::GlobalVariable(
        *module_, descTy, /*isConstant=*/true,
        llvm::GlobalValue::InternalLinkage, nullptr, "btd$iabox$" + sfx);
    desc->setInitializer(llvm::ConstantArray::get(
        descTy, {desc, llvm::ConstantPointerNull::get(ptrTy())}));
    inlineArrayBoxDesc_[key] = desc;

    // --- ToString: §8.5's "the type's name" -------------------------------
    llvm::Function* toStrFn;
    {
        auto* fnTy = llvm::FunctionType::get(ptrTy(), {ptrTy()},
                                             /*isVarArg=*/false);
        toStrFn = llvm::Function::Create(fnTy, llvm::Function::InternalLinkage,
                                         "bz$iatostr$" + sfx, module_.get());
        auto* entry = llvm::BasicBlock::Create(llvm_, "entry", toStrFn);
        ThunkScope scope(currentFn_, builder_, toStrFn, entry);
        ThunkUnwindIsolation unwindIso(*this);  // fix-forward #8142
        builder_.CreateRet(lowerStringLiteral("\"" + spelling + "\"", false));
    }

    // --- Equals: §8.3's inline-array row ----------------------------------
    // "Inline array `[N]T`, `[N]T?` | Element-by-element value equality
    //  (§15.1.2)". Guard first that `other` is a box of the SAME inline-array
    // type (same vtable[0] descriptor — which, being keyed structurally, is
    // false for `[4]int` and for `[3]string`), then run the SAME walker the
    // statically-typed `=` uses (emitInlineArrayEquality, reached from
    // emitValueEquality), so the boxed and unboxed answers cannot disagree.
    llvm::Function* eqFn;
    {
        auto* fnTy = llvm::FunctionType::get(i1(), {ptrTy(), ptrTy()},
                                             /*isVarArg=*/false);
        eqFn = llvm::Function::Create(fnTy, llvm::Function::InternalLinkage,
                                      "bz$iaeq$" + sfx, module_.get());
        auto* entry = llvm::BasicBlock::Create(llvm_, "entry", eqFn);
        ThunkScope scope(currentFn_, builder_, eqFn, entry);
        ThunkUnwindIsolation unwindIso(*this);  // fix-forward #8142
        llvm::Value* self  = eqFn->getArg(0);
        llvm::Value* other = eqFn->getArg(1);
        auto* nullP = llvm::ConstantPointerNull::get(ptrTy());
        auto* notNullBB = llvm::BasicBlock::Create(llvm_, "iaeq.nonnull", eqFn);
        auto* checkBB   = llvm::BasicBlock::Create(llvm_, "iaeq.check",   eqFn);
        auto* endBB     = llvm::BasicBlock::Create(llvm_, "iaeq.end",     eqFn);
        builder_.CreateCondBr(
            builder_.CreateICmpEQ(other, nullP), endBB, notNullBB);

        builder_.SetInsertPoint(notNullBB);
        // ⚠ fix #2980 (spec §8.3, the bz$uniteq defect class): ONE load each —
        // compare word 0 of `other` against word 0 of `self`. Pre-fix this
        // loaded word 0 of `other` as a vtable and then DEREFERENCED IT to
        // read vtable[0] (the descriptor) — a global-buffer-overflow under ASan
        // when `other` is a `%bz.string` (whose word 0 is the char-data pointer,
        // not a vtable). `Equals` per §8.3 dispatches through lowerObjectEquals,
        // which sends a non-string, non-null `other` of ANY Object kind here
        // (confirmed via IR: `bz$iaeq$_3_int` is the indirect callee at the
        // vtable Equals slot). Comparing the loaded vtable pointers is exactly
        // as discriminating as comparing the descriptors: `self`'s word 0 IS
        // this inline-array type's box vtable, and a matching `other` carries
        // the same vtable. Same one-load fix bz$uniteq already took.
        llvm::Value* otherVtbl =
            builder_.CreateLoad(ptrTy(), other, "iaeq.ovtbl");
        llvm::Value* selfVtbl =
            builder_.CreateLoad(ptrTy(), self, "iaeq.svtbl");
        builder_.CreateCondBr(
            builder_.CreateICmpEQ(otherVtbl, selfVtbl), checkBB, endBB);

        builder_.SetInsertPoint(checkBB);
        llvm::Value* selfPay = builder_.CreateGEP(
            ptrTy(), self,  {builder_.getInt32(2)}, "iaeq.spay");
        llvm::Value* otherPay = builder_.CreateGEP(
            ptrTy(), other, {builder_.getInt32(2)}, "iaeq.opay");
        llvm::Value* sv = builder_.CreateLoad(arrTy, selfPay,  "iaeq.sv");
        llvm::Value* ov = builder_.CreateLoad(arrTy, otherPay, "iaeq.ov");
        llvm::Value* eq =
            emitInlineArrayEquality(sv, ov, arrTy, rt->arrayElement);
        llvm::BasicBlock* checkEnd = builder_.GetInsertBlock();
        builder_.CreateBr(endBB);

        builder_.SetInsertPoint(endBB);
        auto* phi = builder_.CreatePHI(i1(), 3, "iaeq.res");
        phi->addIncoming(builder_.getFalse(), entry);      // other was null
        phi->addIncoming(builder_.getFalse(), notNullBB);  // descriptor mismatch
        phi->addIncoming(eq, checkEnd);                    // element-wise result
        builder_.CreateRet(phi);
    }

    // --- GetHashCode: §8.3's "Hash combining element hashes in slot order" --
    // emitValueHashCode's inline-array arm IS that fold (h = h*31 + elemHash,
    // slot order), and it is the same one the statically-typed hash uses — so
    // §8.3's invariant "if a.Equals(b) then a.GetHashCode() = b.GetHashCode()"
    // holds by construction against the Equals thunk above.
    llvm::Function* hashFn;
    {
        auto* fnTy = llvm::FunctionType::get(i32(), {ptrTy()},
                                             /*isVarArg=*/false);
        hashFn = llvm::Function::Create(fnTy, llvm::Function::InternalLinkage,
                                        "bz$iahash$" + sfx, module_.get());
        auto* entry = llvm::BasicBlock::Create(llvm_, "entry", hashFn);
        ThunkScope scope(currentFn_, builder_, hashFn, entry);
        ThunkUnwindIsolation unwindIso(*this);  // fix-forward #8142
        llvm::Value* payload = builder_.CreateGEP(
            ptrTy(), hashFn->getArg(0), {builder_.getInt32(2)}, "iahash.pay");
        llvm::Value* val = builder_.CreateLoad(arrTy, payload, "iahash.val");
        llvm::Value* h = emitValueHashCode(val, rt);
        if (h->getType() != i32()) h = builder_.CreateZExtOrTrunc(h, i32());
        builder_.CreateRet(h);
    }

    // §15.1.2: "inline arrays are not class types and do not implement
    // interfaces" — so the itmap is the shared EMPTY (null-terminated) one, not
    // null: a stray itable lookup must find nothing rather than dereference a
    // null vtable[1] (the crash the primitive block warns about).
    if (!inlineArrayBoxItmap_) {
        auto* itmapTy = llvm::ArrayType::get(ptrTy(), 1);
        inlineArrayBoxItmap_ = new llvm::GlobalVariable(
            *module_, itmapTy, /*isConstant=*/true,
            llvm::GlobalValue::InternalLinkage,
            llvm::ConstantArray::get(
                itmapTy, {llvm::ConstantPointerNull::get(ptrTy())}),
            "itmap$box$inlinearray");
    }

    std::vector<llvm::Constant*> vtElems(
        kBoxVTableSlots, llvm::ConstantPointerNull::get(ptrTy()));
    vtElems[0] = desc;
    vtElems[1] = llvm::ConstantExpr::getPointerCast(inlineArrayBoxItmap_,
                                                    ptrTy());
    if (builtinDisposeFn_)  // boxed values are runtime-managed (§28.9) — no-op
        vtElems[2] = llvm::cast<llvm::Constant>(builtinDisposeFn_);
    vtElems[kToStringSlot]    = toStrFn;
    vtElems[kEqualsSlot]      = eqFn;
    vtElems[kGetHashCodeSlot] = hashFn;
    vtElems[kBoxPayloadOwnerSlot] = boxPayloadOwner(rt);
    auto* vtTy = llvm::ArrayType::get(ptrTy(), kBoxVTableSlots);
    auto* vtGV = new llvm::GlobalVariable(
        *module_, vtTy, /*isConstant=*/true,
        llvm::GlobalValue::InternalLinkage,
        llvm::ConstantArray::get(vtTy, vtElems), "bvt$iabox$" + sfx);
    allVtables_.push_back(vtGV);  // §8.6 #417: bz_obj_is_string discriminator
    inlineArrayBoxVtable_[key] = vtGV;
    return vtGV;
}


// fix #2804 (§8.6): the box descriptor for a boxable `[N]T` type-test target.
// Minting is shared with the vtable so the descriptor a test compares against
// IS the global boxValue stored at vtable[0], whichever site runs first.
llvm::GlobalVariable* Emitter::inlineArrayBoxDescriptor(
        const sema::TypeRef* rt) {
    if (!ensureInlineArrayBoxVtable(rt)) return nullptr;
    auto it = inlineArrayBoxDesc_.find(type_identity::typeRefIdentityKey(rt));
    return it != inlineArrayBoxDesc_.end() ? it->second : nullptr;
}


// fix #2915 (§4.7 / §8.6 "Boxing of the unit value", v0.240): mint (or return
// the cached) box descriptor + box vtable for the unit type `()`.
//
// §4.7: "The unit type is a value type and can in principle be boxed via the
// `Object` derivation chain ([§8.6]) — `var o: Object := ();` is grammatically
// valid and produces a boxed `()`." §8.1 lists the unit type among the kinds
// that "derive via boxing". Both readings §8.6 permits — interned or fresh —
// require a real heap object; the null reference this produced before is
// neither.
//
// The three Object-virtual members:
//   * ToString — §8.5 fixes it: "For inline arrays … and for the unit type: the
//     type's name — … `"()"` for unit". A constant.
//   * Equals / GetHashCode — §8.3's table has NO unit row, so this is a reading
//     the spec does not state and the commit message records it: the unit type
//     has exactly ONE value, so §8.3's "Value comparison" (the Primitive row's
//     shape) can only mean "the other operand is also a boxed unit", and
//     "Value-based" hashing of a one-valued type can only be a constant. §8.3's
//     invariant ("if a.Equals(b) then a.GetHashCode() = b.GetHashCode()") then
//     holds BY CONSTRUCTION rather than by agreement between two computations.
//   * itmap — the unit type implements no interfaces, so the vtable's interface
//     slot points at a shared EMPTY null-terminated itmap (the inline-array
//     box's, minted by the same rule): a stray lookup finds nothing rather than
//     dereferencing a null vtable[1].
//
// LINKAGE is InternalLinkage, matching the inline-array box and the span box
// rather than the primitives' LinkOnceODR. Cross-artifact box identity is
// separately broken for every boxable kind (#2301/#2797) and is not made worse
// here.
llvm::GlobalVariable* Emitter::ensureUnitBoxVtable() {
    if (unitBoxVtable_) return unitBoxVtable_;

    // The descriptor chain: `[self, null]` — the unit type has no base types
    // and implements no interfaces, so `o is ()` matches this one element.
    auto* descTy = llvm::ArrayType::get(ptrTy(), 2);
    auto* desc = new llvm::GlobalVariable(
        *module_, descTy, /*isConstant=*/true,
        llvm::GlobalValue::InternalLinkage, nullptr, "btd$unitbox");
    desc->setInitializer(llvm::ConstantArray::get(
        descTy, {desc, llvm::ConstantPointerNull::get(ptrTy())}));
    unitBoxDesc_ = desc;

    // --- ToString: §8.5's `"()"` ------------------------------------------
    llvm::Function* toStrFn;
    {
        auto* fnTy = llvm::FunctionType::get(ptrTy(), {ptrTy()},
                                             /*isVarArg=*/false);
        toStrFn = llvm::Function::Create(fnTy, llvm::Function::InternalLinkage,
                                         "bz$unittostr", module_.get());
        auto* entry = llvm::BasicBlock::Create(llvm_, "entry", toStrFn);
        ThunkScope scope(currentFn_, builder_, toStrFn, entry);
        ThunkUnwindIsolation unwindIso(*this);  // fix-forward #8142
        // fix #3442: §8.5's unit rendering, from its one spelling
        // (`kUnitToStringSource`), so this thunk and the three unboxed
        // positions cannot disagree — the ToString twin of what #3422 did for
        // `bz$uniteq` / `kUnitHashCode`.
        builder_.CreateRet(lowerStringLiteral(kUnitToStringSource, false));
    }

    // The vtable global is created HERE, before the thunks, and its initializer
    // is filled in at the end. `bz$uniteq` below needs to name it, and creating
    // it up front is the same device #2906 used in `specializedVtableFor` for
    // the same reason (a body that must refer to the vtable it will occupy).
    auto* vtTy = llvm::ArrayType::get(ptrTy(), kBoxVTableSlots);
    auto* vtGV = new llvm::GlobalVariable(
        *module_, vtTy, /*isConstant=*/true,
        llvm::GlobalValue::InternalLinkage, /*Initializer=*/nullptr,
        "bvt$unitbox");

    // --- Equals: "is `other` also a boxed unit" ---------------------------
    // A boxed unit is equal to every other boxed unit and to nothing else — in
    // particular not to a boxed `int` or a class instance, whose vtable is a
    // different global. `boxUnitValue` mints a FRESH box per site (calloc), so
    // pointer identity would be wrong; the test has to be on the vtable.
    //
    // ⚠ fix (gate 2, ASan): this compares `other`'s word 0 against `bvt$unitbox`
    // with ONE load. It previously loaded word 0 as a vtable and then
    // DEREFERENCED THAT to read `vtable[0]`'s descriptor — a
    // `global-buffer-overflow in bz$uniteq` under ASan, invisible to the plain
    // oracle, caught only because #2633's dual-oracle rule makes both run.
    //
    // `Equals(other: Object?)` admits ANY Object, and not every Object has a
    // vtable at word 0: for a `%bz.string` (and the vtable-less builtins #2921
    // and #2923 are about) word 0 is DATA. Loading it is safe — every heap
    // object has a first word — but dereferencing it reads wherever that datum
    // points, which for an interned literal is a small global, hence the
    // overflow. Comparing the loaded word against a known global instead is
    // exactly as discriminating (a unit box's word 0 IS this global) and needs
    // no second dereference. Same defect class as #2921/#2923, one member over.
    //
    // fix #3422 (§8.3, v0.283): the test itself moved to
    // `emitIsBoxedUnitAgainst` so that this thunk and the UNBOXED
    // `u.Equals(x)` arm (LlvmBackend_Calls2.cpp) ask ONE question in ONE
    // place. `vtGV` is passed explicitly because `unitBoxVtable_` is not
    // published until the end of this function, so the wrapper that looks it
    // up cannot be used from inside here.
    llvm::Function* eqFn;
    {
        auto* fnTy = llvm::FunctionType::get(i1(), {ptrTy(), ptrTy()},
                                             /*isVarArg=*/false);
        eqFn = llvm::Function::Create(fnTy, llvm::Function::InternalLinkage,
                                      "bz$uniteq", module_.get());
        auto* entry = llvm::BasicBlock::Create(llvm_, "entry", eqFn);
        ThunkScope scope(currentFn_, builder_, eqFn, entry);
        ThunkUnwindIsolation unwindIso(*this);  // fix-forward #8142
        // The helper's guards cannot fire here (a `ptr` argument, a live
        // `vtGV`, `currentFn_` == eqFn under ThunkScope), but a thunk that
        // `CreateRet(nullptr)`s would be malformed IR rather than a decline, so
        // the fallback is spelled out.
        llvm::Value* eq = emitIsBoxedUnitAgainst(eqFn->getArg(1), vtGV);
        builder_.CreateRet(eq ? eq : builder_.getFalse());
    }

    // --- GetHashCode: a constant (see the note above) ---------------------
    llvm::Function* hashFn;
    {
        auto* fnTy = llvm::FunctionType::get(i32(), {ptrTy()},
                                             /*isVarArg=*/false);
        hashFn = llvm::Function::Create(fnTy, llvm::Function::InternalLinkage,
                                        "bz$unithash", module_.get());
        auto* entry = llvm::BasicBlock::Create(llvm_, "entry", hashFn);
        ThunkScope scope(currentFn_, builder_, hashFn, entry);
        ThunkUnwindIsolation unwindIso(*this);  // fix-forward #8142
        // Deliberately NOT 0: a degenerate 0 is the value every UNBOXED /
        // dropped path already produces (#2804 recorded that exact trap — three
        // distinct boxes all "agreeing" at hash 0), so a test asserting the
        // unit box's hash would pass vacuously against the pre-fix behaviour.
        // Any constant satisfies §8.3 for a one-valued type; this one is
        // recognizable in a failure report.
        // fix #3422: the literal moved to `kUnitHashCode` so the unboxed
        // `u.GetHashCode()` arm answers with the SAME integer — §8.3's
        // hash-equality invariant across the two spellings, not tidiness.
        builder_.CreateRet(builder_.getInt32(kUnitHashCode));  // 'u','n','i','t'
    }

    if (!inlineArrayBoxItmap_) {
        auto* itmapTy = llvm::ArrayType::get(ptrTy(), 1);
        inlineArrayBoxItmap_ = new llvm::GlobalVariable(
            *module_, itmapTy, /*isConstant=*/true,
            llvm::GlobalValue::InternalLinkage,
            llvm::ConstantArray::get(
                itmapTy, {llvm::ConstantPointerNull::get(ptrTy())}),
            "itmap$box$inlinearray");
    }

    std::vector<llvm::Constant*> vtElems(
        kBoxVTableSlots, llvm::ConstantPointerNull::get(ptrTy()));
    vtElems[0] = desc;
    vtElems[1] = llvm::ConstantExpr::getPointerCast(inlineArrayBoxItmap_,
                                                    ptrTy());
    if (builtinDisposeFn_)  // boxed values are runtime-managed (§28.9) — no-op
        vtElems[2] = llvm::cast<llvm::Constant>(builtinDisposeFn_);
    vtElems[kToStringSlot]    = toStrFn;
    vtElems[kEqualsSlot]      = eqFn;
    vtElems[kGetHashCodeSlot] = hashFn;
    vtGV->setInitializer(llvm::ConstantArray::get(vtTy, vtElems));
    allVtables_.push_back(vtGV);  // §8.6 #417: bz_obj_is_string discriminator
    unitBoxVtable_ = vtGV;
    return vtGV;
}


// fix #2915 (§8.6): the unit box descriptor for a `o is ()` type-test target.
// Minting is shared with the vtable so the descriptor a test compares against
// IS the global boxUnitValue stored at vtable[0], whichever site runs first.
llvm::GlobalVariable* Emitter::unitBoxDescriptor() {
    ensureUnitBoxVtable();
    return unitBoxDesc_;
}


// fix #3422 (§8.3 *`Equals` and `GetHashCode`* / §8.6 "Boxing of the unit
// value", v0.283): "is `other` — an `Object?` reference — a boxed `()`?".
//
// §8.3's table has NO unit row, so the answer below is a reading the document
// does not state, and it is the SAME reading #2915 already committed to when it
// minted the unit box: the unit type has exactly one value, so §8.3's
// Primitive-row "Value comparison" can only mean "the other operand is also a
// unit", and §8.3's invariant then holds by construction. Extracting it here is
// what keeps that reading singular: `bz$uniteq` (the box vtable's Equals slot)
// is emitted from this function, and `lowerCallDispatch`'s UNBOXED
// `u.Equals(x)` arm calls it — one predicate, two spellings, no drift (#3419).
//
// ⚠ ONE LOAD, NO SECOND DEREFERENCE — the #2915 gate-2 ASan finding, preserved
// verbatim in behaviour by this extraction. `Equals(other: Object?)` admits ANY
// Object, and not every Object has a vtable at word 0: for a `%bz.string` (and
// the vtable-less builtins #2921/#2923 are about) word 0 is DATA. Loading it is
// safe — every heap object has a first word — but DEREFERENCING that datum
// reads wherever it points, which for an interned literal is a small global:
// a `global-buffer-overflow in bz$uniteq`, invisible to the plain oracle and
// caught only because #2633's dual-oracle rule makes both run. Comparing the
// loaded word against the known vtable global instead is exactly as
// discriminating (a unit box's word 0 IS this global) and needs no second
// dereference. `boxUnitValue` mints a FRESH box per site, so pointer identity
// would be wrong; the test has to be on the vtable.
//
// The vtable is passed in rather than looked up because `ensureUnitBoxVtable`
// publishes `unitBoxVtable_` only at its end and is itself one of the two
// callers; `emitIsBoxedUnit` below is the lookup form for everyone else.
llvm::Value* Emitter::emitIsBoxedUnitAgainst(llvm::Value* other,
                                             llvm::GlobalVariable* unitVt) {
    if (!other || !unitVt || !other->getType()->isPointerTy()) return nullptr;
    auto* nullP = llvm::ConstantPointerNull::get(ptrTy());
    llvm::BasicBlock* entryBB = builder_.GetInsertBlock();
    if (!entryBB || !currentFn_) return nullptr;
    auto* notNullBB =
        llvm::BasicBlock::Create(llvm_, "uniteq.nonnull", currentFn_);
    auto* endBB = llvm::BasicBlock::Create(llvm_, "uniteq.end", currentFn_);
    builder_.CreateCondBr(
        builder_.CreateICmpEQ(other, nullP), endBB, notNullBB);

    builder_.SetInsertPoint(notNullBB);
    llvm::Value* otherVtbl =
        builder_.CreateLoad(ptrTy(), other, "uniteq.ovtbl");
    llvm::Value* same = builder_.CreateICmpEQ(
        otherVtbl, llvm::ConstantExpr::getPointerCast(unitVt, ptrTy()));
    // The comparison's own block, not `notNullBB` by name: a folded ICmp can
    // leave the builder elsewhere, and a PHI's incoming block must be the
    // predecessor that actually branches here.
    llvm::BasicBlock* sameBB = builder_.GetInsertBlock();
    builder_.CreateBr(endBB);

    builder_.SetInsertPoint(endBB);
    auto* phi = builder_.CreatePHI(i1(), 2, "uniteq.res");
    phi->addIncoming(builder_.getFalse(), entryBB);  // other was null (§8.4)
    phi->addIncoming(same, sameBB);
    return phi;
}


// fix #3422 (§8.3 / §8.6): the lookup form of the test above.
llvm::Value* Emitter::emitIsBoxedUnit(llvm::Value* other) {
    return emitIsBoxedUnitAgainst(other, ensureUnitBoxVtable());
}


// fix #3127 (§8.6 "Boxing of `Range<T>`", v0.252): the #2793 discipline for
// this new boxable kind. The single function the three boxes (the vtable, the
// descriptor, the predicate) all consult, so they cannot drift — the same
// shape #2804 used for inline arrays and #2915 used for the unit type. The
// condition is JUST isRangeType, which isRangeType already states: a Named
// TypeRef whose declaration is a builtin class sym with name "Range". That
// is the compiler-intrinsic type stdlib §9.8 names for range expressions
// (§16.4); the §9.8 declaration admits no values from any other shape
// (positional arguments would be a separate record kind, and the §16.4
// "range expressions are the sole producer" rule forbids a constructor
// site). `Range<T>?` would be isRangeType(rt) + rt->nullable; the §8.6
// nullable boxing rule's "strip the wrapper" path covers that, but it is
// NOT a body-record type on its own and stays outside this box (the
// narrowing below sees the bare Range<T> after the wrapper is stripped).
// fix #4126 (§8.3 / §9.2 / stdlib §9.8, v0.338): the ONE definition of
// `Range<T>`'s generated equality and hash over its lowered storage.
//
// stdlib §9.8: "`Range<T>` is a compiler-intrinsic record" whose "six declared
// properties are the type's auto-property surface for the language's generated
// members (spec §8.5/§9.2)", and §8.3 gives a body-only record
// "property-by-property value equality". The six properties are a function of
// the four storage words {i64 start, i64 end, i64 step, i8 flags}:
// `IsEndInclusive` is flags bit 0, a null `Start`/`End` is flags bit 1/2 with
// the word itself a canonical 0 (the RangeExpr lowering in
// LlvmBackend_Exprs.cpp is the sole producer, §16.4), and `IsOpenEnded` /
// `IsEmpty` are computed from those. Two ranges therefore agree on all six
// properties exactly when the four words are equal, which is what is compared.
//
// Shared by the box vtable thunks (ensureRangeBoxVtable, below) and by the
// direct `r.Equals(other)` / `r.GetHashCode()` calls (lowerValueSemMethodOn),
// so §8.3's "if `a.Equals(b)` then `a.GetHashCode() = b.GetHashCode()`" holds
// across the boxed and unboxed spellings by construction.
llvm::Value* Emitter::emitRangeStorageEquals(llvm::Value* a, llvm::Value* b) {
    llvm::Value* all = nullptr;
    for (unsigned i = 0; i < 4; ++i) {
        llvm::Value* eq = builder_.CreateICmpEQ(
            builder_.CreateExtractValue(a, {i}, "rngeq.a"),
            builder_.CreateExtractValue(b, {i}, "rngeq.b"), "rngeq.f");
        all = all ? builder_.CreateAnd(all, eq, "rngeq.all") : eq;
    }
    return all;
}

// §8.3 requires an ORDER-SENSITIVE combiner ("a commutative combiner such as
// plain XOR does not satisfy this"): each i64 word is folded to i32 (high half
// XOR low half, so the whole word contributes), and the running value is
// rotated left by 13 before the next word is XORed in.
llvm::Value* Emitter::emitRangeStorageHash(llvm::Value* payload) {
    auto fold = [&](unsigned idx) -> llvm::Value* {
        llvm::Value* v = builder_.CreateExtractValue(payload, {idx}, "rngh.w");
        llvm::Value* hi = builder_.CreateLShr(v, 32, "rngh.hi");
        llvm::Value* lo = builder_.CreateAnd(
            v, llvm::ConstantInt::get(i64(), 0xFFFFFFFFLL), "rngh.lo");
        return builder_.CreateTrunc(builder_.CreateXor(lo, hi, "rngh.x64"),
                                    i32(), "rngh.h32");
    };
    auto rotl = [&](llvm::Value* v, unsigned n) -> llvm::Value* {
        return builder_.CreateOr(builder_.CreateShl(v, n),
                                 builder_.CreateLShr(v, 32 - n), "rngh.rot");
    };
    llvm::Value* acc = fold(0);
    acc = builder_.CreateXor(rotl(acc, 13), fold(1), "rngh.c1");
    acc = builder_.CreateXor(rotl(acc, 13), fold(2), "rngh.c2");
    acc = builder_.CreateXor(
        rotl(acc, 13),
        builder_.CreateZExt(builder_.CreateExtractValue(payload, {3u}, "rngh.flg"),
                            i32(), "rngh.flgh"),
        "rngh.c3");
    return acc;
}

bool Emitter::rangeBoxable(const sema::TypeRef* rt) {
    if (!rt || rt->nullable) return false;
    return isRangeType(rt);
}


// fix #3127 (§8.6 "Boxing of `Range<T>`", v0.252): mint (or return the
// cached) box descriptor + box vtable for a boxable `Range<T>`.
//
// The pattern mirrors ensureInlineArrayBoxVtable (the structural-key
// precedent): §15.1 makes the size part of the inline-array type, and
// `Range<T>` plays the same role with the element type — `Range<int>`
// and `Range<long>` are distinct types whose box identities must not
// collapse onto one global. typeRefIdentityKey encodes the element type
// (and its own generic args), which is exactly the discrimination we
// need (#2001's erasure class lives here if the key is anything looser).
//
// The Range struct `bz.range` is uniform across `Range<int>`/`Range<long>`/
// `Range<char>` etc. — start/end/step are stored as i64 regardless of T, and
// the T-specific bits live only in the auto-property accessors
// (LlvmBackend_Exprs.cpp's isRangeType arm). The shared layout lets the
// Equals/GetHashCode slots do storage-bit comparison without per-T code:
// the 32 payload bytes after the vtable+rc prefix are {i64,i64,i64,i8} for
// every instantiation, and every value the auto-properties can take is
// reconstructible from those four words (§9.8 — Start's null-ness is in
// the flags bits 1/2; IsEndInclusive is flag bit 0; Step is the i64 word;
// IsOpenEnded/IsEmpty are computed and not in the equality set per §9.2's
// "Computed ... are not part of the equality comparison" rule, which is
// why comparing the storage bits is the right thing to do).
//
// LINKAGE of the box DESCRIPTOR: LinkOnceODR since fix #10794 (§2.8.3 rule 4
// / §8.6, v0.363) — it was InternalLinkage, matching the inline-array box and
// the unit box rather than the primitives' LinkOnceODR.
//
// WHY IT IS NOT COSMETIC HERE. The descriptor IS the box's runtime type tag:
// the box's vtable stores it at slot 0, and the type test walks the box's
// descriptor chain against the TARGET's descriptor (emitIsA). With
// InternalLinkage, every module minted its OWN `btd$rngbox$<T>`, so a
// `Range<int>` boxed in one module carried a tag the callee in another module
// could not name — and the callee's `o is Range<int>` answered FALSE for it
// (the issue's own repro: a `Range<int>` passed at an `Object` formal). The
// primitives solved the same problem exactly this way (#2301: "LinkOnceODR
// (not Internal) — every compilation unit previously minted its OWN private
// `ptd$int` … §2.8.3 rule 4 wants ONE runtime type identity program-wide,
// and two InternalLinkage copies are two distinct addresses").
//
// ODR-SAFETY — the two questions a LinkOnceODR global must answer.
//
// (1) ARE THE INITIALIZERS BYTE-IDENTICAL? Yes: the descriptor's content is
// `{self, null}` — a self-reference and a null, no module-specific data (the
// primitive box descriptor `ptd$<nm>` is the same shape with the same
// LinkOnceODR linkage, and #2301's verification note MEASURED the merge:
// "both objects now emit `ptd$int` as `V` (weak/ODR, merges at link) and the
// link succeeds with no duplicate-definition error"). The self-reference
// resolves to the MERGED global, so the merged content is the same either way.
//
// (2) DOES THE NAME DENOTE THE SAME TYPE EVERYWHERE? The name is
// `btd$rngbox$` + the element type's CANONICAL spelling (the PascalCase alias
// `Range<Int32>` spells `int` — the spelling comes from the TypeRef's
// primitive, not from the source text). The element type of a `Range<T>` is
// RESTRICTED BY THE COMPILER to the integer types and `char` (spec §16.3:
// "`T` is restricted by the compiler to the integer types (byte, sbyte, short,
// ushort, int, uint, long, ulong) and `char`"; stdlib §9.8 says the same —
// so a user type is a compile error, MEASURED: the compiler's diagnostic
// reads "`Range<T>` requires T to be one of the integer types or `char` — got
// `MyRec` (§16.3)"), and a bare `Range` with no
// argument is refused ("generic-argument count does not match built-in type
// `Range`"). So the suffix is drawn from a CLOSED set of NINE distinct
// keywords (byte, sbyte, short, ushort, int, uint, long, ulong, char — spec
// §16.3: "the integer types (byte, sbyte, short, ushort, int, uint, long,
// ulong) and char. The nine admitted types …"; stdlib §9.8 says the same) —
// no two element types can produce the same name, and no user type can
// collide with one (the element type can never be a user type).
//
// ⇒ The name is a safe ODR key, unlike the general case the old comment
// warned about ("a lossy mangle, cosmetic only — … LLVM uniquifies
// Internal-linkage globals on collision"): the uniquification the mangle
// relied on is exactly what a merged symbol cannot do, and it is not needed
// because the suffix is not lossy for the ten admitted element types.
//
// The box VTABLE `bvt$rngbox$<T>` is LinkOnceODR too, since fix #10782
// (§2.8.3 rule 4, v0.363): the box's `Equals` slot compares the two boxes'
// word 0 (the vtable), so two boxes of one `Range<T>` minted in different
// modules compared UNEQUAL where the single-module twin compares equal. Its
// name carries the same element-type suffix, drawn from the same closed set
// of nine keywords, so it is a safe ODR key for the same reason; the merged
// vtable's slot 0 is the merged descriptor.
llvm::GlobalVariable* Emitter::ensureRangeBoxVtable(const sema::TypeRef* rt) {
    if (!rangeBoxable(rt)) return nullptr;
    const std::string key = type_identity::typeRefIdentityKey(rt);
    auto cached = rangeBoxVtable_.find(key);
    if (cached != rangeBoxVtable_.end()) return cached->second;

    // The element type is what distinguishes the boxes; carry it as the
    // readable suffix so a failure report reads `bz$rngbox$Range_int` etc.
    const sema::TypeRef* elemTy =
        rt->genericArgs.empty() ? nullptr : rt->genericArgs[0];
    std::string sfx;
    if (elemTy) {
        std::string elemSp = inlineArrayTypeSpelling(elemTy);
        for (char c : elemSp)
            sfx += (std::isalnum(static_cast<unsigned char>(c)) ? c : '_');
        if (sfx.empty()) sfx = "X";
    } else {
        sfx = "X";
    }

    // The descriptor chain: `[self, null]`. Range<T> implements
    // IEnumerable<T>, but a real itable that resolves IEnumerable<T> on a
    // boxed Range<T> is a follow-up — it requires per-T itable entry
    // construction (the itmap cannot be a single shared null because the
    // itable slots depend on T), and the only consumer in the current
    // suite that needs it (`foreach x in o` with o: Object := r) is not
    // exercised by any test we ship. `o is Range<int>` therefore matches
    // this one element and nothing else; the same hole inline arrays
    // have by §15.1.2 ("inline arrays are not class types and do not
    // implement interfaces"). The itmap stays null for the same reason.
    //
    // LINKAGE: LinkOnceODR since fix #10794 — see the LINKAGE derivation at
    // the head of this function. The descriptor is the box's runtime TYPE
    // TAG (§2.8.3 rule 4: one runtime identity per type program-wide), so it
    // must be ONE global program-wide; with the previous InternalLinkage the
    // callee in another module could not name the caller's tag and the type
    // test answered FALSE for a boxed Range crossing the boundary.
    auto* descTy = llvm::ArrayType::get(ptrTy(), 2);
    auto* desc = new llvm::GlobalVariable(
        *module_, descTy, /*isConstant=*/true,
        llvm::GlobalValue::LinkOnceODRLinkage, nullptr, "btd$rngbox$" + sfx);
    desc->setInitializer(llvm::ConstantArray::get(
        descTy, {desc, llvm::ConstantPointerNull::get(ptrTy())}));
    rangeBoxDesc_[key] = desc;

    // --- ToString: §8.5's body-record default over auto-properties -----
    // The shared renderer (emitRangeToString in LlvmBackend_String.cpp)
    // already produces the six-component rendering the #2661 fix landed;
    // this thunk just unboxes the payload (the {i64,i64,i64,i8} struct
    // immediately after the vtable+rc prefix) and forwards it. Per-T
    // minting keeps the element type's spelling available (Range<int>
    // renders 1 as "1"; Range<char> renders 'a' as "a"; Range<ulong>
    // renders above-long.MaxValue unsigned), exactly as the #2661 fix did
    // for the unboxed path.
    llvm::Function* toStrFn;
    {
        auto* fnTy = llvm::FunctionType::get(ptrTy(), {ptrTy()},
                                             /*isVarArg=*/false);
        toStrFn = llvm::Function::Create(fnTy, llvm::Function::InternalLinkage,
                                         "bz$rngtostr$" + sfx, module_.get());
        auto* entry = llvm::BasicBlock::Create(llvm_, "entry", toStrFn);
        ThunkScope scope(currentFn_, builder_, toStrFn, entry);
        ThunkUnwindIsolation unwindIso(*this);  // fix-forward #8142
        llvm::Value* box = toStrFn->getArg(0);
        // Load the struct payload at the fixed offset two words past the
        // vtable pointer (BZ_BOX_RC_OFFSET is the rc word, then the
        // payload follows). Use a GEP into the {ptr, i64, {i64,i64,i64,i8}}
        // box layout boxValue minted.
        llvm::Value* pptr = builder_.CreateGEP(
            ptrTy(), box, {builder_.getInt32(2)}, "rngts.pptr");
        llvm::Value* payload =
            builder_.CreateLoad(runtimeTypes_.rangeStructType(), pptr, "rngts.payload");
        builder_.CreateRet(emitRangeToString(payload, elemTy));
    }

    // The vtable global is created HERE, before the Equals/GetHashCode
    // thunks, so those thunks can name it (the same forward-reference
    // device #2906 used in specializedVtableFor and that
    // ensureUnitBoxVtable uses below).
    //
    // fix #10782 (§2.8.3 rule 4, §8.6, v0.363): the Range<T> box vtable is
    // PROGRAM-WIDE (linkonce_odr), like the `btd$<R>` descriptor and the
    // `td$<inst>` per-instantiation descriptor (#3359): the box's Equals slot
    // compares word 0 — the vtable — against the other box's word 0, so two
    // boxes of one Range<T> minted in DIFFERENT modules must carry the SAME
    // vtable address or the comparison answers FALSE where the single-module
    // twin answers TRUE (§2.8.3 rule 4: one runtime type identity, whichever
    // artifact produced the value). The name is the element type's spelling
    // (`bvt$rngbox$int`), which both modules compute identically, so the
    // linker ODR-merges the two copies into one address. The copies' slot
    // bodies differ only in the per-module helper thunks they name, and the
    // merged copy is the one both modules dispatch through — the same shape
    // the `td$<inst>` merge (#3359) already relies on.
    auto* vtTy = llvm::ArrayType::get(ptrTy(), kBoxVTableSlots);
    auto* vtGV = new llvm::GlobalVariable(
        *module_, vtTy, /*isConstant=*/true,
        llvm::GlobalValue::LinkOnceODRLinkage, /*Initializer=*/nullptr,
        "bvt$rngbox$" + sfx);

    // --- Equals: §8.3 body-record "property-by-property" over storage -
    // The boxed Range<T>.Equals(other: Object?) is true iff other is also
    // a box of the SAME Range<T> AND the four storage words agree. Same
    // one-load type-identity test the inline-array and unit boxes use
    // (#2980's "compare word 0 of other against word 0 of self" fix —
    // never dereference word 0 of `other` as a vtable, because for an
    // interned `%bz.string` (and other vtable-less builtins #2921/#2923
    // are about) word 0 is DATA, not a vtable pointer; the dereference
    // then reads wherever that datum points, which is the
    // global-buffer-overflow that was specifically fixed). The follow-up
    // field comparison reads the FOUR storage fields of both boxes as
    // i64+i64+i64+i8 — the bz.range layout is uniform across Range<T>,
    // so per-T code is not needed (the discriminator — same vtable —
    // already says the element type matches).
    llvm::Function* eqFn;
    {
        auto* fnTy = llvm::FunctionType::get(i1(), {ptrTy(), ptrTy()},
                                             /*isVarArg=*/false);
        eqFn = llvm::Function::Create(fnTy, llvm::Function::InternalLinkage,
                                      "bz$rngeq$" + sfx, module_.get());
        auto* entry = llvm::BasicBlock::Create(llvm_, "entry", eqFn);
        ThunkScope scope(currentFn_, builder_, eqFn, entry);
        ThunkUnwindIsolation unwindIso(*this);  // fix-forward #8142
        llvm::Value* self  = eqFn->getArg(0);
        llvm::Value* other = eqFn->getArg(1);
        auto* nullP = llvm::ConstantPointerNull::get(ptrTy());
        auto* notNullBB = llvm::BasicBlock::Create(llvm_, "rngeq.nonnull", eqFn);
        auto* checkBB   = llvm::BasicBlock::Create(llvm_, "rngeq.check",   eqFn);
        auto* endBB     = llvm::BasicBlock::Create(llvm_, "rngeq.end",     eqFn);
        builder_.CreateCondBr(
            builder_.CreateICmpEQ(other, nullP), endBB, notNullBB);

        builder_.SetInsertPoint(notNullBB);
        // ONE load each — compare word 0 of `other` against word 0 of
        // `self`. Per the #2980/#2921/#2923 rule: NEVER dereference the
        // loaded word as a vtable, because not every Object has a vtable
        // at word 0. Comparing the loaded word against a known global is
        // exactly as discriminating (this Range<T>'s word 0 IS this
        // global) and needs no second dereference.
        llvm::Value* otherVtbl =
            builder_.CreateLoad(ptrTy(), other, "rngeq.ovtbl");
        llvm::Value* selfVtbl =
            builder_.CreateLoad(ptrTy(), self, "rngeq.svtbl");
        builder_.CreateCondBr(
            builder_.CreateICmpEQ(otherVtbl, selfVtbl), checkBB, endBB);

        builder_.SetInsertPoint(checkBB);
        // Same-range comparison: load both payloads and compare the four
        // storage words. The {i64, i64, i64, i8} struct is uniform across
        // every Range<T> (start/end/step are always i64, flags is i8), so
        // a generic field-by-field read works without per-T code.
        llvm::Type* payloadTy = runtimeTypes_.rangeStructType();
        llvm::Value* sp = builder_.CreateGEP(
            ptrTy(), self, {builder_.getInt32(2)}, "rngeq.sp");
        llvm::Value* op = builder_.CreateGEP(
            ptrTy(), other, {builder_.getInt32(2)}, "rngeq.op");
        llvm::Value* sPay = builder_.CreateLoad(payloadTy, sp, "rngeq.spay");
        llvm::Value* oPay = builder_.CreateLoad(payloadTy, op, "rngeq.opay");
        llvm::Value* allEq = emitRangeStorageEquals(sPay, oPay);
        builder_.CreateBr(endBB);

        builder_.SetInsertPoint(endBB);
        auto* phi = builder_.CreatePHI(i1(), 3, "rngeq.res");
        phi->addIncoming(builder_.getFalse(), entry);  // other was null
        phi->addIncoming(builder_.getFalse(), notNullBB);  // vtable mismatch
        phi->addIncoming(allEq, checkBB);              // all four match
        builder_.CreateRet(phi);
    }

    // --- GetHashCode: order-sensitive combine over storage ------------
    // §8.3 demands: if `a.Equals(b)` then `a.GetHashCode() = b.GetHashCode()`,
    // and §8.3 requires an ORDER-SENSITIVE combiner (commutative XOR does
    // not satisfy this). The combining function used here — rotate-left by
    // a fixed amount per slot then XOR the next slot's hash — is order-
    // sensitive (a different field order produces a different final hash),
    // and is what the inline-array and unit box thunks use.
    //
    // Deliberately NOT a constant for the same #2915 reason (a constant 0
    // would let three different boxed ranges "agree" at hash 0 and pass a
    // vacuous test); the byte values below spell `rng\0` so a failure
    // report points at the right thunk.
    llvm::Function* hashFn;
    {
        auto* fnTy = llvm::FunctionType::get(i32(), {ptrTy()},
                                             /*isVarArg=*/false);
        hashFn = llvm::Function::Create(fnTy, llvm::Function::InternalLinkage,
                                        "bz$rnghash$" + sfx, module_.get());
        auto* entry = llvm::BasicBlock::Create(llvm_, "entry", hashFn);
        ThunkScope scope(currentFn_, builder_, hashFn, entry);
        ThunkUnwindIsolation unwindIso(*this);  // fix-forward #8142
        llvm::Value* self = hashFn->getArg(0);
        llvm::Value* pptr = builder_.CreateGEP(
            ptrTy(), self, {builder_.getInt32(2)}, "rngh.pptr");
        llvm::Value* payload = builder_.CreateLoad(
            runtimeTypes_.rangeStructType(), pptr, "rngh.payload");
        // The storage hash itself is emitRangeStorageHash's (above), shared
        // with the direct `r.GetHashCode()` call so the boxed and unboxed
        // answers cannot drift (fix #4126).
        llvm::Value* acc = emitRangeStorageHash(payload);
        builder_.CreateRet(acc);
    }

    if (!rangeBoxItmap_) {
        auto* itmapTy = llvm::ArrayType::get(ptrTy(), 1);
        rangeBoxItmap_ = new llvm::GlobalVariable(
            *module_, itmapTy, /*isConstant=*/true,
            llvm::GlobalValue::InternalLinkage,
            llvm::ConstantArray::get(
                itmapTy, {llvm::ConstantPointerNull::get(ptrTy())}),
            "itmap$box$range");
    }

    std::vector<llvm::Constant*> vtElems(
        kBoxVTableSlots, llvm::ConstantPointerNull::get(ptrTy()));
    vtElems[0] = desc;
    vtElems[1] = llvm::ConstantExpr::getPointerCast(rangeBoxItmap_,
                                                    ptrTy());
    if (builtinDisposeFn_)  // boxed values are runtime-managed (§28.9) — no-op
        vtElems[2] = llvm::cast<llvm::Constant>(builtinDisposeFn_);
    vtElems[kToStringSlot]    = toStrFn;
    vtElems[kEqualsSlot]      = eqFn;
    vtElems[kGetHashCodeSlot] = hashFn;
    vtGV->setInitializer(llvm::ConstantArray::get(vtTy, vtElems));
    allVtables_.push_back(vtGV);  // §8.6 #417: bz_obj_is_string discriminator
    rangeBoxVtable_[key] = vtGV;
    return vtGV;
}


// fix #3127 (§8.6): the Range<T> box descriptor for a `o is Range<T>` type-
// test target. Minting is shared with the vtable so the descriptor a test
// compares against IS the same global boxValue stores at vtable[0].
llvm::GlobalVariable* Emitter::rangeBoxDescriptor(const sema::TypeRef* rt) {
    ensureRangeBoxVtable(rt);
    auto it = rangeBoxDesc_.find(type_identity::typeRefIdentityKey(rt));
    return it != rangeBoxDesc_.end() ? it->second : nullptr;
}


// fix #2915 (§4.7 / §8.6): mint a boxed `()`.
//
// This does NOT go through boxValue, and the reason is structural rather than
// stylistic: the unit type lowers to LLVM `void` (lowerTypeRef's Kind::Unit
// case), so a unit-typed expression has NO lowered llvm::Value at all — a
// `UnitExpr` lowers to nullptr, which is why every boxing site's `if (v)` guard
// skipped it and the `Object` slot was left zero-initialized (a NULL reference,
// with only lowerLocalDecl's #2434 `internal:` note to show for it). The box
// therefore carries a one-byte placeholder payload; there is exactly one unit
// value, so no byte pattern distinguishes one placeholder from another, and
// nothing ever reads it. The layout is otherwise byte-identical to every other
// box — `{ vtable*, i64 rc, payload }`, rc := 1 at the fixed BZ_BOX_RC_OFFSET —
// so bz_box_release and the §28.9 placement machinery need no unit special
// case at all.
llvm::Value* Emitter::boxUnitValue() {
    llvm::GlobalVariable* vt = ensureUnitBoxVtable();
    auto* payloadTy = i8();
    auto* boxTy = llvm::StructType::get(llvm_, {ptrTy(), i64(), payloadTy});
    uint64_t sz = module_->getDataLayout().getTypeAllocSize(boxTy);
    llvm::Value* box = builder_.CreateCall(
        callocFn(), {builder_.getInt64(1), builder_.getInt64((int64_t)sz)});
    builder_.CreateStore(vt, box);
    llvm::Value* rcPtr =
        builder_.CreateGEP(i64(), box, {builder_.getInt32(1)}, "box.rcptr");
    builder_.CreateStore(builder_.getInt64(1), rcPtr);
    llvm::Value* pptr =
        builder_.CreateGEP(ptrTy(), box, {builder_.getInt32(2)}, "box.valptr");
    builder_.CreateStore(llvm::ConstantInt::get(payloadTy, 0), pptr);
    // fix #2865's consumer hook: record the mint so a consumer that provably
    // DISCARDS it can reclaim it, exactly as boxValue's non-nullable arm does.
    lastBoxMint_ = box;
    return box;
}


// §8.6: is `rt` a value type that boxes when coerced to Object/interface?
bool Emitter::isBoxableValueType(const sema::TypeRef* rt) {
    if (!rt) return false;
    using K = sema::TypeRef::Kind;
    using P = sema::PrimitiveType;
    if (rt->kind == K::Primitive) {
        // §8.6: "When a value type is used where `Object` (or an interface
        // implemented by the value type) is expected, the value is **boxed**."
        // A primitive is boxable exactly when the ONE box-primitive table
        // (primBoxName) gives it a descriptor AND it is not `string` — string is
        // a reference type (§4.6) that keeps its bare bz_string* in an Object
        // slot; its descriptor exists only so `o is string` has a target.
        // #2793: this used to re-list the exclusions by name and had grown a
        // fourth entry, `P::Decimal`, that its own comment did not mention —
        // so an `Object`-typed decimal was never boxed and every type test on it
        // silently answered false. Deriving the predicate from the table means a
        // primitive can only fall out of boxing by falling out of the table.
        return rt->primitive != P::String && primBoxName(rt->primitive);
    }
    // §8.6 / §2.5–§2.6 (#1945): value-builtins (DateTime/TimeSpan/Guid/DateOnly/
    // TimeOnly) are scalar/struct value types that box into Object like a record.
    // Handled in BOTH TypeRef shapes (builtinClassSym decl and declaration-less
    // annotation/imported) before the record/enum decl gate — without this the
    // raw scalar was left in an Object slot (no box → malformed-IR call in some
    // shapes) and carried no box descriptor (`case o of DateTime` never matched).
    if (valueBuiltinBoxName(rt)) return true;
    if (rt->kind == K::Named && rt->declaration) {
        // fix #3127 (§8.6 "Boxing of `Range<T>`", v0.252): Range<T> is a
        // body record (§9.8) and boxable per §8.6's general rule, but its
        // declaration is a BUILTIN CLASS SYM (kind=Class, not Record/Enum) —
        // the Named branch's Record/Enum check below would return false, so
        // this arm MUST be checked FIRST for the Range builtin class sym
        // before the Named branch's Record/Enum gate. Gated through the
        // shared `rangeBoxable` predicate (the #2793 lesson).
        if (rangeBoxable(rt)) return true;
        if (rt->declaration->kind == ast::TypeDeclKind::Record ||
            rt->declaration->kind == ast::TypeDeclKind::Enum)
            return true;
        // fix #3900 (§35.8 "Boxing and interfaces", v0.294): "Value-like
        // choices box per the general rule; the box is runtime-managed. …
        // Borrow-bearing choices box under §8.6's borrow-bearing-record
        // rules verbatim". An OWNING-classified choice is excluded here —
        // but not by re-deriving the classification (CLAUDE.md §6: don't
        // duplicate a predicate an existing authority already computes):
        // §8.6's move-only rule ("boxing copies, move-only forbids
        // copying") is already enforced at every conversion site by
        // `ExprTC::checkAssignable` via `common::isMoveOnlyValueType`
        // (fix #2912/#3775), which recognizes an owning-classified choice
        // and rejects the assignment/argument/return before codegen ever
        // sees it reach a box call — confirmed on this tree: `var o:
        // Object := <owning-choice-value>;` is a compile error citing
        // exactly this rule. So by construction, a Choice TypeRef that
        // reaches THIS predicate is never owning-classified.
        //
        // Restricted to a NON-GENERIC choice declaration. A generic
        // choice's box vtable (Equals/GetHashCode/ToString thunks, below)
        // is built ONCE, with no active generic substitution, so it sees
        // only the TEMPLATE-erased struct layout — correct for records only
        // because #2176's `specializedBoxVtableFor` mints a per-
        // instantiation vtable over the concrete layout instead (record-
        // only gate, `ts->kind != ast::TypeDeclKind::Record`). No such
        // per-instantiation choice vtable exists yet, so admitting a
        // generic choice here would silently compare/hash/render a boxed
        // `Result<string, E>` through the erased (narrower) template
        // layout — an out-of-bounds read, not merely a wrong answer. Left
        // declined (the pre-existing #2434 "failed to lower" fallback,
        // unchanged for this case) and filed as a follow-up mirroring
        // #2176 for choices.
        if (rt->declaration->kind == ast::TypeDeclKind::Choice &&
            rt->declaration->genericParams.empty())
            return true;
        return false;
    }
    // stdlib §4.8: `public record DictionaryEntry<K, V>(Key: K, Value: V);` is
    // a record like any other, modelled without a declaration.
    if (isDictEntryRecordTy(rt) || isNullableDictEntryTy(rt)) return true;
    // §4.16 / §8.6 (#970): span value structs box into IReadOnlySpan<T>.
    if (isSpanLikeTypeName(rt)) return true;
    // fix #2804 (§8.6 "Boxing of inline arrays"): "Non-owning inline arrays
    // (`[N]T` and `[N]T?`) are ordinary value types and box per the general
    // rule." This used to be `return false` with an "inline arrays / unit:
    // deferred" note, so an `Object`-typed `[3]int` held the raw `[3 x i32]`
    // aggregate and every type test on it silently answered false. The
    // move-only exclusion §8.6 names (`[N owned]T`) and the identity
    // preconditions live in the ONE predicate, not re-listed here.
    if (rt->kind == K::InlineArray) return inlineArrayBoxable(rt);
    // fix #2915 (§4.7 / §8.6 "Boxing of the unit value"): "The unit type is a
    // value type and can in principle be boxed via the `Object` derivation
    // chain (§8.6) — `var o: Object := ();` … produces a boxed `()`" (§4.7),
    // and §8.1 lists the unit type among the kinds that "derive via boxing".
    // This used to be `return false` with a "deferred" note, so the `Object`
    // slot held the NULL reference: `o is Object` was false and ToString
    // rendered "null" where §8.5 requires "()". Admitting it here is what makes
    // the §28.9 box-release placement see the slot as holding a box, so the
    // wrapper boxUnitValue mints is released at scope end rather than leaked;
    // the minter can build every type this admits (boxUnitValue is total), so
    // the #2796 "admitted but unbuildable" hazard does not arise.
    if (rt->kind == K::Unit) return true;
    // fix #3127 (§8.6 "Boxing of `Range<T>`", v0.252): `Range<T>` is a
    // value-type body record (§9.8) and so is boxable under §8.6's general
    // rule — `var o: Object := r;` produces a boxed Range<T>, and the box
    // vtable's ToString slot dispatches the same renderer the #2661 fix
    // landed for the unboxed `r.ToString()` site. The minter (boxValue)
    // builds the box out of the {i64,i64,i64,i8} struct Range<T> lowers to
    // (rangeStructType in LlvmBackend_Layout.cpp) without per-T code, so the
    // #2796 "admitted but unbuildable" hazard does not arise. Gated through
    // the SHARED `rangeBoxable` predicate so the three lists (isBoxableValueType
    // here, boxVtableFor below, boxDescriptorFor further down) cannot drift —
    // the #2793 lesson that motivates the SINGLE-PREDICATE pattern #2804 used
    // for inline arrays.
    if (rangeBoxable(rt)) return true;
    return false;
}


// §8.6: a declared location whose type triggers boxing of a value-typed source.
bool Emitter::isObjectOrInterfaceTarget(const sema::TypeRef* target) {
    if (!target) return false;
    using K = sema::TypeRef::Kind;
    using P = sema::PrimitiveType;
    if (target->kind == K::Primitive) return target->primitive == P::Object;
    if (target->kind == K::Named && target->declaration)
        return target->declaration->kind == ast::TypeDeclKind::Interface;
    return false;
}


// §8.6: the box descriptor for a value type's type-test target.
llvm::GlobalVariable* Emitter::boxDescriptorFor(const sema::TypeRef* rt) {
    if (!rt) return nullptr;
    // §12.7: "A nullable target tests as its underlying type", and a box holds
    // the value without its nullable wrapper (§8.6).
    rt = boxedTypeOf(rt);
    using K = sema::TypeRef::Kind;
    // §8.6 / §2.5 (#1945): a value-builtin's box descriptor (primBoxDesc_, keyed
    // by the builtin name). Checked FIRST so a builtinClassSym-shaped value-
    // builtin (declaration set but no descArray_ entry) resolves to its box
    // descriptor rather than the `Named && declaration` miss below.
    if (const char* vb = valueBuiltinBoxName(rt)) {
        auto it = primBoxDesc_.find(vb);
        return it != primBoxDesc_.end() ? it->second : nullptr;
    }
    // fix #3127 / fix-forward #10794 (§8.6 "Boxing of `Range<T>`" / §12.7 /
    // §17.4, v0.363): `o is Range<T>` — the same global boxValue stores at
    // vtable[0], so the box and the type-test target agree (minted on demand,
    // keyed structurally, #2001-class).
    //
    // ⚠ WHY THIS ARM IS CHECKED BEFORE THE Named-with-declaration arm BELOW
    // (the #3127 comment placed it AFTER, and that placement made it DEAD):
    // `Range<T>` is a Named kind with a compiler-intrinsic CLASS-symbol
    // declaration, and `declareVtables`'s Pass B creates a `descArray_` entry
    // for EVERY Class/Interface TypeSymbol — the builtin Range class sym among
    // them (`td$Range`). So the Named arm did NOT miss: it resolved the Range
    // CLASS's own descriptor, and the Named arm's early `return` meant this
    // arm was never reached for the one type it was written for.
    //
    // The two descriptors are DIFFERENT globals, and only this one is the
    // box's tag: the box's vtable stores `btd$rngbox$<T>` at slot 0
    // (ensureRangeBoxVtable), while `td$Range` is the class descriptor. The
    // type test compares the box's descriptor chain against the target's
    // (emitIsA), so targeting `td$Range` made `o is Range<int>` answer FALSE
    // for a boxed `Range<int>` — SILENTLY, with no #2775 "dropped" warning,
    // because a descriptor DID resolve. §12.7: "`is T` tests whether a value
    // is an instance of `T`"; §8.6: the boxed Range IS a Range, so the test
    // must be TRUE.
    if (rangeBoxable(rt)) return rangeBoxDescriptor(rt);
    if (rt->kind == K::Named && rt->declaration) {
        auto it = descArray_.find(rt->declaration);
        return it != descArray_.end() ? it->second : nullptr;
    }
    if (rt->kind == K::Primitive) {
        const char* nm = primBoxName(rt->primitive);
        if (!nm) return nullptr;
        auto it = primBoxDesc_.find(nm);
        return it != primBoxDesc_.end() ? it->second : nullptr;
    }
    // fix #2804 (§8.6 "Boxing of inline arrays"): `o is [3]int` — minted on
    // demand, keyed structurally, so the target resolves the same global the
    // box carries at vtable[0].
    if (rt->kind == K::InlineArray) return inlineArrayBoxDescriptor(rt);
    // fix #2915 (§8.6 "Boxing of the unit value"): `o is ()` — the same global
    // boxUnitValue stores at vtable[0], so the box and the target agree.
    if (rt->kind == K::Unit) return unitBoxDescriptor();
    if (isDictEntryRecordTy(rt))
        return llvm::cast<llvm::GlobalVariable>(
            ensureDictEntryBoxVtable(rt)->getInitializer()->getAggregateElement(
                0u));
    return nullptr;
}


// §12.7/§12.9/§17.4 (#1939 leg 2): the per-monomorphization BOX vtable for a
// constructed generic RECORD with concrete type arguments. The shared box
// vtable (boxVtable_, keyed by TypeSymbol) carries ONE descriptor chain per
// declaration, so every instantiation of `Pair<A,B>` boxed into Object was
// runtime-indistinguishable: `o is Pair<string,int>` false-positive-matched a
// boxed `Pair<int,string>` and the follow-on `as` unboxed a wrong layout — the
// #1843/#2001 erasure class on the record surface. This mints a copy of the
// shared vtable whose slot 0 is a chain of:
//   [the per-instantiation chain elements (instanceDescriptorFor — the self
//    identity + substituted interface instantiations), then the SHARED chain
//    elements]
// so a precise target (`is Pair<int,string>`, `is IM<int>`;
// perInstDescriptorForTarget) matches exactly, while the name-resolved SHARED
// descriptor keeps matching (record destructuring `case o of Pair(a,b)`
// resolves by name — §19.3's admitted form on a boxed record). All other
// slots (itmap, Dispose, ToString, Equals, GetHashCode) are the shared
// thunks, unchanged. Cached per descIdentityKey — two boxes of one
// instantiation share the vtable global, which is what boxRecordEqualsThunk's
// self-descriptor comparison keys on. Registered in allVtables_ so
// bz_obj_is_string recognizes the box (§8.6 #417). Returns null for a
// non-record, a non-generic record, or an instantiation with a non-concrete
// (erased) argument — the caller keeps the shared vtable, and the sema
// erasure guards (#2006/#2012/#2018) reject the corresponding tests.
// fix #5068 (§9.1 / §14.1 / stdlib §2.9, v0.307): the per-instantiation itmap
// of a boxed GENERIC record whose `IEquatable<T>.Equals` witness is the
// synthesized `Equals(T)`. Returns `sharedItmap` unchanged whenever there is
// nothing to specialize (no such witness, no IEquatable entry, an unexpected
// shape), so every other record keeps its shared itmap exactly as before.
llvm::Constant* Emitter::specializedIEquatableItmap(
        const sema::TypeSymbol* ts,
        const std::vector<const sema::TypeRef*>& args,
        const std::string& readable, llvm::Constant* sharedItmap) {
    const sema::TypeSymbol* ieq =
        ctx_.builtinInterfaceSymIfCached("IEquatable");
    if (!ieq || !sharedItmap) return sharedItmap;
    const sema::MethodSymbol* eqMs = nullptr;
    for (sema::Symbol* m : ieq->members)
        if (auto* ms = dynamic_cast<sema::MethodSymbol*>(m);
            ms && ms->name == "Equals") {
            eqMs = ms;
            break;
        }
    if (!eqMs || !isSynthesizedIEquatableEquals(eqMs, ts)) return sharedItmap;
    auto kIt = ifaceMethodIndex_.find(eqMs);
    auto dIt = descArray_.find(ieq);
    if (kIt == ifaceMethodIndex_.end() || dIt == descArray_.end())
        return sharedItmap;
    auto* itmapGV = llvm::dyn_cast<llvm::GlobalVariable>(
        sharedItmap->stripPointerCasts());
    auto* itmapArr = itmapGV && itmapGV->hasInitializer()
        ? llvm::dyn_cast<llvm::ConstantArray>(itmapGV->getInitializer())
        : nullptr;
    if (!itmapArr) return sharedItmap;

    std::vector<llvm::Constant*> pairs;
    for (unsigned i = 0; i < itmapArr->getNumOperands(); ++i)
        pairs.push_back(itmapArr->getOperand(i));
    bool swapped = false;
    for (std::size_t i = 0; i + 1 < pairs.size(); i += 2) {
        if (pairs[i]->stripPointerCasts() != dIt->second) continue;
        auto* itabGV = llvm::dyn_cast<llvm::GlobalVariable>(
            pairs[i + 1]->stripPointerCasts());
        auto* itabArr = itabGV && itabGV->hasInitializer()
            ? llvm::dyn_cast<llvm::ConstantArray>(itabGV->getInitializer())
            : nullptr;
        if (!itabArr || kIt->second >= itabArr->getNumOperands()) break;
        std::vector<llvm::Constant*> slots;
        for (unsigned j = 0; j < itabArr->getNumOperands(); ++j)
            slots.push_back(itabArr->getOperand(j));
        // Install the instantiation's substitution around the emit, exactly as
        // boxRecordEqualsThunkFor does for the vtable Equals slot.
        auto savedLLVM = genericSubst_;
        auto savedSema = genericSubstSemaTy_;
        for (std::size_t g = 0; g < ts->genericParams.size() && g < args.size();
             ++g) {
            const sema::Symbol* gp = ts->genericParams[g];
            if (!gp || !args[g]) continue;
            genericSubst_[gp->name] = lowerTypeRef(args[g]);
            genericSubstSemaTy_[gp->name] = args[g];
        }
        slots[kIt->second] = boxRecordIEquatableEqualsThunk(
            ts, "bz$boxieq$" + std::string(ts->name) + "$" + readable);
        genericSubst_ = std::move(savedLLVM);
        genericSubstSemaTy_ = std::move(savedSema);
        auto* itabTy = llvm::ArrayType::get(ptrTy(), slots.size());
        auto* newItab = new llvm::GlobalVariable(
            *module_, itabTy, /*isConstant=*/true,
            llvm::GlobalValue::InternalLinkage,
            llvm::ConstantArray::get(itabTy, slots),
            "itab$box$" + readable + "$IEquatable");
        pairs[i + 1] = llvm::ConstantExpr::getPointerCast(newItab, ptrTy());
        swapped = true;
        break;
    }
    if (!swapped) return sharedItmap;
    auto* itmapTy = llvm::ArrayType::get(ptrTy(), pairs.size());
    auto* newItmap = new llvm::GlobalVariable(
        *module_, itmapTy, /*isConstant=*/true,
        llvm::GlobalValue::InternalLinkage,
        llvm::ConstantArray::get(itmapTy, pairs), "itmap$box$" + readable);
    return llvm::ConstantExpr::getPointerCast(newItmap, ptrTy());
}

llvm::GlobalVariable* Emitter::specializedBoxVtableFor(const sema::TypeRef* rt) {
    if (!rt || rt->kind != sema::TypeRef::Kind::Named || !rt->declaration)
        return nullptr;
    const sema::TypeSymbol* ts = rt->declaration;
    if (ts->kind != ast::TypeDeclKind::Record || ts->genericParams.empty() ||
        rt->genericArgs.size() != ts->genericParams.size())
        return nullptr;
    // Resolve type parameters through the active substitution (a box site
    // inside a monomorphized body sees `Pair<T,int>`), mirroring
    // perInstDescriptorForTarget so box and target resolve the SAME global.
    std::vector<const sema::TypeRef*> args;
    args.reserve(rt->genericArgs.size());
    for (const sema::TypeRef* a : rt->genericArgs)
        args.push_back(types_->substitute(a, genericSubstSemaTy_));
    if (!type_identity::descArgsConcrete(args)) return nullptr;
    std::string key = type_identity::descIdentityKey(ts, args);
    auto cached = specBoxVtable_.find(key);
    if (cached != specBoxVtable_.end()) return cached->second;

    auto sharedVtIt = boxVtable_.find(ts);
    auto sharedDescIt = descArray_.find(ts);
    if (sharedVtIt == boxVtable_.end() || sharedDescIt == descArray_.end())
        return nullptr;
    llvm::GlobalVariable* sharedVt = sharedVtIt->second;
    llvm::GlobalVariable* sharedDesc = sharedDescIt->second;
    if (!sharedVt->hasInitializer() || !sharedDesc->hasInitializer())
        return nullptr;
    llvm::GlobalVariable* pid = instanceDescriptorFor(ts, args);
    if (!pid || pid == sharedDesc || !pid->hasInitializer()) return nullptr;

    std::string readable;
    {
        auto tmp = std::make_unique<sema::TypeRef>();
        tmp->kind = sema::TypeRef::Kind::Named;
        tmp->declaration = const_cast<sema::TypeSymbol*>(ts);
        for (const sema::TypeRef* a : args)
            tmp->genericArgs.push_back(const_cast<sema::TypeRef*>(a));
        readable = descReadableMangle(tmp.get());
        types_->adopt(std::move(tmp));
    }

    // The box chain: per-inst elements first, then the shared elements, then
    // the terminator. Copying stops at each source's own terminator (a null
    // element ends emitIsA's walk, so none may appear mid-array).
    std::vector<llvm::Constant*> chain;
    auto appendElems = [&](llvm::GlobalVariable* src) {
        auto* arr =
            llvm::dyn_cast<llvm::ConstantArray>(src->getInitializer());
        if (!arr) return;
        for (unsigned i = 0; i < arr->getNumOperands(); ++i) {
            llvm::Constant* el = arr->getOperand(i);
            if (el->isNullValue()) break;
            chain.push_back(el);
        }
    };
    appendElems(pid);
    appendElems(sharedDesc);
    chain.push_back(llvm::ConstantPointerNull::get(ptrTy()));
    auto* chainTy = llvm::ArrayType::get(ptrTy(), chain.size());
    auto* chainGV = new llvm::GlobalVariable(
        *module_, chainTy, /*isConstant=*/true,
        llvm::GlobalValue::InternalLinkage,
        llvm::ConstantArray::get(chainTy, chain), "btd$box$" + readable);

    auto* vtArr =
        llvm::dyn_cast<llvm::ConstantArray>(sharedVt->getInitializer());
    if (!vtArr || vtArr->getNumOperands() == 0) return nullptr;
    std::vector<llvm::Constant*> vtElems;
    vtElems.reserve(vtArr->getNumOperands());
    for (unsigned i = 0; i < vtArr->getNumOperands(); ++i)
        vtElems.push_back(vtArr->getOperand(i));
    vtElems[0] = chainGV;
    // #2176 (§9.1/§9.6, spec v0.226): swap the shared (template-erased)
    // Equals/GetHashCode thunks for PER-INSTANTIATION ones compiled under the
    // substituted genericSubst_, so a type-parameter field compares/hashes
    // through its concrete (instantiated) layout, not the erased i32 template
    // slot. Without this, two same-value boxed `Pair<string,int>("ab",2)`
    // compared the low 32 bits of two distinct "ab" allocations and reported
    // unequal. Non-record boxes never reach here (the record gate above), and
    // the slot indices match the shared vtable built in declareVtables.
    if (kEqualsSlot < vtElems.size())
        vtElems[kEqualsSlot] = boxRecordEqualsThunkFor(ts, args, readable);
    if (kGetHashCodeSlot < vtElems.size())
        vtElems[kGetHashCodeSlot] = boxRecordHashThunkFor(ts, args, readable);
    vtElems[kBoxPayloadOwnerSlot] = boxPayloadOwner(rt);
    // fix #5068 (§9.1 / §14.1 / stdlib §2.9, v0.307): the same swap for the
    // `IEquatable<T>.Equals` itable slot when its witness is the synthesized
    // `Equals(T)`. The shared itmap's thunk (Pass C) was compiled against the
    // TEMPLATE layout, so dispatch through an `IEquatable<Pair<string>>`
    // compared the erased i32 placeholders of two string pointers and answered
    // False for equal values. Copy the itmap, and in the IEquatable itab only
    // replace that one slot with a thunk compiled under this instantiation.
    if (vtElems.size() > 1)
        vtElems[1] = specializedIEquatableItmap(ts, args, readable, vtElems[1]);
    auto* vtTy = llvm::ArrayType::get(ptrTy(), vtElems.size());
    // fix #10782 (§2.8.3 rule 4, §8.6, v0.363): the per-instantiation BOX
    // vtable of a generic record is PROGRAM-WIDE (linkonce_odr), like the
    // `td$<inst>` per-instantiation descriptor (#3359) whose chain this
    // vtable's slot 0 carries: the box's Equals slot compares word 0 — the
    // vtable — against the other box's word 0, so two boxes of one `Gen<int>`
    // minted in DIFFERENT modules must carry the SAME vtable address or the
    // comparison answers FALSE where the single-module twin answers TRUE
    // (§2.8.3 rule 4: one runtime type identity, whichever artifact produced
    // the value). The name is the instantiation's readable mangle QUALIFIED BY
    // THE RECORD'S DECLARING MODULE (`bvt$box$<module>.<Type>_<args>` — the
    // shape the non-generic record's exported vtable already uses, #2797's
    // `bvt$box$<module>.<Type>`), which every module computes identically
    // from the TYPE (both sides read the type's declaring module, so the
    // importer's copy of a `MA.Gen<int>` is named after MA too), so the
    // linker ODR-merges the copies into one address; the copies' slot bodies
    // differ only in the per-module helper thunks they name, and the merged
    // copy is the one both modules dispatch through.
    //
    // fix-forward #10782 round 1 (§2.8.3 rule 3, v0.363): the module
    // qualifier is what makes that merge SAFE. An unqualified
    // `bvt$box$<Type>_<args>` merged the box vtables of TWO UNRELATED types
    // — §2.8.3 rule 3: "two modules each declaring a public type of the same
    // name declare two unrelated types" — and the merged copy kept ONE
    // module's layout-dependent `Equals` thunk, which the other module's
    // (smaller) box was then compared through: an out-of-bounds read of the
    // payload (MEASURED: SIGSEGV, exit 139). Rule 4 applies PER TYPE; these
    // are two types, so they must not share one vtable. The remedy is local:
    // qualify the name with the DECLARING module, so the two unrelated
    // declarations mint two different globals while the legitimate
    // cross-module merge (ONE `Gen<int>`, declared in MA, boxed in MA and in
    // the importer MB) still happens — both sides compute the name from the
    // type, whose declaring module is MA on both sides.
    //
    // fix #10782 round 2 (§2.8.3 rule 3, v0.363): the module qualifier alone
    // is still COARSER than the identity. Rule 3 identifies a type by "its
    // declaring module name, its qualified type name (including any
    // enclosing-type path ...), and its generic arity; a constructed generic
    // type is identified by its generic's identity plus the identities of its
    // arguments" — and `readable` (descReadableMangle) spells the head and
    // every argument by its SIMPLE name. So ONE module holding a top-level
    // `Gen<T>` and a nested `Outer.Gen<T>`, or two nested `Gen<T>`s, or
    // `Gen<Outer1.X>` beside `Gen<Outer2.X>`, still minted ONE linkonce_odr
    // name for two types, and the merged copy ran one type's layout-dependent
    // Equals thunk against the other type's box (MEASURED: an 8-byte read
    // past a 24-byte block, SIGSEGV; with equal layouts, `True` where rule 3
    // requires `False`). The name is now the instantiation's FULL rule-3
    // identity — the head by `mangledTypeName` (module + enclosing path +
    // arity) and each argument by its own identity (`typeIdentitySpelling`, an
    // encoding injective over the shapes that reach it — round 3), so every module still computes the same
    // name for the same type and the legitimate merge survives.
    //
    // fix #10833: each argument is spelled by `typeIdentitySpelling` — the
    // injective encoding documented there (shared with the itab key).
    std::string vtName = "bvt$box$" + type_identity::mangledTypeName(ts);
    for (const sema::TypeRef* a : args) {
        vtName += "$";
        vtName += type_identity::typeIdentitySpelling(a);
    }
    auto* vtGV = new llvm::GlobalVariable(
        *module_, vtTy, /*isConstant=*/true,
        llvm::GlobalValue::LinkOnceODRLinkage,
        llvm::ConstantArray::get(vtTy, vtElems), vtName);
    allVtables_.push_back(vtGV);  // §8.6 #417: bz_obj_is_string discriminator
    specBoxVtable_[key] = vtGV;
    return vtGV;
}

// The entry is a record without a declaration, so its box vtable is minted from
// the type alone, on demand. Vtable and descriptor are named by the type's full
// identity and are one per program (§2.8.3 rule 4): a box made in one module
// answers another module's type test, and no two types share a name.
llvm::GlobalVariable* Emitter::ensureDictEntryBoxVtable(
        const sema::TypeRef* rt) {
    const std::string id = type_identity::typeIdentitySpelling(rt);
    if (llvm::GlobalVariable* minted = module_->getNamedGlobal("bvt$box$" + id))
        return minted;
    llvm::Type* payloadTy = lowerTypeRef(rt);
    auto thunk = [&](const char* prefix, llvm::Type* retTy,
                     llvm::function_ref<llvm::Value*(llvm::Value*)> body) {
        auto* fn = llvm::Function::Create(
            llvm::FunctionType::get(retTy, {ptrTy()}, /*isVarArg=*/false),
            llvm::Function::InternalLinkage, prefix + id, module_.get());
        auto* entry = llvm::BasicBlock::Create(llvm_, "entry", fn);
        ThunkScope scope(currentFn_, builder_, fn, entry);
        ThunkUnwindIsolation unwindIso(*this);
        llvm::Value* payload = builder_.CreateGEP(
            ptrTy(), fn->getArg(0), {builder_.getInt32(2)}, "de.pay");
        builder_.CreateRet(body(builder_.CreateLoad(payloadTy, payload, "de")));
        return fn;
    };
    auto constant = [&](const std::string& name,
                        const std::vector<llvm::Constant*>& elems) {
        auto* ty = llvm::ArrayType::get(ptrTy(), elems.size());
        return new llvm::GlobalVariable(
            *module_, ty, /*isConstant=*/true,
            llvm::GlobalValue::LinkOnceODRLinkage,
            llvm::ConstantArray::get(ty, elems), name);
    };
    auto* null = llvm::ConstantPointerNull::get(ptrTy());
    // The chain is the type itself: it implements no interface a box reaches.
    llvm::GlobalVariable* desc = constant("btd$box$" + id, {null, null});
    desc->setInitializer(llvm::ConstantArray::get(
        llvm::cast<llvm::ArrayType>(desc->getValueType()), {desc, null}));

    std::vector<llvm::Constant*> slots(kBoxVTableSlots, null);
    slots[0] = desc;
    slots[1] = constant("itmap$box$" + id, {null});
    if (builtinDisposeFn_) slots[2] = builtinDisposeFn_;
    slots[kToStringSlot] = thunk("bz$boxtostr$", ptrTy(), [&](llvm::Value* v) {
        return emitValueToString(v, rt);
    });
    slots[kEqualsSlot] = boxEqualsThunkOver(
        "bz$boxeq$" + id, payloadTy, [&](llvm::Value* a, llvm::Value* b) {
            return emitValueEquality(a, b, rt);
        });
    slots[kGetHashCodeSlot] =
        thunk("bz$boxhash$", i32(),
              [&](llvm::Value* v) { return emitValueHashCode(v, rt); });
    slots[kBoxPayloadOwnerSlot] = boxPayloadOwner(rt);
    llvm::GlobalVariable* vt = constant("bvt$box$" + id, slots);
    allVtables_.push_back(vt);  // §8.6 #417: bz_obj_is_string discriminator
    return vt;
}

const sema::TypeRef* Emitter::boxedTypeOf(const sema::TypeRef* rt) {
    rt = types_->substitute(rt, genericSubstSemaTy_);
    if (!rt || !rt->nullable) return rt;
    auto present = std::make_unique<sema::TypeRef>(*rt);
    present->nullable = false;
    return types_->adopt(std::move(present));
}


// §8.6 / §37.8 (v0.376): a box owns what its value owns. Its payload is a copy of the
// value's bytes, so `boxValue` takes a reference of its own on every `string`
// and function value in it, at any depth (`ComponentPlan::everyLeaf`), and this
// thunk gives them back when the last reference to the box ends. Null when the
// value holds none. Built once per type and module.
llvm::Constant* Emitter::boxPayloadOwner(const sema::TypeRef* rt) {
    const sema::TypeRef* boxed = boxedTypeOf(rt);
    const ComponentPlan plan = componentPlanOf(boxed);
    if (!plan.everyLeaf) return llvm::ConstantPointerNull::get(ptrTy());
    const std::string name =
        "bz$boxown$" + type_identity::typeIdentitySpelling(boxed);
    if (llvm::Function* fn = module_->getFunction(name)) return fn;
    auto* fn = llvm::Function::Create(
        llvm::FunctionType::get(llvm::Type::getVoidTy(llvm_), {ptrTy()},
                                /*isVarArg=*/false),
        llvm::Function::InternalLinkage, name, module_.get());
    auto* entry = llvm::BasicBlock::Create(llvm_, "entry", fn);
    ThunkScope scope(currentFn_, builder_, fn, entry);
    ThunkUnwindIsolation unwindIso(*this);
    llvm::Value* payload = builder_.CreateGEP(
        ptrTy(), fn->getArg(0), {builder_.getInt32(2)}, "box.valptr");
    emitPlanLeaves(payload, plan, RcKind::Aggregate, LeafOp::Release);
    builder_.CreateRetVoid();
    return fn;
}


// §8.6: the box vtable for a boxable value type.
llvm::GlobalVariable* Emitter::boxVtableFor(const sema::TypeRef* rt) {
    if (!rt) return nullptr;
    rt = boxedTypeOf(rt);
    using K = sema::TypeRef::Kind;
    // §8.6 / §2.5 (#1945): a value-builtin's box vtable (primBoxVtable_, keyed by
    // the builtin name). Checked FIRST so boxValue finds a vtable for a value-
    // builtin source and produces a proper box (rather than the no-op that left
    // the raw scalar in an Object slot).
    if (const char* vb = valueBuiltinBoxName(rt)) {
        auto it = primBoxVtable_.find(vb);
        return it != primBoxVtable_.end() ? it->second : nullptr;
    }
    // fix #3127 (§8.6 "Boxing of `Range<T>`"): Range<T> is a Named kind with
    // a builtin class-symbol declaration, but is NOT in boxVtable_ (only
    // user-declared records and enums populate that map). The per-T
    // structurally-keyed vtable is minted on demand and must be checked
    // BEFORE the Named-with-declaration branch below — otherwise that branch
    // returns nullptr (no entry for the Range builtin class sym) and the
    // box would never be built. Gated by the same rangeBoxable predicate
    // isBoxableValueType uses.
    if (rangeBoxable(rt)) return ensureRangeBoxVtable(rt);
    if (rt->kind == K::Named && rt->declaration) {
        // #1939 leg 2: a constructed generic record boxes with its
        // per-monomorphization vtable (precise slot-0 chain); shared otherwise.
        if (llvm::GlobalVariable* sv = specializedBoxVtableFor(rt)) return sv;
        auto it = boxVtable_.find(rt->declaration);
        return it != boxVtable_.end() ? it->second : nullptr;
    }
    if (rt->kind == K::Primitive) {
        const char* nm = primBoxName(rt->primitive);
        if (!nm) return nullptr;
        auto it = primBoxVtable_.find(nm);
        return it != primBoxVtable_.end() ? it->second : nullptr;
    }
    // fix #2804 (§8.6 "Boxing of inline arrays"): a non-owning `[N]T` boxes with
    // an on-demand, structurally-keyed vtable. Gated by the SAME predicate
    // isBoxableValueType uses, so boxValue never leaves an admitted value
    // unboxed (which would hand raw array bytes to the §28.9 box-release path).
    if (rt->kind == K::InlineArray) return ensureInlineArrayBoxVtable(rt);
    // fix #2915 (§8.6 "Boxing of the unit value"): the ONE unit box vtable.
    // Gated by the same predicate isBoxableValueType uses (Kind::Unit), so
    // boxValue never leaves an admitted unit unboxed.
    if (rt->kind == K::Unit) return ensureUnitBoxVtable();
    if (isDictEntryRecordTy(rt)) return ensureDictEntryBoxVtable(rt);
    // §4.16 / §8.6 (#970): span types box into IReadOnlySpan<T>.
    if (isSpanLikeTypeName(rt)) {
        llvm::Type* elemTy = i32();  // fallback: int element
        if (!rt->genericArgs.empty()) {
            llvm::Type* et = lowerTypeRef(rt->genericArgs[0]);
            if (et) elemTy = et;
        }
        return ensureSpanBoxVtable(elemTy, rt->headName());
    }
    return nullptr;
}

std::string Emitter::methodRefIdentityKey(sema::MethodSymbol* ms) {
    std::string key = functionName(ms) + "(";
    for (sema::Symbol* p : ms->params) {
        auto* ps = dynamic_cast<sema::ParameterSymbol*>(p);
        if (ps && !ps->modifier.empty()) {
            key += std::string(ps->modifier);
            key += ' ';
        }
        key += type_identity::mangleTypeRefForSymbol(paramTypeOf(p));
        key += ',';
    }
    key += ')';
    return key;
}

std::string Emitter::fnSigIdentityKey(const sema::TypeRef* t, bool top) {
    if (!t) return "v";
    using K = sema::TypeRef::Kind;
    std::string s;
    switch (t->kind) {
        case K::Function:
            s = "(";
            for (std::size_t i = 0; i < t->funcParams.size(); ++i) {
                if (i) s += ",";
                if (!t->funcParams[i].modifier.empty())
                    s += std::string(t->funcParams[i].modifier) + " ";
                s += fnSigIdentityKey(t->funcParams[i].type, false);
            }
            s += ")->";
            if (t->funcReturnOwned) s += "owned ";
            s += fnSigIdentityKey(t->funcReturn, false);
            break;
        case K::Named:
            if (t->declaration) {
                // fix #10915 (§12.7 / §2.8.3 rule 3): a prelude type is one
                // type in every module.
                s = type_identity::identityTypeName(t->declaration);
            } else {
                s = std::string(!t->aliasResolvedHead.empty()
                                    ? t->aliasResolvedHead
                                : !t->importedName.empty()
                                    ? t->importedName
                                    : t->headName());
            }
            if (!t->genericArgs.empty()) {
                s += "<";
                for (std::size_t i = 0; i < t->genericArgs.size(); ++i) {
                    if (i) s += ",";
                    s += fnSigIdentityKey(t->genericArgs[i], false);
                }
                s += ">";
            }
            break;
        case K::InlineArray:
            s = "[" + std::to_string(t->arraySizeValue) +
                (t->arrayOwned ? " owned" : "") + "]" +
                fnSigIdentityKey(t->arrayElement, false);
            break;
        default: {
            // Primitive / Unit: the linker spelling is already injective;
            // spell the nullability below, uniformly.
            sema::TypeRef bare = *t;
            bare.nullable = false;
            s = type_identity::mangleTypeRefForSymbol(&bare);
            break;
        }
    }
    if (t->nullable && !(top && t->kind == K::Function)) s += "?";
    return s;
}

llvm::Constant* Emitter::fnSigDescriptorFor(const sema::TypeRef* fnTy) {
    std::string key = "?";
    std::string rendered = "System.Object";
    if (fnTy && fnTy->kind == sema::TypeRef::Kind::Function) {
        if (!genericSubstSemaTy_.empty())
            fnTy = types_->substitute(fnTy, genericSubstSemaTy_);
        key = fnSigIdentityKey(fnTy, /*top=*/true);
        sema::TypeRef bare = *fnTy;
        bare.nullable = false;
        rendered = spec85TypeRefQualifiedName(&bare);
    }
    auto it = fnSigDescs_.find(key);
    if (it != fnSigDescs_.end()) return it->second;
    // An injective, linker-safe spelling of the key.
    std::string sym = "bz$fnsig$";
    static const char* hex = "0123456789abcdef";
    for (unsigned char c : key) {
        if (std::isalnum(c) || c == '_' || c == '.') {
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
    auto* arrTy = llvm::ArrayType::get(ptrTy(), 1);
    auto* gv = new llvm::GlobalVariable(
        *module_, arrTy, /*isConstant=*/true,
        llvm::GlobalValue::LinkOnceODRLinkage,
        llvm::ConstantArray::get(arrTy, {nameStr}), sym);
    fnSigDescs_[key] = gv;
    return gv;
}

bool Emitter::isSynthesizedIEquatableEquals(const sema::MethodSymbol* ms,
                                            const sema::TypeSymbol* rec) {
    if (!ms || !rec || ms->name != "Equals" || ms->params.size() != 1)
        return false;
    const sema::TypeSymbol* ieq =
        ctx_.builtinInterfaceSymIfCached("IEquatable");
    if (!ieq || ms->parent != ieq) return false;
    return recordIsAutoBearing(rec) && !witnesses_->findInterfaceImpl(rec, ms);
}

llvm::Function* Emitter::ensureIfaceCmpThunk(const sema::TypeRef& elemTy,
                                             sema::MethodSymbol* cmpMs) {
    const sema::TypeSymbol* elemIface = elemTy.declaration;
    if (!elemIface || !cmpMs) return nullptr;
    auto descIt = descArray_.find(cmpMs->parent);
    auto idxIt = ifaceMethodIndex_.find(cmpMs);
    if (descIt == descArray_.end() || idxIt == ifaceMethodIndex_.end())
        return nullptr;
    // fix #11045 (§14.2 *Interface conformance* rule 3 / §11.1, v0.368): the
    // element is ordered by its witness of `IComparable<element>`. The
    // implementing class may list `IComparable` at other types too, and the
    // shared entry is the first of them, so the table is selected by the key
    // of this instantiation (the lookup falls back to the shared entry for a
    // class that has one instantiation). The element type is read at the
    // instantiation being emitted, and a generic element interface has one
    // thunk for each of its instantiations: `J<int>` and `J<string>` read
    // different tables.
    sema::TypeRef self;
    self.kind = sema::TypeRef::Kind::Named;
    self.declaration = const_cast<sema::TypeSymbol*>(elemIface);
    if (!elemIface->genericParams.empty())
        if (const sema::TypeRef* at =
                types_->substitute(&elemTy, genericSubstSemaTy_);
            at && at->declaration == elemIface)
            self.genericArgs = at->genericArgs;
    // Null when the element's type arguments are not concrete (an erased
    // body): no instantiation is named there, and the shared entry is read.
    llvm::GlobalVariable* instKey = ifaceInstItabKey(cmpMs->parent, {&self});
    std::string thunkName =
        std::string("bz$ifacecmp$") +
        (elemIface->genericParams.empty()
             ? type_identity::mangledTypeName(elemIface)
             : type_identity::typeIdentitySpelling(&self));
    if (llvm::Function* existing = module_->getFunction(thunkName))
        return existing;
    auto* thunkTy =
        llvm::FunctionType::get(i32(), {ptrTy(), ptrTy()}, false);
    auto* fn = llvm::Function::Create(
        thunkTy, llvm::Function::InternalLinkage, thunkName, module_.get());
    auto* bb = llvm::BasicBlock::Create(llvm_, "entry", fn);
    llvm::IRBuilder<> tb(bb);
    // Each argument is a ptr* — a pointer to the element slot in the array
    // buffer (the bz_array_sort comparator ABI the other thunks use).
    llvm::Value* aPtr = tb.CreateLoad(ptrTy(), &*fn->arg_begin());
    llvm::Value* bPtr =
        tb.CreateLoad(ptrTy(), &*std::next(fn->arg_begin()));
    // §13 itable dispatch: vptr = a[0]; itmap = vptr[1];
    // itab = bz_itable_lookup(itmap, td$I); fnPtr = itab[k].
    llvm::Value* vptr = tb.CreateLoad(ptrTy(), aPtr);
    llvm::Value* itmap = tb.CreateLoad(
        ptrTy(), tb.CreateGEP(ptrTy(), vptr, {tb.getInt32(1)}));
    llvm::Value* itab = nullptr;
    if (instKey) {
        auto* instLookupFn = runtime_.declare(
            "bz_itable_lookup_inst", ptrTy(), {ptrTy(), ptrTy(), ptrTy()});
        itab = tb.CreateCall(
            llvm::FunctionType::get(ptrTy(), {ptrTy(), ptrTy(), ptrTy()},
                                    false),
            instLookupFn, {itmap, instKey, descIt->second}, "itab");
    } else {
        auto* lookupFn =
            runtime_.declare("bz_itable_lookup", ptrTy(), {ptrTy(), ptrTy()});
        itab = tb.CreateCall(
            llvm::FunctionType::get(ptrTy(), {ptrTy(), ptrTy()}, false),
            lookupFn, {itmap, descIt->second}, "itab");
    }
    llvm::Value* fnPtr = tb.CreateLoad(
        ptrTy(),
        tb.CreateGEP(ptrTy(), itab, {tb.getInt32(idxIt->second)}), "ifn");
    auto* cmpToTy =
        llvm::FunctionType::get(i32(), {ptrTy(), ptrTy()}, false);
    tb.CreateRet(tb.CreateCall(cmpToTy, fnPtr, {aPtr, bPtr}));
    return fn;
}

Emitter::ThunkUnwindIsolation::ThunkUnwindIsolation(Emitter& em)
    : e(em), disposeStack(std::move(em.disposeStack_)),
      unwindTarget(em.unwindTarget_), propagateBB(em.propagateBB_),
      currentCaughtExc(em.currentCaughtExc_),
      unwindScopeDepth(em.unwindScopeDepth_), diverged(em.diverged_) {
    em.disposeStack_.clear();
    em.unwindTarget_ = nullptr;
    em.propagateBB_ = nullptr;
    em.currentCaughtExc_ = nullptr;
    em.unwindScopeDepth_ = 0;
    em.diverged_ = false;
}

Emitter::ThunkUnwindIsolation::~ThunkUnwindIsolation() {
    e.disposeStack_ = std::move(disposeStack);
    e.unwindTarget_ = unwindTarget;
    e.propagateBB_ = propagateBB;
    e.currentCaughtExc_ = currentCaughtExc;
    e.unwindScopeDepth_ = unwindScopeDepth;
    e.diverged_ = diverged;
}

llvm::Function* Emitter::ensurePositionalFieldGetterFn(const sema::TypeSymbol* cls,
                                                       const sema::FieldSymbol* fs) {
    if (auto it = posFieldGetterFns_.find(fs);
        it != posFieldGetterFns_.end())
        return it->second;
    llvm::StructType* rst = classStruct(cls);
    auto idxIt = fieldIndex_.find(const_cast<sema::FieldSymbol*>(fs));
    if (!rst || idxIt == fieldIndex_.end()) return nullptr;
    llvm::Type* retTy = rst->getElementType(idxIt->second);
    auto* fnTy = llvm::FunctionType::get(retTy, {ptrTy()}, false);
    auto* fn = llvm::Function::Create(
        fnTy, llvm::GlobalValue::InternalLinkage,
        "bz$posfield$" + std::string(cls->name) + "$" +
            std::string(fs->name) + "$get",
        *module_);
    posFieldGetterFns_[fs] = fn;
    auto* entryBB = llvm::BasicBlock::Create(llvm_, "entry", fn);
    auto* savedFn = currentFn_;
    auto savedBB = builder_.GetInsertBlock();
    auto savedIP = savedBB ? builder_.GetInsertPoint()
                           : decltype(savedBB->begin()){};
    currentFn_ = fn;
    builder_.SetInsertPoint(entryBB);
    llvm::Value* thisPtr = &*fn->args().begin();
    llvm::Value* slot =
        builder_.CreateStructGEP(rst, thisPtr, idxIt->second);
    builder_.CreateRet(builder_.CreateLoad(retTy, slot));
    currentFn_ = savedFn;
    if (savedBB) builder_.SetInsertPoint(savedBB, savedIP);
    return fn;
}

bool Emitter::callableInfo(const sema::MethodSymbol* ms, CallableInfo& out) {
    if (auto* md = dynamic_cast<const ast::MethodDecl*>(ms->decl)) {
        out = {md, &md->params, md->returnType.get(), md->bodyKind,
               md->exprBody.get(), &md->stmts};
        return true;
    }
    if (auto* od = dynamic_cast<const ast::OperatorDecl*>(ms->decl)) {
        out = {nullptr, &od->params, od->returnType.get(), od->bodyKind,
               od->exprBody.get(), &od->stmts};
        return true;
    }
    return false;
}

bool Emitter::isVirtual(const sema::MethodSymbol* ms) {
    for (auto mod : ms->modifiers) {
        if (mod == "virtual" || mod == "override" || mod == "abstract")
            return true;
    }
    return false;
}

// fix #10785 (§12.1 / §2.8.2 / §2.8.3 rule 4, v0.363): this IMPORTED
// method is a VTABLE-SLOT PLACEHOLDER — the exporter carried it to hold
// its slot, and its signature names a NON-EXPORTED type the importer
// cannot reconstruct. The member is not callable from the consumer's
// source (§13.1 keeps its visibility) and the consumer cannot name the
// type in its signature, so it can neither call nor override it; but its
// SLOT must still hold the exporter's implementation, which the
// exporter's own `this.M(...)` reads on a consumer's derived instance.
// `declareImportedFunctions` therefore declares it under the exporter's
// linkage name with an opaque function type, lowering no signature type.
bool Emitter::isVtableSlotPlaceholder(const sema::MethodSymbol* ms) {
    for (auto mod : ms->modifiers) {
        if (mod == "vslot") return true;
    }
    return false;
}

bool Emitter::isVirtualProperty(const sema::PropertySymbol* ps) {
    if (!ps || ps->isIndexer) return false;
    for (auto mod : ps->modifiers) {
        if (mod == "static") return false;
        if (mod == "virtual" || mod == "override" || mod == "abstract")
            return true;
    }
    // An interface property is implicitly virtual (§13 / §23).
    return ps->parent && ps->parent->kind == ast::TypeDeclKind::Interface;
}

bool Emitter::isVirtualIndexer(const sema::PropertySymbol* ps) const {
    if (!ps || !ps->isIndexer) return false;
    for (auto mod : ps->modifiers) {
        if (mod == "static") return false;
        if (mod == "virtual" || mod == "override" || mod == "abstract")
            return true;
    }
    return ps->parent && ps->parent->kind == ast::TypeDeclKind::Interface;
}

// #2449 (§11.2/§23.4, v0.235): can `ps` actually be installed as an
// interface-indexer itable slot? A LOCAL indexer (real `ast::PropertyDecl`)
// always can — `ensureIndexerGetterFn`/`-SetterFn` build its body from
// the AST. An IMPORTED indexer (`ps->decl == nullptr` — ModuleLoader
// reconstructs no AST, mirrors Property's #503 limitation) can ONLY
// through #2414's non-virtual external-stub ABI
// (`declareImportedIndexerGetters`/`-Setters`,
// `bz$<Class>$idxget$<arity>`/`$idxset$<arity>`) — those two functions
// themselves skip a VIRTUAL or interface-declared indexer (dispatches
// through a vtable/itable slot instead, not this direct-call ABI), so
// this predicate excludes the identical shape rather than reporting a
// candidate that would silently find no entry in
// importedIndexerGetterFns_/-SetterFns_ (see `indexerItableAccessor`,
// LlvmBackend_Setup.cpp, which resolves the actual function once a
// candidate passes this gate). `findIndexer` (LlvmBackend_Assign.cpp)
// is the sole caller.
//
// #3204 (§11.2 / §23.4 / §2.8.2 clause 1 / §2.8.3 rule 4, v0.254): the
// VIRTUAL / OVERRIDE half of the exclusion is now lifted. Fix #3190
// added a vtable-forward thunk (`importedVirtualAccessorSlotFn`,
// LlvmBackend_Assign.cpp:5372) that emits a small forwarder for an
// imported virtual / override accessor — it loads the
// `vt$<Owner>` slot and tail-calls it, so the itable-slot gets a
// real function instead of `ConstantPointerNull`. The sema mirror
// (`candWireable`, TypeResolution_Checks.cpp) is widened identically
// in this commit, so the sema gate and the codegen resolver agree
// on which candidates are wireable. Abstract stays excluded: an
// abstract member has no body in the exporter, so its own
// `vt$<Owner>` slot is legitimately null and the forwarder would
// forward into the same null-call crash #2438 exists to prevent at
// the sema gate. An interface-declared indexer is still excluded
// too (interfaces themselves don't satisfy interface obligations
// through class receivers).
bool Emitter::indexerCandidateWireable(const sema::PropertySymbol* ps) const {
    if (!ps) return false;
    if (dynamic_cast<const ast::PropertyDecl*>(ps->decl)) return true;
    if (ps->decl) return false;  // defensive: not a PropertyDecl either
    for (auto mod : ps->modifiers)
        if (mod == "abstract") return false;
    return !(ps->parent &&
             ps->parent->kind == ast::TypeDeclKind::Interface);
}

// #481 / §23: does this property declare a setter? An auto-property without
// a `readonly`/`private set` restriction has both; an expression-bodied or
// block getter-only property has only a getter. Checked off the PropertyDecl
// so it matches across base/override (the override must match the base's
// accessor set per §12.1).
//
// fix #2406 (§23 / §11.2 / §2.8.2 / §2.8.3 rule 4, v0.235): `ps->decl` is
// unconditionally null for an IMPORTED PropertySymbol (ModuleLoader never
// reconstructs an ast::PropertyDecl for a body-less imported declaration).
// Called on an IMPORTED INTERFACE's own PropertySymbol (to decide whether
// declareVtables's Pass 0/its import-mirror should reserve an itable
// setter slot at all, and whether Pass D should attempt to fill one),
// this used to unconditionally return `false`, so NO setter slot was ever
// reserved for a read-write property declared on an imported interface —
// `b.Name := v` through such a reference silently no-op'd even when the
// implementing class and its setter were entirely local (#2400's own
// declareImportedPropertySetters comment flags this exact gate as "filed
// separately" — this is that follow-up).
//
// Fall back to `ctx_.importedPropertyHasSetter(ps)` — the MetaMember::
// hasSetter bit #2400 added (ModuleMetadata.hpp) and already threads
// builder -> loader -> this same SemaContext side table for its own
// (non-interface, direct cross-module set) shape. `ps->modifiers` alone is
// NOT sufficient here: on a BLOCK-form property, `readonly` is a compile
// error whether or not a `set` arm is present (Bezel_Language_Spec.md
// §22.3/§23.1, v0.235 — "on a block form declaring a setter it is
// contradictory and likewise an error", and equally an error on a
// get-only block form since the shape already expresses read-onlyness),
// so a get-only block-form interface property and a read-write auto-form
// interface property are INDISTINGUISHABLE by modifiers alone — a naive
// "no `readonly`" fallback would wrongly reserve a setter slot for the
// former, and Pass D would fill it with ConstantPointerNull (no real
// setter exists to find), planting the #2387 null-itable-slot SIGSEGV
// shape on any write attempt. The real hasSetter bit (computed at EXPORT
// time from the actual PropertyDecl shape) has no such ambiguity.
bool Emitter::propertyHasSetter(const sema::PropertySymbol* ps) {
    return sema::propertyAccessorShape(ps, ctx_).hasSetter;
}

// fix #3119 (spec §8.5, v0.252; stdlib §2.13 rule 1 + rule 2): the module
// path component of §8.5's qualified-name default for a reserved BUILT-IN
// CLASS — `ts->moduleName` is empty for a synthetic builtin (built by
// `SemaContext::builtinClassSym`, no ast::TypeDecl), so #2934's helper above
// renders the bare name (e.g. "Mutex"). This consults the module-path table
// in `common::BuiltinRegistry` instead, returning "System.Threading" for
// `Mutex`, "System.Collections.Generic" for `Array`, etc., or an empty
// string_view when `ts->name` is not a reserved built-in class.
//
// Keyword-aliased primitives (`int`, `string`, …) and built-in INTERFACE
// heads deliberately return empty here; their renderings are governed by
// stdlib §2.13 rule 2 (keyword lowercase) and rule 1 (interfaces do not
// render their own name) respectively. The §8.5 keyword-alias spelling is
// the keyword itself (e.g. "int"), and an interface head has no name-only
// default — a class-typed receiver's default is the runtime class's name.
//
// ⚠ NOT a stand-alone §8.5 helper: every caller composes it with
// `spec85QualifiedTypeName`'s `moduleName + "." + name` join, so the
// spelling stays one literal across all eight §8.5 emission sites.
std::string_view Emitter::spec85BuiltinModuleName(const sema::TypeSymbol* ts) {
    if (!ts) return {};
    // `ts->moduleName` is the user-side path for declared classes
    // (#1488); a synthetic builtin (`ts->decl == nullptr`, the shape
    // `SemaContext::builtinClassSym` builds) has an empty `moduleName`,
    // so the table below is the only authority for it. An IMPORTED user
    // class has `ts->decl == nullptr` BUT a populated `moduleName`
    // (#2997), and the `moduleName.empty()` guard above routes THAT
    // shape through `spec85QualifiedTypeName`'s ordinary user-class
    // path — never through this lookup.
    if (!ts->moduleName.empty()) return {};
    // `name` is the simple identifier; for a generic INSTANTIATION the
    // head symbol's `name` is the declaration's bare name ("Array",
    // "Dictionary", …), which is what the table keys on.
    std::string_view n(ts->name);
    // Keyword aliases and interface heads have no module path here.
    if (common::isKeywordAliasBuiltinName(n)) return {};
    return common::builtinClassModulePathOf(n);
}

// fix #3119 (spec §8.5, v0.252; stdlib §2.13 rule 1): the `Type.FullName`
// rendering for a reserved built-in class — the `<module>.<name>` form
// the table in `common::BuiltinRegistry` supplies. Returns "Mutex" (the
// bare identifier) when `ts->name` is NOT in the table, preserving
// behavior identical to #2934 for every name that does not yet have a
// module-path entry. Callers that need the FULL contract (§8.5 name-only
// defaults for classes, enums, and non-auto-equality body records)
// continue to go through `spec85QualifiedTypeName`, which now consults
// this lookup for the synthetic-builtin population.
std::string Emitter::spec85BuiltinQualifiedName(const sema::TypeSymbol* ts) {
    if (!ts) return "";
    std::string_view mod = spec85BuiltinModuleName(ts);
    if (mod.empty()) return std::string(ts->name);
    return std::string(mod) + "." + std::string(ts->name);
}

// fix #3119 (stdlib §2.13 rule 3, v0.252; §8.5's class/enum/body-record
// default renders per rule 3 — "a generic instantiation renders the head
// followed by `<`, its arguments joined by `", "`, and `>`, each argument
// rendered recursively in the same property's form"): the QUALIFIED `Name`
// / `FullName` rendering of a `TypeRef`, recursing on `genericArgs`. For a
// generic INSTANTIATION `Array<int>` this is "Array<int>"; for a keyword
// alias argument `int` it is the keyword "int"; for a user-declared class
// argument `G<T>` it is "Module.G" with the inner `<T>` recursing.
//
// The five §2.13 rule families are handled here:
//   * Named (rule 1, rule 2, rule 3): module-qualified head; keyword-
//     aliased primitives render lowercase; generic instantiations add
//     "<arg1, arg2, …>" with each arg recursing.
//   * Nullable: rule 4's trailing "?" (inside a composite's identity
//     per the nullability paragraph — a top-level nullable `T?` is
//     reified to `T`, §17.10, but a `T?` inside `<…>` is part of
//     identity and renders here).
//   * InlineArray (rule 4): "[N]T" / "[N owned]T?" with the element
//     recursing.
//   * Function (rule 5): "(A, B) -> R" — components recurse; the
//     function type itself has no module of its own, so Name and
//     FullName differ only through the components.
//   * Unit (rule 6): "()".
//
// Out of scope for #3119's first cut: the vtable-slot-3 / box-thunk /
// enum-default emission sites have only a `TypeSymbol`, not a `TypeRef`
// (the issue's "(b) plumbing" paragraph) — those calls fall through to
// `spec85QualifiedTypeName(ts)` and render the bare head name (no
// generic args), which the issue acknowledges as a follow-up requiring
// per-instantiation thunks or a TypeRef threaded to the body emitter.
std::string Emitter::spec85TypeRefQualifiedName(const sema::TypeRef* rt) {
    if (!rt) return "";
    using K = sema::TypeRef::Kind;
    switch (rt->kind) {
        case K::Named: {
            // The head name: prefer the declaration's QUALIFIED name
            // (handles the builtin-class case via
            // `spec85BuiltinModuleName`, and — fix #3832 (§8.5 / §11.6,
            // v0.291; stdlib §2.13 rule 1) — a NESTED type's enclosing
            // path via `TypeSymbol::qualifiedTypeName()`, which degrades
            // to the bare name for a top-level declaration); fall back to
            // the astNode's head when the declaration is null
            // (transparent alias, aliasResolvedHead, importedName, …).
            std::string head;
            std::string_view mod;
            if (rt->declaration) {
                head = rt->declaration->qualifiedTypeName();
                // #2934 user-class path: `declaration->moduleName` is
                // populated for a real (local or imported) TypeSymbol,
                // and is empty for a synthetic builtin (sema-built).
                // `spec85BuiltinModuleName` is the table lookup that
                // fills the empty case via `common::BuiltinRegistry`.
                if (!rt->declaration->moduleName.empty())
                    mod = rt->declaration->moduleName;
                else
                    mod = spec85BuiltinModuleName(rt->declaration);
            } else {
                // No declaration: keyword-aliased primitive, transparent
                // alias, or imported-name fallback. The keyword alias
                // renders lowercase per §2.13 rule 2; everything else
                // uses the resolved head name as-is.
                std::string_view n = !rt->aliasResolvedHead.empty()
                                          ? rt->aliasResolvedHead
                                      : !rt->importedName.empty()
                                          ? rt->importedName
                                      : rt->headName();
                if (common::isKeywordAliasBuiltinName(n)) {
                    // Rule 2: keyword IS the canonical name, in BOTH
                    // Name and FullName — render the keyword directly.
                    // Generic args on a keyword-aliased primitive
                    // (`Array<int>`) are the HEAD's args, not the
                    // keyword's; this case has none (`int` has no
                    // generic parameters, and the spec erases
                    // top-level nullability at reification).
                    return std::string(n);
                }
                head = std::string(n);
                // fix #3119 (stdlib §2.13 rule 1): a synthetic
                // builtin (`declaration == nullptr`) used as a
                // GENERIC ARGUMENT (e.g. `Dictionary<string,
                // Array<int>>`) still carries its module path. The
                // declaration is null on this shape (no user
                // TypeSymbol), so `spec85BuiltinModuleName(ts)` —
                // which takes a `TypeSymbol*` — does not apply
                // directly; consult the same `common::BuiltinRegistry`
                // table by the resolved head name. The keyword-
                // alias branch above already returned, so a non-empty
                // `n` here is a reserved built-in CLASS head (or a
                // user class through the imported-name path, which
                // is non-empty in `common::builtinClassModulePathOf`
                // and is the same spelling the local-side fix uses).
                mod = common::builtinClassModulePathOf(n);
            }
            std::string r = mod.empty() ? head : (std::string(mod) + "." + head);
            // Rule 3: a generic INSTANTIATION renders "<arg1, arg2, …>".
            // Top-level nullability is erased at reification (the
            // contract this rendering implements), so we never add a
            // trailing "?" here for a top-level nullable form — that
            // shape is unreachable (sema rejects `typeof(T?)` and
            // `GetType()` over a null is undefined). Nullability INSIDE
            // a composite IS part of identity and renders.
            if (!rt->genericArgs.empty()) {
                r += "<";
                for (std::size_t i = 0; i < rt->genericArgs.size(); ++i) {
                    if (i) r += ", ";
                    r += spec85TypeRefQualifiedName(rt->genericArgs[i]);
                }
                r += ">";
            }
            return r;
        }
        case K::InlineArray: {
            // Rule 4: "[N]T" or "[N owned]T?". The element TypeRef
            // recurses through this helper, so a "[N]List<int>" element
            // renders as "[N]List<int>".
            std::string r;
            r += "[";
            r += std::to_string(rt->arraySizeValue);
            if (rt->arrayOwned) r += " owned";
            r += "]";
            if (rt->arrayElement) r += spec85TypeRefQualifiedName(rt->arrayElement);
            if (rt->nullable) r += "?";
            return r;
        }
        case K::Function: {
            // Rule 5: "(A, B) -> R" — components joined by ", " with
            // one space around "->"; modifiers (`owned`/borrow kinds) as
            // written; unit is "()"; function type has no module of its
            // own (Name and FullName differ only through components).
            std::string r = "(";
            for (std::size_t i = 0; i < rt->funcParams.size(); ++i) {
                if (i) r += ", ";
                r += spec85TypeRefQualifiedName(rt->funcParams[i].type);
            }
            r += ") -> ";
            r += spec85TypeRefQualifiedName(rt->funcReturn);
            return r;
        }
        case K::Unit:
            return "()";   // Rule 6.
        case K::Primitive: {
            // §2.13 rule 2 + rule 3: a primitive type argument renders
            // as its lowercase keyword (`int`, `string`, …). The
            // primitive TypeRef carries the kind as an enum (`primitive`,
            // `nullable`); the keyword spelling is `common::
            // primitiveBuiltinSpelling` (mirrors the sema-private
            // `primitiveSpelling`). Nullability INSIDE a composite is
            // part of identity and renders as a trailing `?` — a
            // top-level nullable form is reified to its underlying type
            // (§17.10), so this surface is unreachable in the top-
            // level position; inside `<…>` it can appear.
            std::string rp;
            if (rt->primitive == sema::PrimitiveType::Object) {
                rp = "System.Object";
            } else {
                rp = std::string(common::primitiveBuiltinSpelling(
                    static_cast<int>(rt->primitive)));
            }
            if (rt->nullable) rp += "?";
            return rp;
        }
        case K::Error:
            return "";
    }
    return "";
}

// fix #2934 (spec §8.5, v0.252; stdlib §2.13 `Type.FullName`): the ONE
// spelling §8.5's three *name-only* `ToString` defaults render — for
// classes, for enums, and for body records that do NOT satisfy the §9.2
// auto-equality conditions. §8.5 pins it to the stdlib §2.13 `FullName`
// rendering — "the module-path-qualified rendering stdlib §2.13 defines for
// `Type.FullName` (`"BankingApp.BankAccount"`) … The default and `FullName`
// are one rendering contract, not two."
//
// ⚠ NOT for a record HEAD. §8.5 makes the asymmetry explicit and
// deliberate: "positional-record and auto-equality formatting keeps the
// UNQUALIFIED head (`"Point(X: 10, Y: 20)"`, §9.1) — a record rendering
// already identifies itself by shape, while a bare class or enum default is
// *only* a name and therefore carries the module path." So
// `emitRecordToString`'s `rec->name` head, `emitChoiceToString`'s
// `choiceTy->name` head (§35.7, not one of §8.5's bullets at all), and the
// §8.5 inline-array / unit rows stay exactly as they are. Qualifying the
// record head is the obvious over-broad failure mode of this fix.
//
// Deliberately a SEPARATE function from `mangledTypeName` above even though
// the two produce the same string today: that one names a LINKER symbol
// under §2.8.3 rule 3 (whose identity also counts generic arity, so it may
// legitimately grow an arity component), this one is OBSERVABLE PROGRAM
// OUTPUT under §8.5 + stdlib §2.13 (whose rule 3 renders type ARGUMENTS,
// not arity). Coupling them would make a mangling change silently rewrite
// every program's log lines, and vice versa.
//
// `moduleName` is populated for every real TypeSymbol — local declarations
// by SymbolCollection (from the enclosing ModuleDecl) and imported ones by
// ModuleLoader (from ModuleMetadata::moduleName), the #1488 invariant — so
// the empty-string fallback covers only the synthetic builtin TypeSymbols
// (`ts->decl == nullptr`), which have no module to name.
//
// fix #3119 (spec §8.5, v0.252; stdlib §2.13 rule 1): for that synthetic
// builtin population, the rendering now resolves the qualified module path
// through the table in `common::BuiltinRegistry` — a reserved built-in
// class renders as "System.Threading.Mutex" (not "Mutex"). Keyword-aliased
// primitives (`int`, `string`, …) and built-in interface heads fall
// through to the bare `ts->name` (keyword aliases are already lowercase;
// interface heads do not render their own name under §8.5's name-only
// default — a class-typed receiver's default is the runtime class's
// name, not the static interface head's). Stdlib §2.13 rule 3's generic
// type-arg rendering remains a follow-up (#3119 (b)): this helper takes a
// `TypeSymbol*` and a generic INSTANTIATION's type arguments live on the
// `TypeRef*`, not the symbol; the (b) sites that have the TypeRef in hand
// consult `spec85TypeRefQualifiedName` above.
// fix #3832 (§8.5 / §11.6, v0.291; stdlib §2.13 rule 1): both returns below
// used to join `moduleName + "." + ts->name` — the BARE simple name —
// which silently dropped a nested type's enclosing-type path: a nested
// `M.Outer.Inner` rendered as "M.Inner". `TypeSymbol::qualifiedTypeName()`
// (Symbol.hpp) already builds the "Outer.Inner" half from
// `enclosingTypePath` (populated at symbol-creation time on both the
// local and imported sides, #3529); this just consults it instead of the
// bare `name`. A no-op change for a top-level type, since
// `enclosingTypePath` is empty there and `qualifiedTypeName()` degrades to
// the bare name — a synthetic builtin is never nested, so this cannot
// change any builtin's rendering either.
std::string Emitter::spec85QualifiedTypeName(const sema::TypeSymbol* ts) {
    if (!ts) return "";
    // per §8.5 / stdlib §2.13 rule 1 (v0.350, issue #7680): a stdlib enum the
    // driver injects as a prelude declaration (DayOfWeek / DateTimeKind in
    // stdlib §2.5 `System`; SeekOrigin / FileMode / FileAccess in §7 `System.IO`)
    // is parsed INTO the user's module, so `moduleName` is the user's
    // module ("M.DayOfWeek"). Its qualified name is its stdlib module's.
    if (ts->isSynthesizedPrelude && ts->kind == ast::TypeDeclKind::Enum) {
        bool io = ts->name == "SeekOrigin" || ts->name == "FileMode" ||
                  ts->name == "FileAccess";
        return std::string(io ? "System.IO." : "System.") +
               ts->qualifiedTypeName();
    }
    if (ts->moduleName.empty()) {
        // Synthetic builtin population — the table lookup fills the
        // module path for a reserved built-in class; everything else
        // (keyword aliases, interface heads, imported user classes with
        // a populated moduleName are not in this branch) keeps the
        // pre-#3119 bare-name fallback.
        std::string_view mod = spec85BuiltinModuleName(ts);
        if (mod.empty()) return ts->qualifiedTypeName();
        return std::string(mod) + "." + ts->qualifiedTypeName();
    }
    return ts->moduleName + "." + ts->qualifiedTypeName();
}

// §9.1 / §9.3 (#501, #1488): is `rec` a POSITIONAL (or combined-form)
// record — the §9.1 package that always synthesizes value semantics?
//
// ⚠ BOTH sources are load-bearing, and reading only the AST one is a live
// defect. `ModuleLoader` sets `TypeSymbol::hasPositionalFields` for an
// IMPORTED record and never assigns `TypeSymbol::decl`, so
// an `ast::TypeDecl*` cast of `ts->decl` is null for every imported
// type — SymbolCollection.cpp says so outright at its own copy of this
// predicate ("Imported positional records (no ast::TypeDecl — only
// hasPositionalFields flag)"), and sema's copies read both. The codegen
// copies read only the AST decl, which classified an imported `record
// Pt(X: int, Y: int)` as a BODY record: MEASURED on f1175c6 across a real
// two-module build, `p.ToString()` rendered "Dep.Pt" (a QUALIFIED record
// head, which §8.5 forbids outright) while the boxed and interpolated
// spellings of the same value in the same program rendered
// "Pt(X: 1, Y: 2)" and "Pt".
//
// One predicate, every caller, so the two sources cannot be read apart
// again. Mirrors `sema::isAutoEqualityBearingBodyRecord`'s own guard
// (SymbolCollection.cpp) rather than re-deriving it.
//
// fix #3631 (§9.1 / §9.2, v0.286): this used to hold its own copy of the
// both-sources check (byte-for-byte identical to `sema::recordIsPositional`
// in Symbol.hpp/SymbolCollection.cpp) — it predates the sema-side accessor
// #3600 promoted. Now delegates, so codegen and sema share ONE body, not
// just one contract; the explicit `sema::` qualifier disambiguates from
// this member function of the same name.
bool Emitter::recordIsPositional(const sema::TypeSymbol* rec) const {
    return sema::recordIsPositional(rec);
}

bool Emitter::recordIsAutoBearing(const sema::TypeSymbol* rec) const {
    if (!rec || rec->kind != ast::TypeDeclKind::Record) return false;
    return recordIsPositional(rec) ||
           sema::isAutoEqualityBearingBodyRecord(rec, ctx_);
}

// fix #2934 (spec §8.5, v0.252): does §8.5's *name-only* `ToString` default
// for `ts` render the QUALIFIED name? True for exactly the three bullets
// that say "qualified name" — classes, enums, and body records that do NOT
// satisfy the §9.2 auto-equality conditions. False for everything else,
// most importantly a positional record and an auto-equality body record,
// whose heads §8.5 keeps unqualified.
//
// Exists so every site that renders a name-only default for a receiver
// whose KIND is not statically narrowed asks ONE predicate instead of
// re-deriving the three-way split — the recurring "a correct predicate fed
// by a different population" failure this repo keeps finding.
//
// ⚠ The positional test must come BEFORE the auto-equality one and cannot
// be folded into it: `isAutoEqualityBearingBodyRecord` returns false for a
// positional record (it is scoped to BODY records), so negating it alone
// would qualify every positional head — the exact outcome §8.5 forbids.
bool Emitter::spec85NameOnlyDefaultIsQualified(const sema::TypeSymbol* ts) const {
    if (!ts) return false;
    if (ts->kind == ast::TypeDeclKind::Class ||
        ts->kind == ast::TypeDeclKind::Enum)
        return true;
    if (ts->kind != ast::TypeDeclKind::Record) return false;
    if (recordIsPositional(ts)) return false;
    return !sema::isAutoEqualityBearingBodyRecord(ts, ctx_);
}

std::string Emitter::spec85NameOnlyDefaultSpelling(const sema::TypeSymbol* ts) const {
    if (!ts) return "";
    return spec85NameOnlyDefaultIsQualified(ts)
               ? spec85QualifiedTypeName(ts)
               : std::string(ts->name);
}

// Does `ps` declare `accessor`? (§12.1, §12.5)
static bool declaresAccessor(const sema::PropertySymbol* ps,
                             SlotAccessor accessor,
                             const sema::SemaContext& ctx) {
    if (accessor == SlotAccessor::Any) return true;
    const sema::PropertyAccessorShape shape =
        sema::propertyAccessorShape(ps, ctx);
    return accessor == SlotAccessor::Setter ? shape.hasSetter
                                            : shape.hasGetter;
}

sema::PropertySymbol* Emitter::classPropertyByName(const sema::TypeSymbol* cls,
                                                   std::string_view name,
                                                   SlotAccessor accessor) {
    for (const sema::TypeSymbol* t = cls; t;) {
        for (sema::Symbol* m : t->members) {
            auto* ps = dynamic_cast<sema::PropertySymbol*>(m);
            if (!ps || ps->isIndexer || ps->name != name) continue;
            bool isStatic = false;
            for (auto mod : ps->modifiers)
                if (mod == "static") { isStatic = true; break; }
            if (!isStatic && declaresAccessor(ps, accessor, ctx_)) return ps;
        }
        t = symbol_queries::baseClassOf(t);
    }
    return nullptr;
}

std::string Emitter::slotHeadSpelling(const sema::TypeRef* tr, bool indexerKey) {
    if (!tr) return "?";
    if (tr->kind == sema::TypeRef::Kind::Primitive) {
        switch (tr->primitive) {
            case sema::PrimitiveType::Bool:    return "bool";
            case sema::PrimitiveType::Char:    return "char";
            case sema::PrimitiveType::String:  return "string";
            case sema::PrimitiveType::Byte:    return "byte";
            case sema::PrimitiveType::SByte:   return "sbyte";
            case sema::PrimitiveType::Short:   return "short";
            case sema::PrimitiveType::UShort:  return "ushort";
            case sema::PrimitiveType::Int:     return "int";
            case sema::PrimitiveType::UInt:    return "uint";
            case sema::PrimitiveType::Long:    return "long";
            case sema::PrimitiveType::ULong:   return "ulong";
            case sema::PrimitiveType::Float:   return "float";
            case sema::PrimitiveType::Double:  return "double";
            case sema::PrimitiveType::Decimal: return "decimal";
            case sema::PrimitiveType::Object:  return "Object";
            default:                           return "?";
        }
    }
    if (!indexerKey && tr->kind == sema::TypeRef::Kind::Named &&
        tr->declaration && !tr->declaration->name.empty()) {
        std::string s(tr->declaration->moduleName);
        s += ".";
        s += std::string(tr->declaration->name);
        return s;
    }
    std::string_view h = tr->headName();
    return h.empty() ? std::string("?") : std::string(h);
}

std::string Emitter::slotSubstitutedParam(const sema::TypeRef* tr, const SlotSubst* subst,
                                          bool indexerKey) {
    if (!subst) return "";
    SlotResolved r = resolveSlotParam(tr, subst, 0);
    if (r.type == tr) return "";
    std::string key = slotGenericArgSuffix(r.type, subst, r.frame);
    key += slotHeadSpelling(r.type, indexerKey);
    key += ".";
    return key;
}

// fix #5122 (§22.6 / §12 / §12.1, v0.307): a vtable-slot key for a METHOD
// that distinguishes overloads sharing name AND arity but differing in
// parameter types. #1085 keyed by name+arity (distinct arities → distinct
// slots); that fix's claim row 173 / Probe D proved that `M(Foo)` and
// `M(int)` STILL collide — both share the key `M#1`, so the second
// overload's slot overwrites the first's (last-writer-wins), and every
// base-typed-receiver call to the EARLIER-declared overload dispatches to
// the LATER-declared body's return value (the issue's `b.M(new Foo())`
// returns 20 from `M(int)`, not 10 from `M(Foo)`).
//
// Mirroring #1080's indexerSlotKey: extend the key with each parameter's
// type spelling. Two virtuals with the same name + arity but distinct
// param types → distinct keys → distinct slots; a base virtual and its
// derived override of the same arity AND same param types → identical key
// → override reuses the base's slot. The `#` separators can't appear in
// an identifier, the trailing `.` distinguishes a key that includes the
// spelling from one that did not (a `?` placeholder), and the arity is
// preserved (cheap redundancy against the spelling list).
std::string Emitter::methodSlotKey(const sema::MethodSymbol* ms,
                                   const SlotSubst* subst) {
    std::string key(ms->name);
    key += "#";
    key += std::to_string(ms->params.size());
    // Local declaration: walk the ast::MethodDecl's params (which carry
    // the parameter `ast::Type*` directly). Imported/abstracted method:
    // the AST is null (ModuleLoader reconstructs ParameterSymbols with
    // `resolvedDeclType`); fall back to that side. Either path produces
    // the same spelling for a type written identically in source, so a
    // local override and an imported base method land on the same key.
    //
    // SEAM-DEBT: #5202 this class3 read already falls back correctly on
    // the imported side (the `else` arm below walks ms->params,
    // populated on both local and imported paths) rather than answering
    // wrong, but a pure symbol-side read (no AST cast) needs a new
    // parameter-type-spelling channel on ParameterSymbol — out of scope
    // for this fix per the audit's "land a family whole" rule.
    if (auto* md = dynamic_cast<const ast::MethodDecl*>(ms->decl)) {
        // fix #5251 follow-up (§12.1 / §2.8.3 rule 4, v0.313): resolve
        // each AST parameter type via `ctx_.resolvedType` to get the sema
        // TypeRef, then spell Named types as `moduleName.name.` — the same
        // identity the imported path uses. Previously this path spelled bare
        // name parts (e.g. "Sq." for `Sq`), while the imported path spelled
        // the resolved declaration's qualified identity (e.g. "SA.Sq."), so
        // the two paths produced different keys for the same type and slot
        // sharing broke across the local/imported boundary.
        for (const auto& p : md->params) {
            key += "#";
            const sema::TypeRef* ptr = p.type ? ctx_.resolvedType(*p.type) : nullptr;
            // fix #6075: a bare base type parameter bound by `subst` is
            // spelled as its argument (see buildVtable).
            if (std::string sp = slotSubstitutedParam(ptr, subst, false); !sp.empty()) {
                key += sp;
                continue;
            }
            key += slotGenericArgSuffix(ptr, subst, 0);
            if (p.type) {
                const sema::TypeRef* tr = ctx_.resolvedType(*p.type);
                if (tr && tr->kind == sema::TypeRef::Kind::Primitive) {
                    switch (tr->primitive) {
                        case sema::PrimitiveType::Bool:    key += "bool";    break;
                        case sema::PrimitiveType::Char:    key += "char";    break;
                        case sema::PrimitiveType::String:  key += "string";  break;
                        case sema::PrimitiveType::Byte:    key += "byte";    break;
                        case sema::PrimitiveType::SByte:   key += "sbyte";   break;
                        case sema::PrimitiveType::Short:   key += "short";   break;
                        case sema::PrimitiveType::UShort:  key += "ushort";  break;
                        case sema::PrimitiveType::Int:     key += "int";     break;
                        case sema::PrimitiveType::UInt:    key += "uint";    break;
                        case sema::PrimitiveType::Long:    key += "long";    break;
                        case sema::PrimitiveType::ULong:   key += "ulong";   break;
                        case sema::PrimitiveType::Float:   key += "float";   break;
                        case sema::PrimitiveType::Double:   key += "double";  break;
                        case sema::PrimitiveType::Decimal: key += "decimal"; break;
                        case sema::PrimitiveType::Object:  key += "Object";  break;
                        default:                           key += "?";       break;
                    }
                    key += ".";
                } else if (tr && tr->kind == sema::TypeRef::Kind::Named &&
                           tr->declaration &&
                           !tr->declaration->name.empty()) {
                    key += std::string(tr->declaration->moduleName);
                    key += ".";
                    key += std::string(tr->declaration->name);
                    key += ".";
                } else if (tr && !tr->headName().empty()) {
                    for (auto part : tr->headName()) key += part;
                    key += ".";
                } else if (p.type && p.type->name && !p.type->name->parts.empty()) {
                    // fix-forward #5251 follow-up: ctx_.resolvedType can
                    // return nullptr (see SemaContext.hpp:122-125 — nullptr
                    // when the type is not in the resolution cache), so the
                    // `tr` arm must null-check before reading `headName()`.
                    // On the unresolved fallback, spell the bare AST the way
                    // the pre-#5251 path did (concatenated parts, then "."; or
                    // "?" when there are no parts), so an unresolved param
                    // keys exactly as before. (§12.1 / §2.8.3 rule 4, v0.313)
                    for (auto part : p.type->name->parts) {
                        key += std::string(part);
                        key += ".";
                    }
                } else {
                    key += "?";
                }
            } else {
                key += "?";
            }
        }
    } else {
        for (sema::Symbol* p : ms->params) {
            key += "#";
            auto* pps = dynamic_cast<sema::ParameterSymbol*>(p);
            sema::TypeRef* tr = pps ? pps->resolvedDeclType : nullptr;
            // fix #6075: the imported side of the same substitution.
            if (std::string sp = slotSubstitutedParam(tr, subst, false); !sp.empty()) {
                key += sp;
                continue;
            }
            key += slotGenericArgSuffix(tr, subst, 0);
            if (!tr) {
                key += "?";
            } else if (tr->kind == sema::TypeRef::Kind::Primitive) {
                // #2545 lesson (see indexerSlotKey): an imported
                // parameter's primitive TypeRef has no AST `parts`; map
                // the PrimitiveType enum to the same lowercase spelling
                // the local-AST path produces, so the imported base and
                // the local override agree.
                switch (tr->primitive) {
                    case sema::PrimitiveType::Bool:    key += "bool";    break;
                    case sema::PrimitiveType::Char:    key += "char";    break;
                    case sema::PrimitiveType::String:  key += "string";  break;
                    case sema::PrimitiveType::Byte:    key += "byte";    break;
                    case sema::PrimitiveType::SByte:   key += "sbyte";   break;
                    case sema::PrimitiveType::Short:   key += "short";   break;
                    case sema::PrimitiveType::UShort:  key += "ushort";  break;
                    case sema::PrimitiveType::Int:     key += "int";     break;
                    case sema::PrimitiveType::UInt:    key += "uint";    break;
                    case sema::PrimitiveType::Long:    key += "long";    break;
                    case sema::PrimitiveType::ULong:   key += "ulong";   break;
                    case sema::PrimitiveType::Float:   key += "float";   break;
                    case sema::PrimitiveType::Double:  key += "double";  break;
                    case sema::PrimitiveType::Decimal: key += "decimal"; break;
                    case sema::PrimitiveType::Object:  key += "Object";  break;
                    default:                           key += "?";       break;
                }
                key += ".";
            } else if (tr->kind == sema::TypeRef::Kind::Named &&
                       tr->declaration &&
                       !tr->declaration->name.empty()) {
                // fix #5214 (§12.1 / §2.8.3 rule 4, v0.313): an imported
                // parameter whose type is a USER type has `declaration`
                // set and no AST node, so `headName()` is empty and the
                // key read `?` — while the local-AST path (and the
                // exporting module's own layout) spell the type's name.
                // MEASURED on e2aa55d0: an importer's `override Take(s:
                // Sq)` keyed `Take#1#Sq.` against the imported base's
                // `Take#1#?`, took a FRESH slot, and the base slot kept
                // the base body (8 for 12); an imported override of an
                // imported virtual generic method (`SB.BDrv.VB(b: Box<T>)`
                // over `SA.GA.VB`) likewise lost the base slot in a third
                // module. Spell the declared name, as the AST path does
                // for an unqualified reference.
                //
                // fix #5251 (§12.1 / §2.8.3 rule 4, v0.313): using only
                // `declaration->name` (e.g. "Item") means two distinct
                // modules each exporting a class named `Item` produce
                // IDENTICAL keys ("Take#1#Item.") for their respective
                // overloads, so the vtable assigns them the SAME slot.
                // Resolve by also including the declaring module name, per
                // §2.8.3 rule 4's program-wide type identity: spell
                // `moduleName.name.` so A5.Item and B5.Item produce
                // distinct keys "Take#1#A5.Item." and "Take#1#B5.Item.".
                // An override written as `override Take(x: A5.Item)` has
                // the same TypeRef and produces the same key, so it
                // correctly reuses the base's slot.
                //
                // The `if (!moduleName.empty())` guard was wrong: a type
                // symbol's moduleName is ALWAYS set (populated in
                // SymbolCollection.cpp during type collection), so the bare
                // name path was NEVER taken for any user type — the bug was
                // NOT the missing qualifier but the guard itself blocking
                // the correct qualified spelling. Unconditionally spell the
                // qualifier so importer overrides and inherited overrides
                // both produce keys that match the base declaration's key.
                key += std::string(tr->declaration->moduleName);
                key += ".";
                key += std::string(tr->declaration->name);
                key += ".";
            } else if (!tr->headName().empty()) {
                for (auto part : tr->headName()) key += part;
                key += ".";
            } else {
                key += "?";
            }
        }
    }
    return key;
}

// #6074 (§12.1 / §27.8, v0.338): a parameter's slot key must distinguish its
// generic ARGUMENTS, not only the head name, so the `Array<int>` and
// `Array<string>` overloads of one member get distinct slots (both collided
// on the head `Array`, and a base-typed call to either dispatched the
// override). Returns "" for a non-generic type, so every existing
// non-generic key is byte-identical. Otherwise "<a,b>", each argument
// spelled alias-transparently (headName), with its nullability and its own
// arguments recursively. Emitted immediately after the parameter's `#`, on
// both the local-AST and the imported (ParameterSymbol) side, so a local
// override and an imported base agree.
std::string Emitter::slotGenericArgSuffix(const sema::TypeRef* tr,
                                          const SlotSubst* subst,
                                          std::size_t frame) {
    if (!tr || tr->genericArgs.empty()) return "";
    std::string s = "<";
    for (const sema::TypeRef* orig : tr->genericArgs) {
        if (orig) {
            // fix #6075: an argument that is a base type parameter bound by
            // `subst` is spelled as what it is bound to, at any depth.
            SlotResolved r = resolveSlotParam(orig, subst, frame);
            const sema::TypeRef* a = r.type;
            std::string_view h = a->headName();
            if (h.empty() && a->kind == sema::TypeRef::Kind::Primitive) {
                // A primitive argument (`Array<int>`) has no syntactic head
                // name on an imported side; spell it as the primitive key.
                std::string p = slotHeadSpelling(a, false);
                s += p;
            } else {
                s += h.empty() ? std::string("?") : std::string(h);
            }
            if (orig->nullable || a->nullable) s += "?";
            s += slotGenericArgSuffix(a, subst, r.frame);
        } else {
            s += "?";
        }
        s += ",";
    }
    s += ">";
    return s;
}

std::string Emitter::indexerSlotKey(const sema::PropertySymbol* ps,
                                    const SlotSubst* subst) {
    std::string key(ps->name);  // ".this"
    // fix #2545 (§23.4 / §12.1 / §2.8.2 clause 1, v0.236): an abstract
    // IMPORTED indexer has no ast::PropertyDecl (ModuleLoader's Indexer
    // case reconstructs `indexerParams` as ParameterSymbols with
    // `resolvedDeclType`), but the key MUST still include the index-param
    // TYPE spellings — otherwise the abstract base's key (just ".this")
    // does NOT match the derived class's override key (".this#int."), and
    // `buildVtable` invokes the existing assignSlot override reuse exactly
    // once (key match) so the override gets a NEW slot (slot 8) instead of
    // reusing the base's (slot 6). The vtable then has BOTH slots — the
    // base's abstract slot is null (no body), and the override is at a
    // different offset. The cross-module dispatch through the base slot
    // lands on null, segfaulting the abstract-typed `b[i]` call. Read
    // the parameter types from the reconstructed side tables (the same
    // mirror of #2414's `indexerParamType` fallback) when the AST is
    // absent, so the abstract base and the concrete derived class's
    // overrides share the same key across the chain.
    if (auto* pd = dynamic_cast<const ast::PropertyDecl*>(ps->decl)) {
        for (const auto& p : pd->indexerParams) {
            key += "#";
            // #6041 (§27.8 / §12.1, v0.338): a type alias is a pure synonym,
            // so an alias-spelled index parameter (`[e: EA]` with
            // `type EA := Exception`) keys as its resolved head, not as the
            // alias name. Spelled-name keys made `[e: EA]` on a base and
            // `[e: Exception]` on its override differ, so the override got
            // a new slot and the base body was dispatched. aliasResolvedHead
            // is the sanctioned alias-transparent head (TypeRef::headName).
            const sema::TypeRef* atr = p.type ? ctx_.resolvedType(*p.type) : nullptr;
            // fix #6075: a bare base type parameter bound by `subst` is
            // spelled as its argument (see buildVtable).
            if (std::string sp = slotSubstitutedParam(atr, subst, true); !sp.empty()) {
                key += sp;
                continue;
            }
            key += slotGenericArgSuffix(atr, subst, 0);  // #6074
            if (atr && !atr->aliasResolvedHead.empty()) {
                key += std::string(atr->aliasResolvedHead);
                key += ".";
            } else if (p.type && p.type->name && !p.type->name->parts.empty()) {
                for (auto part : p.type->name->parts) {
                    key += std::string(part);
                    key += ".";
                }
            } else {
                key += "?";
            }
        }
    } else {
        for (sema::Symbol* p : ps->indexerParams) {
            key += "#";
            auto* pps = dynamic_cast<sema::ParameterSymbol*>(p);
            sema::TypeRef* tr = pps ? pps->resolvedDeclType : nullptr;
            // fix #6075: the imported side of the same substitution.
            if (std::string sp = slotSubstitutedParam(tr, subst, true); !sp.empty()) {
                key += sp;
                continue;
            }
            key += slotGenericArgSuffix(tr, subst, 0);
            if (!tr) {
                key += "?";
            } else if (tr->kind == sema::TypeRef::Kind::Primitive) {
                // #2545: an imported indexer parameter's type is
                // reconstructed as a Primitive TypeRef (no AST, no
                // imports). Map the PrimitiveType enum to the same
                // lowercase spelling the local AST `parts` iteration
                // produces above (the source-keyed spelling — case
                // matters, e.g. "int" vs "Int"), so the abstract base's
                // key matches the derived class's override key.
                switch (tr->primitive) {
                    case sema::PrimitiveType::Bool:    key += "bool";    break;
                    case sema::PrimitiveType::Char:    key += "char";    break;
                    case sema::PrimitiveType::String:  key += "string";  break;
                    case sema::PrimitiveType::Byte:    key += "byte";    break;
                    case sema::PrimitiveType::SByte:   key += "sbyte";   break;
                    case sema::PrimitiveType::Short:   key += "short";   break;
                    case sema::PrimitiveType::UShort:  key += "ushort";  break;
                    case sema::PrimitiveType::Int:     key += "int";     break;
                    case sema::PrimitiveType::UInt:    key += "uint";    break;
                    case sema::PrimitiveType::Long:    key += "long";    break;
                    case sema::PrimitiveType::ULong:   key += "ulong";   break;
                    case sema::PrimitiveType::Float:   key += "float";   break;
                    case sema::PrimitiveType::Double:  key += "double";  break;
                    case sema::PrimitiveType::Decimal: key += "decimal"; break;
                    case sema::PrimitiveType::Object:  key += "Object";  break;
                    default:                           key += "?";       break;
                }
                key += ".";
            } else if (!tr->headName().empty()) {
                // headName() returns the alias-transparent head for a
                // Named type (the underlying builtin head for an alias,
                // the use-site syntactic head for a local Named type, the
                // metadata importedName for an imported type). The local
                // AST path above iterates over parts with "." separators;
                // for an imported/abstracted key this single-head
                // shorthand is enough (the override's key, computed
                // locally with the same shape, ends in the same head).
                for (auto part : tr->headName()) {
                    key += part;
                }
                key += ".";
            } else {
                key += "?";
            }
        }
    }
    return key;
}

// #1080 / §23.4: the most-derived INDEXER on `cls`'s chain whose index
// signature matches `proto` (the indexer that introduced the vtable slot).
// classPropertyByName deliberately skips indexers; this fills an indexer's
// slot with the concrete class's getter/setter so a derived override fills
// the base-introduced slot, while keeping overloaded indexers distinct.
//
// fix (census row 12, §11.2/§23.4): this now applies `indexerCandidateWireable`
// exactly the way `findIndexer` (LlvmBackend_Assign.cpp, the itable-route
// twin) already does — an unwireable match (an imported ABSTRACT indexer,
// or one declared directly on an interface) does not terminate the walk;
// the search continues up `baseClassOf` for a candidate this route can
// actually install a function for. Before this, a match on `indexerSlotKey`
// returned immediately regardless of wireability, so a concrete class that
// inherits (without overriding) an unimplemented IMPORTED abstract-class
// indexer got that unwireable PropertySymbol installed as `impl` here.
// `ensureIndexerGetterFn`/`-SetterFn` (LlvmBackend_Assign.cpp) already
// decline it safely via their OWN independent guard in
// `importedVirtualAccessorSlotFn` (its `for (auto mod : ps->modifiers) if
// (mod == "abstract") return nullptr;`), so this alone was not observed to
// change the null-slot OUTCOME for that two-level shape (measured: SIGSEGV
// either way — see the regression test's header for the probe). What this
// DOES fix, matching the itable route's own #2437/#2442/#2449 history: a
// closer-but-unwireable match no longer SHADOWS a wireable answer further
// up the chain (the itable route hit exactly this shape three times before
// `indexerCandidateWireable`'s skip-and-continue existed). See the census
// row's own audit note — "precisely why the itable route is safe and the
// vtable route is not" — and the filed issue for the SEMA-side half (a
// concrete class inheriting an unoverridden abstract CLASS indexer is not
// rejected the way an unimplemented INTERFACE indexer obligation is,
// §12.5 / TypeResolution_Checks.cpp's `ifaceIndexerObligations` loop,
// which is scoped to `curIsIface` only).
sema::PropertySymbol* Emitter::classIndexerMatching(const sema::TypeSymbol* cls,
                                                    const sema::PropertySymbol* proto,
                                                    SlotAccessor accessor) {
    if (!proto) return nullptr;
    const std::string want = indexerSlotKey(proto);
    for (const sema::TypeSymbol* t = cls; t;) {
        for (sema::Symbol* m : t->members) {
            auto* ps = dynamic_cast<sema::PropertySymbol*>(m);
            if (!ps || !ps->isIndexer) continue;
            bool isStatic = false;
            for (auto mod : ps->modifiers)
                if (mod == "static") { isStatic = true; break; }
            if (isStatic || indexerSlotKey(ps) != want) continue;
            if (!indexerCandidateWireable(ps)) continue;  // keep searching up
            if (!declaresAccessor(ps, accessor, ctx_)) continue;
            return ps;
        }
        t = symbol_queries::baseClassOf(t);
    }
    return nullptr;
}

sema::FieldSymbol* Emitter::classPositionalFieldProperty(const sema::TypeSymbol* cls,
                                                         std::string_view name) {
    for (const sema::TypeSymbol* t = cls; t;) {
        for (sema::Symbol* m : t->members) {
            auto* fs = dynamic_cast<sema::FieldSymbol*>(m);
            if (!fs || fs->posParam == nullptr || fs->name != name) continue;
            bool isStatic = false;
            for (auto mod : fs->modifiers)
                if (mod == "static") { isStatic = true; break; }
            if (!isStatic) return fs;
        }
        t = symbol_queries::baseClassOf(t);
    }
    return nullptr;
}

const sema::EventSymbol* Emitter::classEventByName(const sema::TypeSymbol* cls,
                                                   std::string_view name) {
    for (const sema::TypeSymbol* t = cls; t;) {
        for (sema::Symbol* m : t->members) {
            auto* es = dynamic_cast<sema::EventSymbol*>(m);
            if (!es || es->name != name) continue;
            // fix #2421 (§24/§2.8.2): eventIsStatic/eventIsAsync, not
            // the bare decl-dependent bits — an event inherited from an
            // IMPORTED base (decl-null) was silently never resolved here,
            // so the implementing class's itable got a null accessor for a
            // sync imported-base event the exporter did lay out.
            if (!eventIsStatic(es) && !eventIsAsync(es) &&
                fieldIndex_.count(es))
                return es;
        }
        t = symbol_queries::baseClassOf(t);
    }
    return nullptr;
}

}  // namespace bezel::codegen
