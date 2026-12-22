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

// Substitute the param-name → concrete-TypeRef `map` through `t`. A bare
// generic-parameter reference (Named, declaration == nullptr, single-part name)
// is replaced by its bound argument; a constructed type recurses through its
// arguments, allocating a fresh TypeRef into the arena only when substitution
// actually changes something (so the common identity case allocates nothing).
const sema::TypeRef* TypeInstantiator::substitute(
    const sema::TypeRef* t,
    const std::unordered_map<std::string_view, const sema::TypeRef*>& map) {
    if (!t || map.empty()) return t;
    if (t->kind == sema::TypeRef::Kind::Named) {
        if (!t->declaration) {
            // A bare parameter placeholder — resolve by head name.
            std::string_view head = t->headName();
            if (!head.empty()) {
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
            // #2057 (§14 substitution, v0.201): a null-decl builtin generic
            // (`Array<T>`, `Dictionary<K,V>`, `Task<T>`, … — declaration
            // intentionally null per §2.5/§29.3) WITH generic args still recurses
            // into its args on the failed-head-name path. A bare parameter
            // placeholder (null decl + empty genericArgs, e.g. the W in
            // `Array<W>`) has no arg key to substitute and falls through
            // unchanged; mirroring appendDescKey (#2013) and descTypeArgConcrete
            // (#2022) which already split null-decl-no-args from null-decl-with-
            // args. Without the recursion, `instanceDescriptorFor`'s super-chain
            // walk records the unsubstituted base arg (e.g. `Array<W>` under
            // `{W: int}`), the inner W stays unbound, and the base falls back
            // to the shared descriptor — a sound false-negative on `is
            // Base<Array<int>>` against a `class C<W>: Base<Array<W>>` object
            // monomorphized at W=int.
            if (t->genericArgs.empty()) return t;
        }
        // A constructed type (or a null-decl builtin with generic args, #2057):
        // substitute inside its arguments.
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
    return t;
}

// #1939 leg 3 (§12.7/§12.9/§31.2.1): the CONCRETE constructed generic ancestor
// instantiations of `ts`. A NON-generic type with a concrete generic base
// (`class SubExc : MyExc<string>`, `class C2 : IM<int>`, `record R : IM<int>`)
// keeps the SHARED descriptor chain, which lists only the SHARED (erased) base
// descriptors — while a precise target (`is MyExc<string>`, a catch arm, `is
// IM<int>`) resolves the PER-instantiation global (#1843). The chain walk then
// silently never matches: a FALSE NEGATIVE (§12.7 — the value IS an instance).
// This walk yields each (base symbol, transitively-substituted concrete args)
// pair so the chain builders can append the per-instantiation descriptors.
// Edge-recorded (a diamond reaching one interface at TWO instantiations —
// `D : K<string>, IM<int>` with `K<T> : IM<T>` — records both), deduped by the
// structural descIdentityKey, cycle-capped (error-recovery base cycles survive
// into codegen — the #1624 lesson). Mints nothing, so it is usable for sizing
// a descriptor global before Pass C fills it.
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
    // fix #10501: a specialized instantiation of a generic `ts` reads its own
    // bases under its own arguments (`G2<X>: IGet<X>, IGet<int>` at
    // `X = string` reaches `IGet<string>` AND `IGet<int>`).
    frontier.push_back(Pending{
        ts, initialSubst
                ? *initialSubst
                : std::unordered_map<std::string_view,
                                     const sema::TypeRef*>{}});
    std::unordered_set<const sema::TypeSymbol*> seenPlain{ts};
    std::unordered_set<std::string> seenInst;  // structural (sym, args) key
    const std::size_t kMaxWalk = 4096;         // defensive bound (#1624 class)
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
                // fix #10561 (§11.1 / §11.2, v0.361): the ITAB path dedups
                // with the ITAB KEY — the strict key collapses every
                // function-typed argument onto one, so `IA<(string) -> int>`
                // and `IA<(int) -> int>` would be ONE instantiation there.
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

// fix-forward #10112 (§14.2 *Type-parameter bounds* / §11.2, v0.361):
// the chosen bound at the member's DECLARING interface.
//
// §14.2 puts a bound's members on the parameter's surface, and an interface's
// members include the ones it inherits (§11.2: "`Add`, `Clear`, `Remove`, and
// the rest of the mutating surface in the example above are inherited from
// `ICollection<T>`"), so a bound `IX<string>` with
// `interface IX<T>: IGet<T>` supplies `IGet<T>.Get` at `T := string`. Every
// consumer of the bound — the itab selection, the slot signature, the result —
// reads it at the interface that DECLARES the member, so the bound is carried
// down the base clauses: each level's written base reference (`IGet<T>` in
// `IX`'s clause) is substituted with that level's arguments, positionally.
// Without this the bound named a declaration other than the member's, every
// consumer skipped it, and the dispatch fell back to the class's FIRST
// instantiation of `IGet` — `IGet<int>`'s witness run with a `string`
// argument (MEASURED: a garbage `int`, a SEGV in the reversed bound order, and
// an `i32` result typed as a `string` that failed IR verification).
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
    // `iface` at DIFFERENT instantiations name no single one, so nothing is
    // selected and the call lowers as before.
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
