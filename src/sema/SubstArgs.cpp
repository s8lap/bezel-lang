// Single authority for eager generic substitution over a TypeRef. See
// SubstArgs.hpp for the walker contract; per §14.1, §27.8, v0.298.
//
// Closes #4212 (Family I1 anchor). Replaces:
//   - Resolver::applyGenericSubst              (src/sema/TypeResolution_Checks.cpp, pre-fix #4188)
//   - Resolver::substituteAliasGenericArgs     (src/sema/TypeResolution_Names.cpp)
//   - ExprTC::substituteGenericFieldType       (src/sema/ExprTypecheck.cpp)

#include "sema/SubstArgs.hpp"
#include "sema/TypeResolution.hpp"

#include "ast/Node.hpp"
#include "support/Diagnostic.hpp"

#include <string_view>

namespace bezel::sema {

namespace {

// §15.1 (#953): "an inline array may not be the element of another inline
// array (`[N][M]T`)". Shared text for the direct-syntax check in
// resolveType's InlineArray case and the alias-substitution re-validation
// here — one spelling, not a drifting second copy (LANE_RULES §6).
void reportNestedInlineArrayError(SemaContext& ctx, SourceLocation loc) {
    ctx.diagnostics().report(
        Severity::Error, loc,
        "an inline array may not be the element of another "
        "inline array (`[N][M]T`) — multi-dimensional inline "
        "arrays are not admitted (§15.1)");
}

// Resolve the single-part syntactic name for a bare-parameter TypeRef.
// Locally-resolved refs carry `astNode` (with `name->parts[0]`); cross-module
// refs (ModuleLoader built the TypeRef, no AST exists) carry `importedName`.
// The qualified-name exclusion is preserved on both legs: only a single-part
// head can name a type parameter.
std::string_view paramHead(const TypeRef* sub) {
    if (!sub) return {};
    // fix #4698 (§2.2, v0.313): an alias-qualified built-in (`D.Stopwatch`,
    // alias segment dropped) is never a type-parameter reference, even when a
    // type parameter shares its bare name.
    if (sub->astNode && sub->astNode->aliasQualifiedBuiltin) return {};
    if (sub->astNode && sub->astNode->name && sub->astNode->name->parts.size() == 1) {
        return sub->astNode->name->parts.front();
    }
    if (!sub->astNode && !sub->importedName.empty() &&
        sub->importedName.find('.') == std::string_view::npos) {
        return sub->importedName;
    }
    return {};
}

// Apply `args.subst[head] -> concrete` at a bare-parameter leaf, preserving
// the nullable modifier (T? → int? when T→int). Returns `nullptr` when the
// leaf is not a bare-parameter lookup so the caller can continue with the
// recursive kinds.
TypeRef* applyBareParamSubst(const TypeRef* sub,
                              const std::unordered_map<std::string_view, TypeRef*>& subst,
                              SemaContext& ctx,
                              SourceLocation useLoc,
                              bool aliasChainParams) {
    if (!sub || sub->kind != TypeRef::Kind::Named || sub->declaration) return nullptr;
    std::string_view head = paramHead(sub);
    auto it = subst.end();
    // fix #8213 (§27.8, v0.355): the resolver's record is the authority for
    // "does this spelling name a TYPE PARAMETER?" — the name-keyed lookup
    // below is only a FALLBACK for a spelling the resolver never resolved.
    //
    // §27.8: "A type alias is a pure synonym — it does not create a new
    // type." An alias's body is resolved in its DECLARATION scope (the module
    // scope plus the alias's own generic parameters), so the names it may
    // name are the ones visible AT THAT DECLARATION — and it denotes the one
    // type that declaration denotes, at EVERY reference site. A body that
    // spells a reserved built-in (`type GMap := Dictionary<Guid, int>`) names
    // `System.Guid`, NOT a type parameter of an enclosing generic that
    // happens to be spelled `Guid`: the resolver resolved that spelling to
    // the built-in and recorded `NotParam`, so the enclosing method's
    // substitution must NOT rewrite it (issue #8213 — without this the call
    // `F<int>(d)` accepted a `Dictionary<int, int>` where the alias's
    // `Dictionary<Guid, int>` was required, and rejected a real
    // `Dictionary<Guid, int>`).
    //
    // A spelling the resolver never resolved (module metadata, a later
    // pass's synthesised ref) has NO record (`Unknown`) and keeps the
    // name-keyed fallback — the fail-open direction for a ref the resolver
    // cannot vouch for.
    if (!sub->isResolvedNonTypeParam())
        it = head.empty() ? subst.end() : subst.find(head);
    // #6321 (§27.8, v0.338): an alias-of-alias body's parameter node carries
    // the inner alias's use site as `astNode`; its parameter name is its
    // `aliasResolvedHead` (see SubstArgs::aliasChainParams). A built-in head
    // (`type E := Exception`) is not a parameter of this alias.
    if (it == subst.end() && aliasChainParams && sub->astNode &&
        sub->genericArgs.empty() && !sub->aliasResolvedHead.empty() &&
        sub->aliasResolvedHead != head &&
        !isBuiltinTypeName(sub->aliasResolvedHead) &&
        !sub->isResolvedNonTypeParam())
        it = subst.find(sub->aliasResolvedHead);
    if (it == subst.end()) return nullptr;
    TypeRef* substituted = it->second;
    if (sub->nullable && substituted && !substituted->nullable) {
        TypeRef* nn = ctx.makeTypeRef(*substituted);
        nn->nullable = true;
        // §15.1 (fix #5641): a type `T?` at a type parameter substituted by an
        // inline array is a compile error at the instantiation site (§3.6 rule 2).
        // Report at useLoc if set (the use/instantiation site), otherwise at
        // the type-parameter reference's AST span.
        if (nn->kind == TypeRef::Kind::InlineArray) {
            SourceLocation loc = useLoc;
            if (loc.line == 0 && sub->astNode) loc = sub->astNode->span.begin;
            ctx.diagnostics().report(
                Severity::Error, loc,
                "type `[N]` may not be nullable (`T?`) when `T` is substituted "
                "by an inline array — §15.1 admits no nullable inline-array form, "
                "and §3.6 rule 2 rejects `T?` at `T` substituted by an inline array "
                "(spec §15.1 / §3.6 rule 2, v0.327; diagnostic: `nullable inline-array`)");
        }
        return nn;
    }
    return substituted;
}

}  // namespace

TypeRef* substituteGenericArgs(TypeRef* tr, const SubstArgs& args) {
    if (!tr) return tr;
    if (args.subst.empty() && !args.validateNestedInlineArrays) return tr;

    switch (tr->kind) {
        case TypeRef::Kind::Named: {
            // Bare-parameter leaf: substitute directly. If the lookup misses
            // (param name not in subst), fall through to the recursive walk —
            // the parameter may be a non-Named shape (rare) or a NAME not in
            // this particular subst (e.g. a different generic's parameter).
            if (TypeRef* substituted = applyBareParamSubst(tr, args.subst, args.ctx, args.useLoc,
                                                           args.aliasChainParams)) {
                return substituted;
            }
            // Not a bare-parameter reference — recurse into genericArgs so
            // any bare parameter BURIED inside (Dictionary<K, Array<V>>'s K
            // and V) is substituted. Returns `tr` unchanged if nothing beneath
            // needed substitution (no allocation).
            if (tr->genericArgs.empty()) return tr;
            std::vector<TypeRef*> newArgs;
            newArgs.reserve(tr->genericArgs.size());
            bool changed = false;
            for (TypeRef* arg : tr->genericArgs) {
                TypeRef* na = substituteGenericArgs(arg, args);
                newArgs.push_back(na);
                if (na != arg) changed = true;
            }
            if (!changed) return tr;
            TypeRef* out = args.ctx.makeTypeRef(*tr);
            out->genericArgs = std::move(newArgs);
            return out;
        }
        case TypeRef::Kind::InlineArray: {
            if (!tr->arrayElement) return tr;
            TypeRef* ne = substituteGenericArgs(tr->arrayElement, args);
            if (ne == tr->arrayElement) return tr;
            // §15.1 (send-back for fix #4280): resolveType's direct-syntax
            // check only sees the alias's own literal body at the ALIAS's
            // declaration site (`type Nested<T> := [1]T`, where T is still
            // unbound) — it cannot see that substitution at THIS reference
            // site just replaced T with an inline array itself
            // (`Nested<[1]string>`), which builds a genuine `[N][1]string`
            // with no re-validation anywhere else. Re-run the identical
            // check at the point substitution actually creates the nested
            // shape, so the rejection fires "wherever a nested inline array
            // is formed" rather than only through direct syntax.
            if (args.validateNestedInlineArrays &&
                ne->kind == TypeRef::Kind::InlineArray) {
                reportNestedInlineArrayError(args.ctx, args.useLoc);
            }
            TypeRef* out = args.ctx.makeTypeRef(*tr);
            out->arrayElement = ne;
            return out;
        }
        case TypeRef::Kind::Function: {
            bool changed = false;
            std::vector<TypeRef::FuncParam> newParams = tr->funcParams;
            for (auto& p : newParams) {
                TypeRef* np = substituteGenericArgs(p.type, args);
                if (np != p.type) { p.type = np; changed = true; }
            }
            TypeRef* newRet = substituteGenericArgs(tr->funcReturn, args);
            if (newRet != tr->funcReturn) changed = true;
            if (!changed) return tr;
            TypeRef* out = args.ctx.makeTypeRef(*tr);
            out->funcParams = std::move(newParams);
            out->funcReturn = newRet;
            return out;
        }
        default:
            // Primitive / Unit / Error — no nested positions to walk.
            return tr;
    }
}

const TypeRef* typeAtInstantiation(const TypeRef* declared,
                                   const TypeSymbol* decl, const TypeRef* inst,
                                   SemaContext& ctx) {
    return inst ? typeAtInstantiation(declared, decl, inst->genericArgs, ctx)
                : declared;
}

const TypeRef* typeAtInstantiation(const TypeRef* declared,
                                   const TypeSymbol* decl,
                                   const std::vector<TypeRef*>& typeArgs,
                                   SemaContext& ctx) {
    // An uninstantiated template or an arity mismatch keeps the declaration's
    // own reading. The parameter NAMES live on the TypeSymbol for a local and
    // an imported declaration alike (#3144, #3145).
    if (!declared || !decl || decl->genericParams.empty() ||
        typeArgs.size() != decl->genericParams.size())
        return declared;

    std::unordered_map<std::string_view, TypeRef*> subst;
    subst.reserve(decl->genericParams.size());
    for (std::size_t i = 0; i < decl->genericParams.size(); ++i)
        if (decl->genericParams[i])
            subst.emplace(decl->genericParams[i]->name, typeArgs[i]);

    // TOP-LEVEL arm, kept apart from the walker ON PURPOSE (fix #4568). It
    // reads `headName()`, which is ALIAS-TRANSPARENT (#1462:
    // `aliasResolvedHead` carries the underlying head after
    // `type Id<T> := T;` restores `astNode` to the use site), whereas
    // `paramHead` deliberately reads only the use-site single-part head. The
    // difference is load-bearing and measured: a payload declared
    // `owned v: Id<T>` resolves to the bare parameter with `astNode` pointing
    // at `Id`, so the walker's leaf test misses it and `Flat<int>` would
    // regress from value-like to owning.
    if (declared->kind == TypeRef::Kind::Named && !declared->declaration) {
        auto it = subst.find(declared->headName());
        if (it != subst.end()) {
            TypeRef* substituted = it->second;
            if (declared->nullable && substituted && !substituted->nullable) {
                TypeRef* nn = ctx.makeTypeRef(*substituted);
                nn->nullable = true;
                return nn;
            }
            return substituted;
        }
    }

    // Everything BELOW the top level (`Inner<T>`, `[2]T`, a function type's
    // slots), where an alias of the parameter (`Box<Id<T>>`) is a synonym for
    // it too (§27.8). Returns `declared` itself, with no allocation, when
    // nothing beneath needed substituting.
    SubstArgs args{ctx, subst};
    args.aliasChainParams = true;
    return substituteGenericArgs(const_cast<TypeRef*>(declared), args);
}

}  // namespace bezel::sema