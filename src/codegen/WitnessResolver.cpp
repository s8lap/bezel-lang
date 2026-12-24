#include "codegen/WitnessResolver.hpp"

#include <algorithm>
#include <memory>

#include "codegen/SymbolQueries.hpp"
#include "codegen/TypeInstantiator.hpp"
#include "sema/GenericParams.hpp"
#include "sema/TypeBoundConformance.hpp"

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

sema::MemberSymbol* WitnessResolver::findParameterlessWitness(
    const sema::TypeSymbol* cls, std::string_view name, bool orAbstract) const {
    for (const sema::TypeSymbol* t = cls; t; t = symbol_queries::baseClassOf(t))
        for (sema::Symbol* m : t->members) {
            auto* member = dynamic_cast<sema::MemberSymbol*>(m);
            if (!member || member->name != name ||
                (member->visibility != ast::Visibility::Public &&
                 member->visibility != ast::Visibility::None) ||
                std::find(member->modifiers.begin(), member->modifiers.end(),
                          "static") != member->modifiers.end())
                continue;
            if (auto* ms = dynamic_cast<sema::MethodSymbol*>(m)) {
                if (ms->params.empty() && ms->genericParams.empty() &&
                    (isLowered_(ms) || (orAbstract && hasVtableSlot_(ms))))
                    return ms;
            } else if (auto* ps = dynamic_cast<sema::PropertySymbol*>(m)) {
                if (!ps->isIndexer) return ps;
            }
        }
    return nullptr;
}

sema::MethodSymbol* WitnessResolver::getEnumeratorOf(const sema::TypeSymbol* cls,
                                                     bool orAbstract) const {
    return dynamic_cast<sema::MethodSymbol*>(
        findParameterlessWitness(cls, "GetEnumerator", orAbstract));
}

