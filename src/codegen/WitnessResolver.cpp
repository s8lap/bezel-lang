#include "codegen/WitnessResolver.hpp"

#include <memory>

#include "codegen/SymbolQueries.hpp"
#include "codegen/TypeInstantiator.hpp"
#include "sema/GenericParams.hpp"

namespace bezel::codegen {

std::vector<WitnessResolver::SlotChainLevel> WitnessResolver::slotChainLevels(
    const sema::TypeSymbol* t) const {
    std::vector<SlotChainLevel> out;
    if (!t) return out;
    out.push_back({t, {}});
    std::vector<SlotSubst::Frame> chain;  // chain[k-1]: ancestor k's parameters
    const sema::TypeSymbol* child = t;
    while (const sema::TypeSymbol* anc = symbol_queries::baseClassOf(child)) {
        SlotSubst::Frame f;
        f.names = sema::genericParamNames(anc);
        if (!f.names.empty()) {
            const sema::TypeRef* ref = symbol_queries::baseTypeRefOf(child, anc);
            if (!ref || ref->genericArgs.size() != f.names.size()) break;
            for (const sema::TypeRef* a : ref->genericArgs) f.args.push_back(a);
        }
        chain.push_back(std::move(f));
        SlotChainLevel lv{anc, {}};
        lv.subst.frames.assign(chain.rbegin(), chain.rend());
        out.push_back(std::move(lv));
        child = anc;
    }
    return out;
}

sema::MethodSymbol* WitnessResolver::findMethodByName(
    const sema::TypeSymbol* cls, std::string_view name) const {
    for (const sema::TypeSymbol* t = cls; t;) {
        for (sema::Symbol* m : t->members) {
            auto* ms = dynamic_cast<sema::MethodSymbol*>(m);
            if (ms && !symbol_queries::isStaticMethod(ms) && ms->name == name &&
                isLowered_(ms))
                return ms;
        }
        t = symbol_queries::baseClassOf(t);
    }
    return nullptr;
}

sema::MethodSymbol* WitnessResolver::findMethodBySignature(
    const sema::TypeSymbol* cls, const sema::MethodSymbol* ms,
    bool* viaWidening) const {
    if (viaWidening) *viaWidening = false;
    if (!cls || !ms) return nullptr;
    // fix #6298 (§12.1, v0.338): a generic-method override of a GENERIC
    // base's virtual (`C: B<int>` overriding `Q<U>(e: U, t: T)` as
    // `Q<V>(e: V, t: int)`) differs from the base only by the base's
    // type argument, so the unsubstituted comparison never matched it and
    // the walk reached the base's own method, an exact self-match: the
    // base body ran for a derived receiver. Both sides are read through
    // the chain substitution into `cls`'s scope (the one #6075 builds for
    // findInterfaceImpl), and an own type parameter matches by position.
    const std::vector<SlotChainLevel> levels = slotChainLevels(cls);
    const SlotSubst* msSubst = nullptr;
    for (const SlotChainLevel& lv : levels)
        if (lv.type == ms->parent) { msSubst = &lv.subst; break; }
    // fix #6301 (§12.1 / §11.2, v0.338): an INTERFACE method is read
    // through the level that names the interface (`B<T> : I<T>`): the
    // interface's own frame (its parameters -> the arguments written in
    // that level's scope), then that level's chain frames.
    SlotSubst ifaceSubst;
    // Only for a NON-generic `cls`: a generic implementer's per-
    // instantiation descriptors are not enumerated by the interface
    // dispatch (#1843), so it keeps the unsubstituted comparison (see
    // the issue filed with #6301).
    if (!msSubst && ms->parent && cls->genericParams.empty() &&
        ms->parent->kind == ast::TypeDeclKind::Interface) {
        const std::vector<std::string_view> names =
            sema::genericParamNames(ms->parent);
        for (const SlotChainLevel& lv : levels) {
            const sema::TypeRef* ref =
                symbol_queries::baseTypeRefOf(lv.type, ms->parent);
            if (!ref || ref->genericArgs.size() != names.size()) continue;
            SlotSubst::Frame f;
            f.names = names;
            for (const sema::TypeRef* a : ref->genericArgs)
                f.args.push_back(a);
            ifaceSubst.frames.push_back(std::move(f));
            for (const SlotSubst::Frame& fr : lv.subst.frames)
                ifaceSubst.frames.push_back(fr);
            msSubst = &ifaceSubst;
            break;
        }
    }
    sema::MethodSymbol* nameOnly = nullptr;
    for (const sema::TypeSymbol* t = cls; t;) {
        const SlotSubst* candSubst = nullptr;
        for (const SlotChainLevel& lv : levels)
            if (lv.type == t) { candSubst = &lv.subst; break; }
        for (sema::Symbol* m : t->members) {
            auto* cand = dynamic_cast<sema::MethodSymbol*>(m);
            if (!cand || symbol_queries::isStaticMethod(cand) ||
                cand->name != ms->name)
                continue;
            if (cand->genericParams.size() != ms->genericParams.size())
                continue;
            if (!isLowered_(cand)) continue;
            if (signatureParamsMatch(cand, ms)) return cand;
            if (msSubst && candSubst && cand != ms &&
                signatureParamsMatchUnder(cand, candSubst, ms, msSubst))
                return cand;
            // fix #10784 (§12.1, v0.363): "an override may declare a
            // parameter as `T?` where the overridden member declares
            // `T`", and "an inherited override and the member it
            // overrides being one". A WIDENED override matches `ms`
            // through neither comparison above (both demand equal
            // nullability), so the walk went on up the chain and reached
            // `ms` itself, an exact self-match: the base body ran for a
            // derived receiver. This was latent until narrow #10763 sent
            // EVERY virtual call of a generic class through this dispatch
            // (before, only a class whose instance layout moves came here;
            // the rest used the vtable slot, which holds the override).
            // `overrideTargetsMember` is #10705's §12.1 authority: it
            // collapses the chain into members, applies "it overrides the
            // exact one alone", and otherwise takes the nearest member the
            // override matches through the widening, so a widened override
            // beside an exact base twin still leaves that twin's slot alone.
            if (cand != ms && overrideTargetsMember(levels, cand, ms)) {
                if (viaWidening) *viaWidening = true;
                return cand;
            }
            if (!nameOnly) nameOnly = cand;
        }
        t = symbol_queries::baseClassOf(t);
    }
    return nameOnly;
}

sema::MethodSymbol* WitnessResolver::findInterfaceImpl(
    const sema::TypeSymbol* cls, const sema::MethodSymbol* iface) {
    if (!iface) return nullptr;
    sema::MethodSymbol* nameOnly = nullptr;
    // fix #6158 (§11.2 / §22.6, v0.338): a GENERIC interface's method is
    // matched under the class's instantiation of it (`Put(x: T)` of
    // `IL<T>` on `Both: IL<string>` is witnessed by `Put(x: string)`),
    // which is what `findInterfaceImplAt` compares. With the bare `T`
    // the passes below match nothing and the arity pick took the
    // first-declared same-arity overload, so `ib.Put("a")` ran
    // `Put(x: bool)`. Only when the class reaches the interface at
    // exactly ONE concrete instantiation: two or more get their own
    // tables from the caller (#5115).
    if (iface->parent && !iface->parent->genericParams.empty()) {
        const std::vector<const sema::TypeRef*>* only = nullptr;
        std::size_t n = 0;
        auto insts = types_.concreteGenericBases(cls);
        for (auto& inst : insts)
            if (inst.first == iface->parent) {
                ++n;
                only = &inst.second;
            }
        // A generic class listing the interface at its OWN parameter
        // (`Gen<U>: IL<U>`) has no concrete instantiation; match under
        // the arguments as written on the one class that lists it.
        std::vector<const sema::TypeRef*> written;
        const sema::TypeSymbol* lister = cls;
        if (n == 0) {
            for (const sema::TypeSymbol* t = cls; t;
                 t = symbol_queries::baseClassOf(t))
                for (std::size_t bi = 0; bi < t->baseTypes.size() &&
                                         bi < t->baseTypeRefs.size();
                     ++bi)
                    if (t->baseTypes[bi] == iface->parent &&
                        t->baseTypeRefs[bi]) {
                        ++n;
                        lister = t;
                        written.assign(
                            t->baseTypeRefs[bi]->genericArgs.begin(),
                            t->baseTypeRefs[bi]->genericArgs.end());
                        only = &written;
                    }
        }
        // fix #6075 (§12.1 / §14.1, v0.338): arguments written on an
        // ANCESTOR (`G<T>: IG<T>` reached from `D<U>: G<U>`) name that
        // ancestor's parameters, which findInterfaceImplAt compares
        // against each candidate unsubstituted: `D.Foo(x: Array<U>)`
        // failed against `Array<T>` and the base's `Foo(x: Array<T>)`
        // became the witness. That case goes to the chain-substituted
        // match below, which reads both sides into `cls`'s scope.
        if (n == 1 && lister == cls)
            if (sema::MethodSymbol* at =
                    findInterfaceImplAt(cls, iface, *only))
                return at;
    }
    // fix #5999 (§22.6 / §11.2, v0.338): among same-name same-arity
    // overloads the witness is the one whose parameter types equal the
    // interface method's (an implementation may widen `T` to `T?`), so a
    // call through the interface reaches the overload sema resolved.
    // Types that cannot be compared (a generic interface's unsubstituted
    // `T`) never match here and keep the arity pick below.
    auto paramTy = [&](const sema::Symbol* p) -> const sema::TypeRef* {
        auto* ps = dynamic_cast<const sema::ParameterSymbol*>(p);
        if (!ps) return nullptr;
        const sema::TypeRef* t = ps->resolvedDeclType;
        if (!t && ps->declType) t = ctx_.resolvedType(*ps->declType);
        return t;
    };
    // fix #6075: the interface's parameters read through the arguments the
    // implementing class chain gives it, each candidate's through its own
    // ancestor substitution (same construction as findIndexer).
    const std::vector<SlotChainLevel> levels = slotChainLevels(cls);
    SlotSubst ifaceSubst;
    for (const SlotChainLevel& lv : levels) {
        const sema::TypeSymbol* ifc = iface->parent;
        const sema::TypeRef* ref =
            ifc ? symbol_queries::baseTypeRefOf(lv.type, ifc) : nullptr;
        if (!ref) continue;
        SlotSubst::Frame f;
        f.names = sema::genericParamNames(ifc);
        if (f.names.empty() || ref->genericArgs.size() != f.names.size()) break;
        for (const sema::TypeRef* a : ref->genericArgs) f.args.push_back(a);
        ifaceSubst.frames.push_back(std::move(f));
        for (const auto& fr : lv.subst.frames) ifaceSubst.frames.push_back(fr);
        break;
    }
    auto sigMatches = [&](const sema::MethodSymbol* ms,
                          const SlotSubst& cs, bool widen) {
        for (std::size_t i = 0; i < ms->params.size(); ++i) {
            const sema::TypeRef* ct = paramTy(ms->params[i]);
            const sema::TypeRef* it = paramTy(iface->params[i]);
            if (!ct || !it) return false;
            if (!witnessParamEqualUnder(ct, &cs, 0, it, &ifaceSubst, 0,
                                        widen && i < ms->params.size()))
                return false;
        }
        return true;
    };
    for (int widen = 0; widen < 2; ++widen) {
        for (const SlotChainLevel& lv : levels) {
            for (sema::Symbol* m : lv.type->members) {
                auto* ms = dynamic_cast<sema::MethodSymbol*>(m);
                if (!ms || symbol_queries::isStaticMethod(ms) ||
                    ms->name != iface->name || !isLowered_(ms) ||
                    ms->params.size() != iface->params.size())
                    continue;
                // fix #10705 (§12.1 / §11.2, v0.361): a base declaration
                // that a more-derived `override` supersedes is NOT the
                // member the class has (§12.1: "an inherited override and
                // the member it overrides being one"), so it is not the
                // witness — §11.2 judges the witness "at the implementing
                // type's declaration", where the member is the OVERRIDE.
                // Without this the exact-match pass took the base's
                // declaration and the widened pass never ran, so the
                // override's body never executed.
                if (supersededByOverride(levels, ms)) continue;
                if (sigMatches(ms, lv.subst, widen != 0)) return ms;
            }
        }
    }
    for (const sema::TypeSymbol* t = cls; t;) {
        for (sema::Symbol* m : t->members) {
            auto* ms = dynamic_cast<sema::MethodSymbol*>(m);
            if (!ms || symbol_queries::isStaticMethod(ms) ||
                ms->name != iface->name || !isLowered_(ms))
                continue;
            if (ms->params.size() == iface->params.size()) return ms;
            if (!nameOnly) nameOnly = ms;  // remember first name match
        }
        t = symbol_queries::baseClassOf(t);
    }
    return nameOnly;
}

sema::MethodSymbol* WitnessResolver::findInterfaceImplAt(
    const sema::TypeSymbol* cls, const sema::MethodSymbol* iface,
    const std::vector<const sema::TypeRef*>& args,
    const std::unordered_map<std::string_view, const sema::TypeRef*>*
        classSubst) {
    if (!iface || !iface->parent) return nullptr;
    const sema::TypeSymbol* idecl = iface->parent;
    if (idecl->genericParams.size() != args.size() || args.empty())
        return nullptr;
    std::unordered_map<std::string_view, const sema::TypeRef*> subst;
    for (std::size_t i = 0; i < args.size(); ++i)
        if (idecl->genericParams[i])
            subst[idecl->genericParams[i]->name] = args[i];
    // The interface parameter's type under `subst`. A bare type-parameter
    // reference (resolved or AST-only, as a builtin interface's may be)
    // maps straight to its argument, carrying a `T?` declaration's
    // nullability; anything else goes through `substitute`.
    auto ifaceParamTy = [&](const sema::ParameterSymbol* p)
        -> const sema::TypeRef* {
        std::string_view head;
        bool nullable = false;
        const sema::TypeRef* rt = p->resolvedDeclType;
        // fix #6158: a LOCALLY declared interface's parameter carries
        // only its AST type, so a non-parameter type beside the `T` one
        // (`Put(x: bool)`, `F(x: Animal, y: T)`) read as null here and
        // the overload naming it could never be the witness.
        if (!rt && p->declType) rt = ctx_.resolvedType(*p->declType);
        if (rt && rt->kind == sema::TypeRef::Kind::Named &&
            !rt->declaration && rt->genericArgs.empty()) {
            head = rt->headName();
            nullable = rt->nullable;
        } else if (!rt && p->declType &&
                   p->declType->kind == ast::TypeKind::Named &&
                   p->declType->genericArgs.empty() && p->declType->name &&
                   p->declType->name->parts.size() == 1) {
            head = p->declType->name->parts[0];
            nullable = p->declType->nullable;
        }
        if (!head.empty()) {
            auto it = subst.find(head);
            if (it == subst.end() || !it->second) return rt;
            if (nullable && !it->second->nullable) {
                auto nn = std::make_unique<sema::TypeRef>(*it->second);
                nn->nullable = true;
                return types_.adopt(std::move(nn));
            }
            return it->second;
        }
        return rt ? types_.substitute(rt, subst) : nullptr;
    };
    // fix #6158 (§11.2 / §22.6, v0.338): two declaration-less Named
    // types are the same type only under the same name — a built-in
    // class (`Exception` beside `ArgumentException`) or a type parameter
    // — where `signatureTypesEqual` alone calls any two equal. And the
    // EXACT witness is looked for before the `T` -> `T?` widening one:
    // with `F(x: T?)` declared before `F(x: T)` in the class, a single
    // pass handed the interface's `F(x: T)` slot to the widened overload.
    auto sameTy = [](const sema::TypeRef* ct, const sema::TypeRef* it) {
        if (ct->kind == sema::TypeRef::Kind::Named &&
            it->kind == sema::TypeRef::Kind::Named && !ct->declaration &&
            !it->declaration && ct->headName() != it->headName())
            return false;
        // fix #6228 (§11.2, v0.338): exact, as #6171's witness test —
        // `Array<string>` is not `Array<int>`'s witness.
        return signatureTypesEqual(ct, it, true);
    };
    for (int widen = 0; widen < 2; ++widen) {
        for (const sema::TypeSymbol* t = cls; t;
             t = symbol_queries::baseClassOf(t)) {
            for (sema::Symbol* m : t->members) {
                auto* ms = dynamic_cast<sema::MethodSymbol*>(m);
                if (!ms || symbol_queries::isStaticMethod(ms) ||
                    ms->name != iface->name || !isLowered_(ms) ||
                    ms->params.size() != iface->params.size())
                    continue;
                bool match = true;
                for (std::size_t i = 0; match && i < ms->params.size();
                     ++i) {
                    auto* cp = dynamic_cast<const sema::ParameterSymbol*>(
                        ms->params[i]);
                    auto* ip = dynamic_cast<const sema::ParameterSymbol*>(
                        iface->params[i]);
                    const sema::TypeRef* ct =
                        cp ? cp->resolvedDeclType : nullptr;
                    if (!ct && cp && cp->declType)
                        ct = ctx_.resolvedType(*cp->declType);
                    if (ct && classSubst)
                        ct = types_.substitute(ct, *classSubst);
                    const sema::TypeRef* it =
                        ip ? ifaceParamTy(ip) : nullptr;
                    if (!ct || !it) { match = false; break; }
                    if (sameTy(ct, it)) continue;
                    // §11.2: an implementation may widen `T` to `T?`.
                    if (widen && ct->nullable && !it->nullable) {
                        sema::TypeRef stripped = *ct;
                        stripped.nullable = false;
                        if (sameTy(&stripped, it)) continue;
                    }
                    match = false;
                }
                if (match) {
                    // fix #10705 (§12.1 / §11.2, v0.361): the
                    // superseded-candidate skip `findInterfaceImpl`
                    // applies is DELIBERATELY NOT applied here: this
                    // matcher reads a GENERIC interface's member at a
                    // concrete instantiation, and the widened witness it
                    // would pick needs the itable nullability-widening
                    // thunk (`ensureNullableWideningThunk`) — whose
                    // interface-side ABI is the ERASED type parameter, so
                    // the thunk it emits is malformed for a generic
                    // interface whose argument is a NON-nullable value
                    // type (`IG<long>` with `M(x: long?)`: the erased `T`
                    // lowers to the placeholder, not to `long`). That
                    // malformed-IR crash is PRE-EXISTING and reachable on
                    // the base without any override (a class that declares
                    // the widened member itself), so this path keeps the
                    // base's declaration as the witness until the thunk's
                    // generic erasure is fixed.
                    return ms;
                }
            }
        }
    }
    return nullptr;
}

bool WitnessResolver::supersededByOverride(
    const std::vector<SlotChainLevel>& levels,
    const sema::MethodSymbol* b) const {
    if (!b || !b->parent) return false;
    long bLevel = -1;
    for (std::size_t i = 0; i < levels.size(); ++i)
        if (levels[i].type == b->parent) { bLevel = static_cast<long>(i); break; }
    if (bLevel <= 0) return false;   // no more-derived level to hold an override
    for (long i = 0; i < bLevel; ++i)
        for (sema::Symbol* m : levels[static_cast<std::size_t>(i)].type->members) {
            auto* d = dynamic_cast<sema::MethodSymbol*>(m);
            if (!d || d == b) continue;
            // Only a same-name, same-arity member can override `b`.
            if (d->name != b->name ||
                d->params.size() != b->params.size())
                continue;
            if (overrideTargetsMember(levels, d, b)) return true;
        }
    return false;
}

bool WitnessResolver::signatureParamsMatchUnder(const sema::MethodSymbol* a,
                                                const SlotSubst* as,
                                                const sema::MethodSymbol* b,
                                                const SlotSubst* bs) const {
    if (a->params.size() != b->params.size()) return false;
    auto ownIndex = [](const sema::MethodSymbol* m,
                       const sema::TypeRef* tr) -> int {
        std::string_view nm = slotBareParamName(tr);
        if (nm.empty()) return -1;
        for (std::size_t i = 0; i < m->genericParams.size(); ++i)
            if (m->genericParams[i] && m->genericParams[i]->name == nm)
                return static_cast<int>(i);
        return -1;
    };
    auto paramTy = [&](const sema::Symbol* p) -> const sema::TypeRef* {
        auto* ps = dynamic_cast<const sema::ParameterSymbol*>(p);
        if (!ps) return nullptr;
        const sema::TypeRef* t = ps->resolvedDeclType;
        if (!t && ps->declType) t = ctx_.resolvedType(*ps->declType);
        return t;
    };
    auto eq = [&](auto& self, const sema::TypeRef* x, std::size_t xf,
                  const sema::TypeRef* y, std::size_t yf) -> bool {
        if (!x || !y) return false;
        int xo = xf == 0 ? ownIndex(a, x) : -1;
        int yo = yf == 0 ? ownIndex(b, y) : -1;
        if (xo >= 0 || yo >= 0)
            return xo == yo && x->nullable == y->nullable;
        SlotResolved xr = resolveSlotParam(x, as, xf);
        SlotResolved yr = resolveSlotParam(y, bs, yf);
        const sema::TypeRef* rx = xr.type;
        const sema::TypeRef* ry = yr.type;
        if (!rx || !ry || rx->kind != ry->kind ||
            (x->nullable || rx->nullable) != (y->nullable || ry->nullable))
            return false;
        if (rx->kind == sema::TypeRef::Kind::Named) {
            if (rx->declaration != ry->declaration) return false;
            if (!rx->declaration && rx->headName() != ry->headName())
                return false;
            if (rx->genericArgs.size() != ry->genericArgs.size())
                return false;
            for (std::size_t k = 0; k < rx->genericArgs.size(); ++k)
                if (!self(self, rx->genericArgs[k], xr.frame,
                          ry->genericArgs[k], yr.frame))
                    return false;
            return true;
        }
        // fix #6301 (§12.1, v0.338): a function / inline-array type is
        // compared structurally THROUGH the frames, so a class parameter
        // inside it (`(T) -> U`) is read as its argument.
        if (rx->kind == sema::TypeRef::Kind::Function) {
            if (rx->funcParams.size() != ry->funcParams.size() ||
                rx->funcReturnOwned != ry->funcReturnOwned)
                return false;
            for (std::size_t k = 0; k < rx->funcParams.size(); ++k)
                if (rx->funcParams[k].modifier !=
                        ry->funcParams[k].modifier ||
                    !self(self, rx->funcParams[k].type, xr.frame,
                          ry->funcParams[k].type, yr.frame))
                    return false;
            if (!rx->funcReturn && !ry->funcReturn) return true;
            return self(self, rx->funcReturn, xr.frame, ry->funcReturn,
                        yr.frame);
        }
        if (rx->kind == sema::TypeRef::Kind::InlineArray) {
            if (rx->arrayOwned != ry->arrayOwned) return false;
            if (rx->arraySizeValue >= 0 && ry->arraySizeValue >= 0 &&
                rx->arraySizeValue != ry->arraySizeValue)
                return false;
            return self(self, rx->arrayElement, xr.frame, ry->arrayElement,
                        yr.frame);
        }
        sema::TypeRef nx = *rx, ny = *ry;
        nx.nullable = ny.nullable = false;
        return signatureTypesEqual(&nx, &ny, true);
    };
    for (std::size_t i = 0; i < a->params.size(); ++i)
        if (!eq(eq, paramTy(a->params[i]), 0, paramTy(b->params[i]), 0))
            return false;
    return true;
}

bool WitnessResolver::overrideTargetsMember(
    const std::vector<SlotChainLevel>& levels, const sema::MethodSymbol* d,
    const sema::MethodSymbol* b) const {
    if (!d || !b || d == b) return false;
    if (!d->parent) return false;
    // Only an `override` supersedes a base member: §12.2 forbids a plain
    // same-name member in a derived class (a hiding error), so a
    // same-name, same-arity member at a more-derived level is an
    // override or nothing.
    auto isOverrideDecl = [](const sema::MethodSymbol* m) {
        for (auto mod : m->modifiers)
            if (mod == "override") return true;
        return false;
    };
    if (!isOverrideDecl(d)) return false;
    if (d->name != b->name) return false;
    if (d->params.size() != b->params.size()) return false;
    auto levelOf = [&](const sema::TypeSymbol* t) -> long {
        for (std::size_t i = 0; i < levels.size(); ++i)
            if (levels[i].type == t) return static_cast<long>(i);
        return -1;
    };
    const long dLevel = levelOf(d->parent);
    const long bLevel = levelOf(b->parent);
    if (dLevel < 0 || bLevel < 0 || dLevel >= bLevel) return false;
    auto paramTy = [&](const sema::Symbol* p) -> const sema::TypeRef* {
        auto* ps = dynamic_cast<const sema::ParameterSymbol*>(p);
        if (!ps) return nullptr;
        const sema::TypeRef* t = ps->resolvedDeclType;
        if (!t && ps->declType) t = ctx_.resolvedType(*ps->declType);
        return t;
    };
    auto paramMod = [&](const sema::Symbol* p) -> std::string_view {
        auto* ps = dynamic_cast<const sema::ParameterSymbol*>(p);
        return ps ? std::string_view(ps->modifier) : std::string_view();
    };
    // `x`'s parameter against `y`'s, each side read through its OWN chain
    // substitution. `widen` admits §11.2 rule 1's nullability widening
    // (the DERIVED side is the nullable one, as §12.1's allowance has it).
    auto paramsMatch = [&](const sema::MethodSymbol* x,
                           const SlotSubst* xSubst,
                           const sema::MethodSymbol* y,
                           const SlotSubst* ySubst, bool widen) {
        for (std::size_t i = 0; i < x->params.size(); ++i) {
            const sema::TypeRef* xt = paramTy(x->params[i]);
            const sema::TypeRef* yt = paramTy(y->params[i]);
            if (!xt || !yt) return false;
            // §12.1: "parameter modifiers must match the base member
            // exactly" — a by-ref parameter and a by-value one are
            // different overloads (§22.6), so a widened override never
            // matches a by-ref base member.
            if (paramMod(x->params[i]) != paramMod(y->params[i]))
                return false;
            if (!witnessParamEqualUnder(xt, xSubst, 0, yt, ySubst, 0, widen))
                return false;
        }
        return true;
    };
    // ONE MEMBER of the chain: §12.1: "an inherited override and the
    // member it overrides being one".  `rep` is the member's most-derived
    // declaration — its signature, and the one the next override down the
    // chain matches; `decls` are the member's declarations, base one
    // first.
    struct ChainMember {
        const sema::MethodSymbol* rep = nullptr;
        long level = 0;
        std::vector<const sema::MethodSymbol*> decls;
    };
    // THE CHAIN'S MEMBERS.  The scan runs from the FARTHEST level up, so
    // that each override is compared against the members its ancestors
    // have already formed.  A declaration that is not an `override` opens
    // a member of its own; an `override` belongs to the member it
    // overrides — the EXACT member it matches, else the NEAREST member it
    // matches through the admitted widening (§12.1's "it overrides the
    // exact one alone", and its monotone-down-the-chain rule).
    std::vector<ChainMember> members;
    for (long i = static_cast<long>(levels.size()) - 1; i > dLevel; --i) {
        for (sema::Symbol* m : levels[static_cast<std::size_t>(i)].type->members) {
            auto* c = dynamic_cast<sema::MethodSymbol*>(m);
            if (!c || c == d || c->name != b->name ||
                c->params.size() != b->params.size())
                continue;
            if (!isOverrideDecl(c)) {
                members.push_back(ChainMember{c, i, {c}});
                continue;
            }
            std::size_t exactIdx = members.size();
            std::size_t wideIdx = members.size();
            for (std::size_t k = 0; k < members.size(); ++k) {
                const ChainMember& mem = members[k];
                const SlotSubst* memSubst =
                    &levels[static_cast<std::size_t>(mem.level)].subst;
                if (paramsMatch(c, &levels[static_cast<std::size_t>(i)].subst,
                                mem.rep, memSubst, false)) {
                    if (exactIdx == members.size() ||
                        mem.level < members[exactIdx].level)
                        exactIdx = k;
                } else if (paramsMatch(c, &levels[static_cast<std::size_t>(i)].subst,
                                       mem.rep, memSubst, true)) {
                    if (wideIdx == members.size() ||
                        mem.level < members[wideIdx].level)
                        wideIdx = k;
                }
            }
            const std::size_t idx =
                exactIdx != members.size() ? exactIdx : wideIdx;
            if (idx == members.size()) {
                // It overrides nothing in this chain: a member of its own.
                members.push_back(ChainMember{c, i, {c}});
            } else {
                members[idx].rep = c;
                members[idx].level = i;
                members[idx].decls.push_back(c);
            }
        }
    }
    // THE OVERRIDE'S TARGET: the EXACT member it matches, else the
    // NEAREST member it matches through the admitted widening (§12.1:
    // "an override matches against the *nearest* overridden declaration").
    std::size_t exactIdx = members.size();
    std::size_t wideIdx = members.size();
    for (std::size_t k = 0; k < members.size(); ++k) {
        const ChainMember& mem = members[k];
        const SlotSubst* memSubst =
            &levels[static_cast<std::size_t>(mem.level)].subst;
        if (paramsMatch(d, &levels[static_cast<std::size_t>(dLevel)].subst,
                        mem.rep, memSubst, false)) {
            if (exactIdx == members.size() ||
                mem.level < members[exactIdx].level)
                exactIdx = k;
        } else if (paramsMatch(d, &levels[static_cast<std::size_t>(dLevel)].subst,
                               mem.rep, memSubst, true)) {
            if (wideIdx == members.size() ||
                mem.level < members[wideIdx].level)
                wideIdx = k;
        }
    }
    const std::size_t idx = exactIdx != members.size() ? exactIdx : wideIdx;
    if (idx == members.size()) return false;
    // `b` belongs to the targeted member iff the override targets the
    // member `b` is a declaration of.
    for (const sema::MethodSymbol* decl : members[idx].decls)
        if (decl == b) return true;
    return false;
}

bool WitnessResolver::signatureParamsMatch(const sema::MethodSymbol* a,
                                           const sema::MethodSymbol* b) const {
    if (!a || !b) return false;
    if (a->params.size() != b->params.size()) return false;
    auto isOwnTypeParamRef = [](const sema::MethodSymbol* m,
                                const ast::Type* t) {
        if (!t || t->kind != ast::TypeKind::Named) return false;
        if (t->genericArgs.size() != 0) return false;
        if (!t->name || t->name->parts.size() != 1) return false;
        std::string_view nm = t->name->parts[0];
        for (const auto* gp : m->genericParams)
            if (gp && gp->name == nm) return true;
        return false;
    };
    for (size_t i = 0; i < a->params.size(); ++i) {
        const auto* pa = dynamic_cast<const sema::ParameterSymbol*>(a->params[i]);
        const auto* pb = dynamic_cast<const sema::ParameterSymbol*>(b->params[i]);
        if (!pa || !pb) return false;
        const sema::TypeRef* ta = pa->resolvedDeclType;
        const sema::TypeRef* tb = pb->resolvedDeclType;
        // fix #5124 (§11 override semantics / §2.8.3 rule 4, v0.313): a
        // LOCAL formal may carry only its AST type (resolved through the
        // side table) while an IMPORTED one carries only the wire-built
        // `resolvedDeclType`. Comparing the two needs both as TypeRefs;
        // before, the mixed pair fell to the AST-only fallback, failed,
        // and an importer's override of an imported virtual generic
        // method was not recognised as one (MEASURED: its base-typed
        // receiver ran the base body, 127 where the twin gives 37).
        // Only the MIXED pair is resolved; two AST-only formals keep the
        // #5113 T40 structural fallback below unchanged.
        if (!ta && tb && pa->declType) ta = ctx_.resolvedType(*pa->declType);
        else if (ta && !tb && pb->declType)
            tb = ctx_.resolvedType(*pb->declType);
        if (ta && tb) {
            if (!signatureTypesEqual(ta, tb)) return false;
            continue;
        }
        // Fall back to the AST `ast::Type*`. An override's parameter AST is
        // freshly allocated even when its source text matches the base's
        // (fix #5113 T40, spec §22.6 / §14.2, v0.307), so pointer equality
        // alone misses same-text overrides; compare structurally.
        if (pa->declType && pb->declType) {
            if (astTypesEqual(pa->declType, pb->declType)) continue;
            // fix #6228 (§14.2 / §22.6, v0.338): an own type parameter
            // nested in a type argument (`S<V>(x: Array<V>)` against an
            // interface's `S<U>(x: Array<U>)`) is the same kind of thing
            // at the same position as a top-level one, so the walk
            // recurses; before, only a top-level own `<T>` matched and
            // the nested pair fell to the arity pick.
            auto sameOwnShape = [&](auto& self, const ast::Type* x,
                                    const ast::Type* y) -> bool {
                if (!x || !y) return false;
                if (isOwnTypeParamRef(a, x) && isOwnTypeParamRef(b, y))
                    return true;
                // fix #6228 (§22.6 / §14.2, v0.338): a function-typed
                // formal's parameters and return are walked the same way,
                // so `(V) -> int` of `T<V>` meets `(U) -> int` of an
                // interface's `T<U>` position for position.
                if (x->kind == ast::TypeKind::Function &&
                    y->kind == ast::TypeKind::Function) {
                    if (x->nullable != y->nullable ||
                        x->funcReturnOwned != y->funcReturnOwned ||
                        x->funcParams.size() != y->funcParams.size())
                        return false;
                    for (size_t k = 0; k < x->funcParams.size(); ++k) {
                        if (x->funcParams[k].modifier !=
                                y->funcParams[k].modifier ||
                            !self(self, x->funcParams[k].type.get(),
                                  y->funcParams[k].type.get()))
                            return false;
                    }
                    return (!x->funcReturn && !y->funcReturn) ||
                           self(self, x->funcReturn.get(),
                                y->funcReturn.get());
                }
                if (x->kind != ast::TypeKind::Named ||
                    y->kind != ast::TypeKind::Named ||
                    x->nullable != y->nullable || !x->name || !y->name ||
                    x->name->parts.size() != y->name->parts.size() ||
                    x->genericArgs.size() != y->genericArgs.size())
                    return false;
                for (size_t k = 0; k < x->name->parts.size(); ++k)
                    if (x->name->parts[k] != y->name->parts[k]) return false;
                for (size_t k = 0; k < x->genericArgs.size(); ++k)
                    if (!self(self, x->genericArgs[k].get(),
                              y->genericArgs[k].get()))
                        return false;
                return true;
            };
            if (sameOwnShape(sameOwnShape, pa->declType, pb->declType))
                continue;
            return false;
        }
        return false;
    }
    return true;
}

bool WitnessResolver::witnessParamEqualUnder(
    const sema::TypeRef* c, const SlotSubst* cs, std::size_t cf,
    const sema::TypeRef* i, const SlotSubst* is, std::size_t ifr, bool widen) {
    if (!c || !i) return c == i;
    bool cn = c->nullable, in = i->nullable;
    SlotResolved cr = resolveSlotParam(c, cs, cf);
    SlotResolved ir = resolveSlotParam(i, is, ifr);
    if (!cr.type || !ir.type) return false;
    cn = cn || cr.type->nullable;
    in = in || ir.type->nullable;
    if (cn != in && !(widen && cn && !in)) return false;
    if (cr.type->kind == sema::TypeRef::Kind::Named &&
        ir.type->kind == sema::TypeRef::Kind::Named &&
        !cr.type->genericArgs.empty() &&
        cr.type->genericArgs.size() == ir.type->genericArgs.size()) {
        if (!cr.type->declaration && !ir.type->declaration) {
            if (cr.type->headName() != ir.type->headName()) return false;
        } else if (cr.type->declaration != ir.type->declaration) {
            return false;
        }
        for (std::size_t k = 0; k < cr.type->genericArgs.size(); ++k)
            if (!witnessParamEqualUnder(cr.type->genericArgs[k], cs,
                                        cr.frame, ir.type->genericArgs[k],
                                        is, ir.frame, false))
                return false;
        return true;
    }
    if (cr.type->kind == sema::TypeRef::Kind::Function &&
        ir.type->kind == sema::TypeRef::Kind::Function) {
        if (cr.type->funcParams.size() != ir.type->funcParams.size() ||
            cr.type->funcReturnOwned != ir.type->funcReturnOwned)
            return false;
        for (std::size_t k = 0; k < cr.type->funcParams.size(); ++k)
            if (cr.type->funcParams[k].modifier !=
                    ir.type->funcParams[k].modifier ||
                !witnessParamEqualUnder(cr.type->funcParams[k].type, cs,
                                        cr.frame,
                                        ir.type->funcParams[k].type, is,
                                        ir.frame, false))
                return false;
        return witnessParamEqualUnder(cr.type->funcReturn, cs, cr.frame,
                                      ir.type->funcReturn, is, ir.frame,
                                      false);
    }
    sema::TypeRef a = *cr.type, b = *ir.type;
    a.nullable = false;
    b.nullable = false;
    return signatureTypesEqual(&a, &b, true);
}

bool WitnessResolver::signatureTypesEqual(const sema::TypeRef* a,
                                          const sema::TypeRef* b,
                                          bool exact) {
    if (a == b) return true;
    if (!a || !b) return false;
    if (a->kind != b->kind) return false;
    if (a->nullable != b->nullable) return false;
    switch (a->kind) {
        case sema::TypeRef::Kind::Primitive:
            return a->primitive == b->primitive;
        case sema::TypeRef::Kind::Named: {
            // Both are type-parameter references (no declaration): treat
            // as equivalent. The candidate is in the same method-param
            // position, so its own `<T>` (or `<U>`) is the same "kind of
            // thing" — comparing the *name* would be wrong because the
            // override redeclares the type param under its own scope.
            if (!a->declaration && !b->declaration && !exact) return true;
            if (!a->declaration && !b->declaration &&
                a->headName() != b->headName())
                return false;
            if ((a->declaration == nullptr) != (b->declaration == nullptr))
                return false;
            if (a->declaration && a->declaration != b->declaration)
                return false;
            if (a->genericArgs.size() != b->genericArgs.size()) return false;
            for (size_t i = 0; i < a->genericArgs.size(); ++i) {
                if (!signatureTypesEqual(a->genericArgs[i],
                                         b->genericArgs[i], exact))
                    return false;
            }
            return true;
        }
        case sema::TypeRef::Kind::Unit:
        case sema::TypeRef::Kind::Error:
            return true;
        case sema::TypeRef::Kind::InlineArray:
            if (!exact) return false;  // not part of #5113 repro shapes
            if (a->arrayOwned != b->arrayOwned) return false;
            if (a->arraySizeValue >= 0 && b->arraySizeValue >= 0 &&
                a->arraySizeValue != b->arraySizeValue)
                return false;
            return signatureTypesEqual(a->arrayElement, b->arrayElement,
                                       true);
        case sema::TypeRef::Kind::Function:
            if (!exact) return false;  // not part of #5113 repro shapes
            if (a->funcParams.size() != b->funcParams.size() ||
                a->funcReturnOwned != b->funcReturnOwned)
                return false;
            for (size_t i = 0; i < a->funcParams.size(); ++i)
                if (a->funcParams[i].modifier != b->funcParams[i].modifier ||
                    !signatureTypesEqual(a->funcParams[i].type,
                                         b->funcParams[i].type, true))
                    return false;
            return signatureTypesEqual(a->funcReturn, b->funcReturn, true);
    }
    return false;
}

bool WitnessResolver::astTypesEqual(const ast::Type* a, const ast::Type* b) {
    if (a == b) return true;
    if (!a || !b) return false;
    if (a->kind != b->kind) return false;
    if (a->nullable != b->nullable) return false;
    if (a->kind == ast::TypeKind::Named) {
        const auto* an = a->name.get();
        const auto* bn = b->name.get();
        if (!an || !bn) return an == bn;
        if (an->parts.size() != bn->parts.size()) return false;
        for (size_t k = 0; k < an->parts.size(); ++k)
            if (an->parts[k] != bn->parts[k]) return false;
        if (a->genericArgs.size() != b->genericArgs.size()) return false;
        for (size_t k = 0; k < a->genericArgs.size(); ++k)
            if (!astTypesEqual(a->genericArgs[k].get(),
                               b->genericArgs[k].get()))
                return false;
        return true;
    }
    // Unit / InlineArray / Function: not part of the #5113 T40 path.
    return false;
}

}  // namespace bezel::codegen
