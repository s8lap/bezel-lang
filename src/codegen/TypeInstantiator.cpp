#include "codegen/TypeInstantiator.hpp"

#include <cstddef>
#include <string>
#include <unordered_set>

#include "codegen/TypeIdentity.hpp"
#include "sema/GenericParams.hpp"
#include "sema/TypeResolution.hpp"

namespace bezel::codegen {

const sema::TypeRef* TypeInstantiator::adopt(
        std::unique_ptr<sema::TypeRef> type) {
    arena_.push_back(std::move(type));
    return arena_.back().get();
}

const sema::TypeRef* TypeInstantiator::substitute(
    const sema::TypeRef* t,
    const std::unordered_map<std::string_view, const sema::TypeRef*>& map) {
    if (!t || map.empty()) return t;
    if (t->kind == sema::TypeRef::Kind::Named) {
        if (!t->declaration) {
            // A bare parameter placeholder — resolve by head name, unless the
            // resolver recorded that this spelling names a type: a built-in
            // `Guid` declared outside `class Box<Guid>` is not Box's parameter
            // (§14.1, fix #8174).
            std::string_view head = t->headName();
            if (!head.empty() && !t->isResolvedNonTypeParam()) {
                auto it = map.find(head);
                if (it != map.end() && it->second) {
                    // Preserve `T?` nullability of the placeholder occurrence.
                    if (t->nullable && !it->second->nullable) {
                        auto copy = std::make_unique<sema::TypeRef>(*it->second);
                        copy->nullable = true;
                        return adopt(std::move(copy));
                    }
                    return it->second;
                }
            }
            // Not mapped. A builtin generic (`Array<T>`) has no declaration
            // either, but it has arguments to substitute in.
            if (t->genericArgs.empty()) return t;
        }
        // A constructed type: substitute inside its arguments.
        bool changed = false;
        std::vector<sema::TypeRef*> newArgs;
        newArgs.reserve(t->genericArgs.size());
        for (const sema::TypeRef* a : t->genericArgs) {
            const sema::TypeRef* sub = substitute(a, map);
            if (sub != a) changed = true;
            newArgs.push_back(const_cast<sema::TypeRef*>(sub));
        }
        if (!changed) return t;
        auto copy = std::make_unique<sema::TypeRef>(*t);
        copy->genericArgs = std::move(newArgs);
        return adopt(std::move(copy));
    }
    if (t->kind == sema::TypeRef::Kind::InlineArray && t->arrayElement) {
        const sema::TypeRef* sub = substitute(t->arrayElement, map);
        if (sub == t->arrayElement) return t;
        auto copy = std::make_unique<sema::TypeRef>(*t);
        copy->arrayElement = const_cast<sema::TypeRef*>(sub);
        return adopt(std::move(copy));
    }
    if (t->kind == sema::TypeRef::Kind::Function) {
        // §27.1: a function type names type parameters in its return slot and
        // in its parameter slots, so the substitution reaches them too: a
        // member declared `Fn: () -> R` in `RF<R>` is the GENERIC declaration,
        // and at a receiver that binds `R` the call's type is the
        // instantiation (`() -> string`), not the generic one.
        bool changed = false;
        sema::TypeRef* newReturn = t->funcReturn;
        if (t->funcReturn) {
            const sema::TypeRef* sub = substitute(t->funcReturn, map);
            newReturn = const_cast<sema::TypeRef*>(sub);
            if (sub != t->funcReturn) changed = true;
        }
        std::vector<sema::TypeRef::FuncParam> newParams;
        newParams.reserve(t->funcParams.size());
        for (const auto& p : t->funcParams) {
            sema::TypeRef::FuncParam np = p;
            if (p.type) {
                const sema::TypeRef* sub = substitute(p.type, map);
                np.type = const_cast<sema::TypeRef*>(sub);
                if (sub != p.type) changed = true;
            }
            newParams.push_back(std::move(np));
        }
        if (!changed) return t;
        auto copy = std::make_unique<sema::TypeRef>(*t);
        copy->funcReturn = newReturn;
        copy->funcParams = std::move(newParams);
        return adopt(std::move(copy));
    }
    return t;
}

bool TypeInstantiator::ownSubstitutionMisbinds(
        const sema::TypeRef* mentioned, const sema::TypeRef* inst,
        const std::unordered_map<std::string_view, const sema::TypeRef*>& body,
        const std::unordered_set<std::string_view>* unbound) {
    if (!mentioned || !inst || !inst->declaration) return false;
    const std::vector<std::string_view> names =
        sema::genericParamNames(inst->declaration);
    if (names.empty() || names.size() != inst->genericArgs.size())
        return false;
    auto ownOf = [&](std::string_view name) -> const sema::TypeRef* {
        for (std::size_t i = 0; i < names.size(); ++i)
            if (names[i] == name) return inst->genericArgs[i];
        return nullptr;
    };
    // `substitute` returns its argument when it names no mapped parameter.
    auto mentions = [&](std::string_view name, const sema::TypeRef* as) {
        const std::unordered_map<std::string_view, const sema::TypeRef*> one{
            {name, as}};
        return substitute(mentioned, one) != mentioned;
    };
    for (const auto& [name, type] : body) {
        if (!type || !mentions(name, type)) continue;
        const sema::TypeRef* own = ownOf(name);
        if (!own || type_identity::typeIdentitySpelling(own) !=
                        type_identity::typeIdentitySpelling(type))
            return true;
    }
    if (!unbound) return false;
    for (std::string_view name : *unbound) {
        if (body.count(name) || !mentions(name, inst)) continue;
        const sema::TypeRef* own = ownOf(name);
        const bool itself =
            own && own->kind == sema::TypeRef::Kind::Named &&
            !own->declaration && own->genericArgs.empty() && !own->nullable &&
            own->headName() == name;
        if (!itself) return true;
    }
    return false;
}

// Mints no descriptor, so it can size a descriptor global before that is
// filled. The walk is bounded because a cyclic base clause survives error
// recovery.
std::vector<std::pair<const sema::TypeSymbol*,
                      std::vector<const sema::TypeRef*>>>
TypeInstantiator::concreteGenericBases(
        const sema::TypeSymbol* ts,
        const std::unordered_map<std::string_view, const sema::TypeRef*>*
            initialSubst,
        bool itabRelaxed) {
    std::vector<std::pair<const sema::TypeSymbol*,
                          std::vector<const sema::TypeRef*>>> out;
    if (!ts) return out;
    struct Pending {
        const sema::TypeSymbol* sym;
        std::unordered_map<std::string_view, const sema::TypeRef*> subst;
    };
    std::vector<Pending> frontier;
    frontier.push_back(Pending{
        ts, initialSubst
                ? *initialSubst
                : std::unordered_map<std::string_view,
                                     const sema::TypeRef*>{}});
    std::unordered_set<const sema::TypeSymbol*> seenPlain{ts};
    std::unordered_set<std::string> seenInst;  // (symbol, arguments) keys
    const std::size_t kMaxWalk = 4096;         // a cyclic base clause ends here
    for (std::size_t i = 0; i < frontier.size() && i < kMaxWalk; ++i) {
        const sema::TypeSymbol* sym = frontier[i].sym;
        auto subst = frontier[i].subst;  // copy — frontier reallocates below
        for (std::size_t bi = 0; bi < sym->baseTypes.size(); ++bi) {
            const sema::TypeSymbol* b = sym->baseTypes[bi];
            if (!b) continue;
            const sema::TypeRef* bref =
                bi < sym->baseTypeRefs.size() ? sym->baseTypeRefs[bi] : nullptr;
            std::unordered_map<std::string_view, const sema::TypeRef*> bm;
            if (bref && b->genericParams.size() == bref->genericArgs.size())
                for (std::size_t gi = 0; gi < b->genericParams.size(); ++gi)
                    bm[b->genericParams[gi]->name] =
                        substitute(bref->genericArgs[gi], subst);
            bool fullConcrete = !b->genericParams.empty() &&
                                bm.size() == b->genericParams.size();
            std::vector<const sema::TypeRef*> args;
            if (fullConcrete) {
                args.reserve(b->genericParams.size());
                for (const sema::Symbol* gp : b->genericParams) {
                    auto ai = bm.find(gp->name);
                    const sema::TypeRef* a =
                        ai != bm.end() ? ai->second : nullptr;
                    args.push_back(a);
                    if (!a) fullConcrete = false;
                }
                if (fullConcrete &&
                    !(itabRelaxed ? type_identity::ifaceInstArgsConcrete(args)
                                  : type_identity::descArgsConcrete(args)))
                    fullConcrete = false;
            }
            if (fullConcrete) {
                // The descriptor key gives all function-typed arguments one
                // key.
                std::string key =
                    itabRelaxed ? type_identity::ifaceInstItabKeyName(b, args)
                                : type_identity::descIdentityKey(b, args);
                if (seenInst.insert(std::move(key)).second) {
                    out.emplace_back(b, args);
                    frontier.push_back(Pending{b, std::move(bm)});
                }
            } else if (seenPlain.insert(b).second) {
                frontier.push_back(Pending{b, std::move(bm)});
            }
        }
    }
    return out;
}

void TypeInstantiator::interfaceInstantiations(
    const sema::TypeSymbol* t,
    const std::unordered_map<std::string_view, const sema::TypeRef*>& m,
    const sema::TypeSymbol* iface,
    std::vector<std::vector<const sema::TypeRef*>>& out, bool& unknown,
    int depth) {
    if (!t || depth > 64) return;
    for (std::size_t bi = 0; bi < t->baseTypes.size(); ++bi) {
        const sema::TypeSymbol* b = t->baseTypes[bi];
        if (!b) continue;
        const sema::TypeRef* ref =
            bi < t->baseTypeRefs.size() ? t->baseTypeRefs[bi] : nullptr;
        const std::vector<std::string_view> names = sema::genericParamNames(b);
        std::vector<const sema::TypeRef*> a;
        std::unordered_map<std::string_view, const sema::TypeRef*> bm;
        if (!names.empty()) {
            if (!ref || ref->genericArgs.size() != names.size()) {
                unknown = true;
                continue;
            }
            for (std::size_t i = 0; i < names.size(); ++i) {
                const sema::TypeRef* x = substitute(ref->genericArgs[i], m);
                a.push_back(x);
                bm[names[i]] = x;
            }
        }
        if (b == iface) {
            out.push_back(std::move(a));
            continue;
        }
        interfaceInstantiations(b, bm, iface, out, unknown, depth + 1);
    }
}

const sema::TypeRef* TypeInstantiator::boundAtDeclaringInterface(
        const sema::TypeRef* bound, const sema::TypeSymbol* iface) {
    if (!bound || !iface || !bound->declaration) return nullptr;
    if (bound->declaration == iface) return bound;
    std::vector<const sema::TypeRef*> found;
    std::vector<std::pair<const sema::TypeRef*, int>> work{{bound, 0}};
    while (!work.empty()) {
        auto [ref, depth] = work.back();
        work.pop_back();
        const sema::TypeSymbol* t = ref->declaration;
        if (!t || depth > 64) return nullptr;
        const std::vector<std::string_view> names = sema::genericParamNames(t);
        if (names.size() != ref->genericArgs.size()) return nullptr;
        std::unordered_map<std::string_view, const sema::TypeRef*> m;
        for (std::size_t k = 0; k < names.size(); ++k)
            m[names[k]] = ref->genericArgs[k];
        for (std::size_t bi = 0; bi < t->baseTypes.size(); ++bi) {
            const sema::TypeSymbol* b = t->baseTypes[bi];
            if (!b) continue;
            const sema::TypeRef* bref =
                bi < t->baseTypeRefs.size() ? t->baseTypeRefs[bi] : nullptr;
            if (!bref || bref->declaration != b) {
                // A generic base reached without its written arguments cannot
                // be instantiated; a non-generic one needs none.
                if (!sema::genericParamNames(b).empty()) return nullptr;
                continue;
            }
            const sema::TypeRef* sub = substitute(bref, m);
            if (b == iface)
                found.push_back(sub);
            else
                work.push_back({sub, depth + 1});
        }
    }
    if (found.empty()) return nullptr;
    // §11.2: a member reached through two inheritance paths is one member
    // when "both paths substitute to the same" declaration; paths that reach
    // `iface` at different instantiations name no single one.
    for (const sema::TypeRef* f : found)
        if (!sema::typeRefEqual(f, found.front())) return nullptr;
    return found.front();
}

const sema::TypeRef* TypeInstantiator::boundForDispatch(
        const sema::TypeRef* bound, const sema::MethodSymbol* ms) {
    if (!ms || !ms->parent) return nullptr;
    bound = boundAtDeclaringInterface(bound, ms->parent);
    if (!bound || bound->genericArgs.empty()) return nullptr;
    const std::vector<const sema::TypeRef*> bargs(bound->genericArgs.begin(),
                                                  bound->genericArgs.end());
    return type_identity::descArgsConcrete(bargs) ? bound : nullptr;
}

}  // namespace bezel::codegen