sema::MethodSymbol* WitnessResolver::findMethodBySignature(
    const sema::TypeSymbol* cls, const sema::MethodSymbol* ms,
    bool* viaWidening) const {
    if (viaWidening) *viaWidening = false;
    if (!cls || !ms) return nullptr;
    // Both sides are also compared in `cls`'s scope, because an override in
    // `C: B<int>` spells the base's `T` as `int`.
    const std::vector<SlotChainLevel> levels = slotChainLevels(cls);
    const SlotSubst* msSubst = nullptr;
    for (const SlotChainLevel& lv : levels)
        if (lv.type == ms->parent) { msSubst = &lv.subst; break; }
    // An interface method is read through the level that names the interface:
    // the interface's own frame, then that level's frames.
    SlotSubst ifaceSubst;
    // Only for a non-generic `cls`: interface dispatch does not enumerate the
    // per-instantiation descriptors of a generic implementer.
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
            // A widened override matches neither way above. Without this the
            // walk would go on to `ms` itself and return the base's method.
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
    // A generic interface's method is matched under the arguments `cls` gives
    // it. This applies when `cls` reaches the interface at exactly one
    // instantiation; the callers build a separate table for each of several.
    if (iface->parent && !iface->parent->genericParams.empty()) {
        const std::vector<const sema::TypeRef*>* only = nullptr;
        std::size_t n = 0;
        auto insts = types_.concreteGenericBases(cls);
        for (auto& inst : insts)
            if (inst.first == iface->parent) {
                ++n;
                only = &inst.second;
            }
        // A generic class that lists the interface at its own parameter
        // (`Gen<U>: IL<U>`) has no concrete instantiation; match under the
        // arguments as the class writes them.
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
        // Arguments written on an ancestor name that ancestor's parameters.
        // The chain-substituted match below reads both sides in `cls`'s scope.
        if (n == 1 && lister == cls)
            if (sema::MethodSymbol* at =
                    findInterfaceImplAt(cls, iface, *only))
                return at;
    }
    // The interface's parameters are read through the arguments the class chain
    // gives it, and each candidate's through its own level's substitution.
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
    if (sema::MethodSymbol* ms = matchInChain(levels, iface, ifaceSubst, isLowered_).method)
        return ms;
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

WitnessResolver::ChainMatch WitnessResolver::matchInChain(
    const std::vector<SlotChainLevel>& levels, const sema::MethodSymbol* iface,
    const SlotSubst& ifaceSubst, const IsLowered& usable) const {
    auto paramTy = [&](const sema::Symbol* p) -> const sema::TypeRef* {
        auto* ps = dynamic_cast<const sema::ParameterSymbol*>(p);
        if (!ps) return nullptr;
        const sema::TypeRef* t = ps->resolvedDeclType;
        if (!t && ps->declType) t = ctx_.resolvedType(*ps->declType);
        return t;
    };
    auto sigMatches = [&](const sema::MethodSymbol* ms, const SlotSubst& cs,
                          bool widen) {
        for (std::size_t i = 0; i < ms->params.size(); ++i) {
            const sema::TypeRef* ct = paramTy(ms->params[i]);
            const sema::TypeRef* it = paramTy(iface->params[i]);
            if (!ct || !it) return false;
            if (!witnessParamEqualUnder(ct, &cs, 0, it, &ifaceSubst, 0, widen))
                return false;
        }
        return true;
    };
    for (bool widen : {false, true}) {
        for (const SlotChainLevel& lv : levels) {
            for (sema::Symbol* m : lv.type->members) {
                auto* ms = dynamic_cast<sema::MethodSymbol*>(m);
                if (!ms || symbol_queries::isStaticMethod(ms) ||
                    ms->name != iface->name || !sema::memberIsPublic(ms) ||
                    ms->params.size() != iface->params.size() || !usable(ms))
                    continue;
                if (supersededByOverride(levels, ms)) continue;
                if (sigMatches(ms, lv.subst, widen)) return {ms, &lv};
            }
        }
    }
    return {};
}

std::vector<WitnessResolver::SlotChainLevel> WitnessResolver::levelsAt(
    const sema::TypeRef* type) const {
    if (!type || !type->declaration) return {};
    // The chain's levels end at the parameters of `type`'s declaration; one
    // more frame binds those.
    SlotSubst::Frame own{sema::genericParamNames(type->declaration),
                         {type->genericArgs.begin(), type->genericArgs.end()}};
    if (own.names.size() != own.args.size()) return {};
    std::vector<SlotChainLevel> levels = slotChainLevels(type->declaration);
    for (SlotChainLevel& lv : levels) lv.subst.frames.push_back(own);
    return levels;
}

WitnessResolver::TypeArgs WitnessResolver::composedArgs(
    const SlotSubst& subst) const {
    // Each frame's arguments are written in the next frame's parameters.
    TypeArgs out;
    for (auto f = subst.frames.rbegin(); f != subst.frames.rend(); ++f) {
        TypeArgs bound;
        for (std::size_t i = 0; i < f->names.size(); ++i)
            bound[f->names[i]] = types_.substitute(f->args[i], out);
        out = std::move(bound);
    }
    return out;
}

WitnessResolver::BoundWitness WitnessResolver::witnessAt(
    const sema::TypeRef* type, const sema::MethodSymbol* iface,
    std::vector<const sema::TypeRef*> args) const {
    if (!iface || !iface->parent) return {};
    const std::vector<SlotChainLevel> levels = levelsAt(type);
    SlotSubst ifaceSubst;
    ifaceSubst.frames.push_back(
        {sema::genericParamNames(iface->parent), std::move(args)});
    const ChainMatch match = matchInChain(
        levels, iface, ifaceSubst, [this](sema::MethodSymbol* m) {
            return isLowered_(m) || symbol_queries::isAbstractMethod(m);
        });
    if (!match.method) return {};
    return {match.method, composedArgs(match.level->subst)};
}

WitnessResolver::TypeArgs WitnessResolver::typeArgsAt(
    const sema::TypeRef* type, const sema::TypeSymbol* declaring) const {
    for (const SlotChainLevel& lv : levelsAt(type))
        if (lv.type == declaring) return composedArgs(lv.subst);
    return {};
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
        // A parameter declared in this module may carry only its written type.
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
    // Two names without a declaration are the same type only under the same
    // name. The exact witness is looked for before the widening one, so that
    // `F(x: T?)` declared before `F(x: T)` does not take the slot of `F(x: T)`.
    auto sameTy = [](const sema::TypeRef* ct, const sema::TypeRef* it) {
        if (ct->kind == sema::TypeRef::Kind::Named &&
            it->kind == sema::TypeRef::Kind::Named && !ct->declaration &&
            !it->declaration && ct->headName() != it->headName())
            return false;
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
                    // Unlike `findInterfaceImpl`, this does not skip a
                    // superseded declaration. The widened override it would
                    // then pick needs a nullability-widening thunk, and that
                    // thunk is malformed for a generic interface at a
                    // non-null value type (`IG<long>` met by
                    // `M(x: long?)`).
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
        // A class parameter inside a function or inline-array type is also read
        // through the frames.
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
    // §12.2 forbids hiding, so a member of the same name and arity in a derived
    // class is an override or an error.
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
    // Each side is read through its own substitution. With `widen`, `x` is the
    // derived side and may be nullable where `y` is not.
    auto paramsMatch = [&](const sema::MethodSymbol* x,
                           const SlotSubst* xSubst,
                           const sema::MethodSymbol* y,
                           const SlotSubst* ySubst, bool widen) {
        for (std::size_t i = 0; i < x->params.size(); ++i) {
            const sema::TypeRef* xt = paramTy(x->params[i]);
            const sema::TypeRef* yt = paramTy(y->params[i]);
            if (!xt || !yt) return false;
            // §12.1: the modifiers must agree exactly.
            if (paramMod(x->params[i]) != paramMod(y->params[i]))
                return false;
            if (!witnessParamEqualUnder(xt, xSubst, 0, yt, ySubst, 0, widen))
                return false;
        }
        return true;
    };
    // One member of the chain (§12.1): its declarations, base first, and the
    // most derived of them, whose signature the next override has to match.
    struct ChainMember {
        const sema::MethodSymbol* rep = nullptr;
        long level = 0;
        std::vector<const sema::MethodSymbol*> decls;
    };
    // Collect the members from the farthest base down, so that each override
    // meets the members its ancestors have formed.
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
                members.push_back(ChainMember{c, i, {c}});
            } else {
                members[idx].rep = c;
                members[idx].level = i;
                members[idx].decls.push_back(c);
            }
        }
    }
    // The target of `d`: an exact match, else the nearest widened one.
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
        // An imported parameter carries only its resolved type, and one
        // declared here may carry only its written type. Resolve the written
        // one of such a mixed pair; two written types are compared as written
        // below.
        if (!ta && tb && pa->declType) ta = ctx_.resolvedType(*pa->declType);
        else if (ta && !tb && pb->declType)
            tb = ctx_.resolvedType(*pb->declType);
        if (ta && tb) {
            if (!signatureTypesEqual(ta, tb)) return false;
            continue;
        }
        // The same source text in two declarations gives two syntax trees, so
        // compare their structure.
        if (pa->declType && pb->declType) {
            if (astTypesEqual(pa->declType, pb->declType)) continue;
            // An own type parameter matches the other method's at any depth.
            auto sameOwnShape = [&](auto& self, const ast::Type* x,
                                    const ast::Type* y) -> bool {
                if (!x || !y) return false;
                if (isOwnTypeParamRef(a, x) && isOwnTypeParamRef(b, y))
                    return true;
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
            // An override may rename the method's type parameters, so the
            // names of two parameters in the same position need not agree.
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
            if (!exact) return false;
            if (a->arrayOwned != b->arrayOwned) return false;
            if (a->arraySizeValue >= 0 && b->arraySizeValue >= 0 &&
                a->arraySizeValue != b->arraySizeValue)
                return false;
            return signatureTypesEqual(a->arrayElement, b->arrayElement,
                                       true);
        case sema::TypeRef::Kind::Function:
            if (!exact) return false;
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
    return false;
}

}  // namespace bezel::codegen
