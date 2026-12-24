#pragma once

// stdlib §4.19 / spec §3.6 rule 2 (issue #9238): `FrozenArray<T>`'s
// element-type restriction.
//
// stdlib §4.19 (v0.361) declares `public class FrozenArray<T>: IEnumerable<T>`
// and states:
//
//   "`T` is restricted by the compiler to **sendable value types and
//   `string`** (a compiler-intrinsic restriction in the `Atomic<T>` style,
//   checked at instantiation per language spec §3.6): *'FrozenArray<T>
//   requires a sendable value type or string; T is not eligible. For class
//   elements, frozen ownership trees are a designed future extension.'*"
//
// stdlib §4.19 (v0.377) adds: "In the message, `T` stands for the type
// argument at the instantiation: `FrozenArray<Dog>` is reported as
// 'FrozenArray<Dog> requires … ; Dog is not eligible'" (fix #10922) — so the
// `T` of the quoted message is the ARGUMENT, not the type parameter.
//
// The restriction is a PER-INSTANTIATION check (spec §3.6 rule 2): it is read
// at every site that names `FrozenArray<T>` — a typed local, a field, a
// parameter, a return type, an alias, a type argument, and the
// `FrozenArray<T>.From(…)` factory call — and the instantiation whose
// element type is neither a sendable value type nor `string` is REJECTED at
// that site.
//
// The predicate and the diagnostic live HERE so that the three spellings —
// the TYPE position (`Resolver::resolveNamed`), the factory-call position
// (`Resolver::resolveTypesInExpr`'s `IdentifierExpr` arm) and the bare,
// type-inferred factory-call position (ExprTypecheck) — cannot give
// different answers for the same element type: the #1463 name-list-skew
// lesson.
//
// A USER-declared `class FrozenArray<T>` is NOT the built-in and is not
// restricted here (a user declaration wins the bare name — §2.2): each
// caller decides that for itself, because only the caller knows the scope
// (the resolver) or the resolved symbol (the expression checker).

#include <functional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "ast/Node.hpp"
#include "sema/SemaContext.hpp"
#include "sema/Sendability.hpp"
#include "sema/SubstArgs.hpp"
#include "sema/TypeRef.hpp"
#include "sema/TypeSpelling.hpp"  // spellTypeRefQualified — #10922

namespace bezel::sema {

// stdlib §4.19's diagnostic, with the type ARGUMENT spelled where the
// stdlib's own `T` stands.
//
// fix #10922 (stdlib §4.19, v0.377): "In the message, `T` stands for the
// type argument at the instantiation: `FrozenArray<Dog>` is reported as
// 'FrozenArray<Dog> requires … ; Dog is not eligible'." The stdlib quotes the
// message with the type PARAMETER's name; the ruling reads that `T` as the
// ARGUMENT, so both occurrences are spelled with the offending type.
//
// The element type is spelled by the ONE speller (`spellTypeRefQualified`),
// so the head and the offending argument cannot disagree — the #1463
// name-list-skew lesson.
inline void reportFrozenArrayElementRejected(SemaContext& ctx,
                                             SourceLocation loc,
                                             const TypeRef* element) {
    const std::string arg = spellTypeRefQualified(element);
    ctx.diagnostics().report(
        Severity::Error, loc,
        "FrozenArray<" + arg +
            "> requires a sendable value type or string; " + arg +
            " is not eligible. For class elements, frozen ownership trees are "
            "a designed future extension. (stdlib \xC2\xA7""4.19, #9238)");
}

// The verdict on an element type, read at an instantiation site.
enum class FrozenArrayElement {
    Eligible,   // a sendable value type, or `string` (§4.19)
    Ineligible, // neither — the instantiation is rejected
    Undecided,  // an unresolved generic parameter: the verdict belongs to
                 // the instantiation that binds it (§3.6 rule 2)
};

inline FrozenArrayElement frozenArrayElementVerdict(const TypeRef* el,
                                                    SemaContext& ctx) {
    if (!el) return FrozenArrayElement::Undecided;
    switch (el->kind) {
    case TypeRef::Kind::Error:
        // Resolution already failed: suppress the cascade.
        return FrozenArrayElement::Undecided;
    case TypeRef::Kind::Primitive:
        // §30.14: every primitive but `Object` is a sendable value type, and
        // `string` is one too. `Object` is the root CLASS (§3.4, #5250).
        if (el->primitive == PrimitiveType::Object)
            return FrozenArrayElement::Ineligible;
        return FrozenArrayElement::Eligible;
    case TypeRef::Kind::Unit:
        // The unit type is a sendable value type (§30.14: no state).
        return FrozenArrayElement::Eligible;
    case TypeRef::Kind::Function:
        // §30.14: a function-typed value is NEVER sendable ("their captures
        // are borrows of the origin domain's scopes").
        return FrozenArrayElement::Ineligible;
    case TypeRef::Kind::InlineArray:
        // A value type; §30.14 makes it sendable iff its element is, so an
        // element still open (`[2]T`) leaves it open.
        if (isSendableType(el, ctx)) return FrozenArrayElement::Eligible;
        return !el->arrayOwned &&
                       frozenArrayElementVerdict(el->arrayElement, ctx) ==
                           FrozenArrayElement::Undecided
                   ? FrozenArrayElement::Undecided
                   : FrozenArrayElement::Ineligible;
    case TypeRef::Kind::Named: {
        // A VALUE type is a record, an enum, a choice (§35), a primitive, an
        // inline array or the unit type (spec §14.2's `value` row), plus the
        // stdlib's own value builtins (DateTime, TimeSpan, Guid, Range<T>,
        // IntPtr, …) — which are RECORDS (spec §14.2's #8591 note). A class
        // or an interface is NOT a value type, and stdlib §4.19 excludes both
        // ("For class elements, frozen ownership trees are a designed future
        // extension").
        if (isStdlibValueType(el)) {
            // §30.14's value-type rule answers for the library's own records
            // (#10002). `DictionaryEntry<K, V>` is as open as its arguments.
            if (isSendableType(el, ctx)) return FrozenArrayElement::Eligible;
            for (const TypeRef* arg : el->genericArgs)
                if (frozenArrayElementVerdict(arg, ctx) ==
                    FrozenArrayElement::Undecided)
                    return FrozenArrayElement::Undecided;
            return FrozenArrayElement::Ineligible;
        }
        const TypeSymbol* decl = el->declaration;
        if (decl) {
            switch (decl->kind) {
            case ast::TypeDeclKind::Record:
            case ast::TypeDeclKind::Enum:
            case ast::TypeDeclKind::Choice:
                // A value type; §30.14 makes it sendable iff it is not
                // borrow-bearing (§9.7), not move-only (§15.3) and every
                // component is sendable, read at this instantiation (#9982).
                if (isSendableType(el, ctx))
                    return FrozenArrayElement::Eligible;
                // An argument whose own answer is still open (a type
                // parameter) leaves this one open too: `FrozenArray<Box<T>>`
                // is decided where `T` is bound.
                for (const TypeRef* arg : el->genericArgs)
                    if (frozenArrayElementVerdict(arg, ctx) ==
                        FrozenArrayElement::Undecided)
                        return FrozenArrayElement::Undecided;
                return FrozenArrayElement::Ineligible;
            case ast::TypeDeclKind::Class:
            case ast::TypeDeclKind::Interface:
                // A class or an interface is not a value type, and §4.19
                // excludes both — that does not depend on any type
                // argument, so a generic class is rejected too.
                return FrozenArrayElement::Ineligible;
            }
            return FrozenArrayElement::Ineligible;
        }
        // No TypeSymbol: a built-in type (the stdlib value builtins keep
        // `declaration == null` on purpose — #1463) or a generic-parameter
        // reference.
        if (el->isResolvedTypeParam())
            return FrozenArrayElement::Undecided;
        if (el->headName() == "Type")
            // §28.9: the runtime `Type` token is a runtime-managed reference
            // type, like `string` and a function value.
            return FrozenArrayElement::Ineligible;
        // Any other built-in that carries no TypeSymbol is a CLASS
        // (`Array<T>`, `Stopwatch`, `Mutex`, …) — §4.19 excludes class
        // elements.
        return FrozenArrayElement::Ineligible;
    }
    }
    return FrozenArrayElement::Undecided;
}

// fix #10892 / #10893 / #10894 (stdlib §4.19 / spec §3.6 rule 2, v0.376):
// does `element` name the type parameter `name`?
//
// §3.6 rule 2's chain asks WHICH parameter the substituted element still
// names — the parameter whose owner the chain's next link is. The answer is
// read by substituting `name` with a concrete type and asking whether the
// substitution took: `substituteGenericArgs` returns its argument UNCHANGED
// (pointer equality) when no substitution applies, which is its documented
// "nothing changed" signal. The ONE walker (sema/SubstArgs.hpp) answers for
// every shape, so no second walker is introduced here.
inline bool frozenArrayElementNamesParam(SemaContext& ctx,
                                          const TypeRef* element,
                                          std::string_view name) {
    if (!element || name.empty()) return false;
    TypeRef* probe = ctx.makeTypeRef();
    probe->kind = TypeRef::Kind::Primitive;
    probe->primitive = PrimitiveType::Int;
    std::unordered_map<std::string_view, TypeRef*> subst;
    subst.emplace(name, probe);
    const TypeRef* substituted = substituteGenericArgs(
        const_cast<TypeRef*>(element),
        SubstArgs{ctx, subst, {},
                  /*validateNestedInlineArrays=*/false,
                  /*aliasChainParams=*/true});
    return substituted != element;
}

// fix #10893 (stdlib §4.19 / spec §3.6 rule 2 / §26.4, v0.376): the type
// parameters a generic extension block's HEAD binds.
//
// §26.4 (v0.303): "each bare single-segment non-nullable identifier
// introduces a fresh block-level type parameter — always", in an ARGUMENT
// position of the block's head, at any depth through generic arguments. The
// rule itself lives in ONE place (`Resolver::bindExtensionTargetTypeParams`,
// which binds the names into the block's scope); this mirrors it for the
// readers that need the NAMES without the scope — the §4.19 element chain,
// which must know which parameters an extension block's members bind.
inline std::vector<std::string>
frozenArrayExtensionParamNames(const ast::ExtensionDecl* ext) {
    std::vector<std::string> out;
    if (!ext || !ext->targetType) return out;
    std::function<void(const ast::Type&)> collect = [&](const ast::Type& t) {
        for (const auto& ga : t.genericArgs) {
            if (!ga) continue;
            if (ga->kind != ast::TypeKind::Named || !ga->name ||
                ga->name->parts.size() != 1 || ga->nullable)
                continue;
            if (!ga->genericArgs.empty()) {
                collect(*ga);
                continue;
            }
            out.push_back(std::string(ga->name->parts[0]));
        }
    };
    collect(*ext->targetType);
    return out;
}

// fix #10892 / #10893 / #10894 (stdlib §4.19 / spec §3.6 rule 2, v0.376):
// the parameters in scope where a §4.19 element type was written, innermost
// first — the chain's remaining links (§3.6 rule 2's "through any chain of
// such declarations").
//
// The list is what names the OWNER of a parameter the substituted element
// still names when the instantiation site's own scope does not bind it (the
// class-and-method parameters together — #10892's third shape).
//
// §26.4 (v0.303) puts a generic EXTENSION BLOCK's parameters in the same
// list: they "count, for this rule, as parameters of each of its members",
// so a parameter the element names under the block is bound by the MEMBER —
// and the MEMBER is the owner the chain's next link names (the review of
// cbfde4b60: without the block's parameters in the scope, an element naming
// one had no owner to walk to, and the requirement was lost).
inline std::vector<FrozenArrayScopeParam> frozenArrayElementScope(
    const ast::MethodDecl* method, const TypeSymbol* type,
    const ast::ExtensionDecl* ext) {
    std::vector<FrozenArrayScopeParam> scope;
    if (method)
        for (const ast::GenericParam& gp : method->genericParams)
            scope.push_back({method, std::string(gp.name)});
    // The block's parameters, owned by the MEMBER (§26.4).
    if (method && ext)
        for (const std::string& nm : frozenArrayExtensionParamNames(ext))
            scope.push_back({method, nm});
    if (type)
        for (const Symbol* gp : type->genericParams)
            if (gp)
                scope.push_back({typeParamOwnerKey(type),
                                 std::string(gp->name)});
    return scope;
}

// fix #10892 / #10893 / #10894 (stdlib §4.19 / spec §3.6 rule 2, v0.376):
// the INNERMOST declaration that binds a parameter the element names — the
// declaration the §4.19 obligation belongs to.
//
// §3.6 rule 2's chain walks OUTWARD from there ("`F<R>` at each call where
// `Eq<R>` would be, through any chain of such declarations"), so the
// rejection lands at the OUTER instantiation. Publishing the obligation on
// two owners at once would run two chains in OPPOSITE directions — the
// method's chain walks out to the type, the type's chain walks back in to
// the method — and the same requirement would be reported TWICE, at two
// different sites.
//
// The three sources, in the order §2.7's name resolution reads them:
//
//   1. the METHOD's own parameter (§3.6 rule 2: "a use of a generic method's
//      own parameter ... is checked at each instantiation of the method");
//   2. a GENERIC EXTENSION BLOCK's parameter, which "count[s], for this rule,
//      as parameters of each of its members" (§26.4) — so the obligation is
//      the MEMBER's;
//   3. the TYPE's own parameter (§3.6 rule 2: "A use of a generic type's
//      parameter, in any member body ... is therefore a requirement of the
//      constructed type").
//
// ONE definition, so the two publishers — the Resolver (which sees the
// DECLARATION) and the ExprTC (which sees the INFERRED factory element) —
// cannot drift on which declaration an obligation belongs to.
inline const void* frozenArrayElementOwner(
    SemaContext& ctx, const TypeRef* element, const ast::MethodDecl* method,
    const TypeSymbol* type, const ast::ExtensionDecl* ext,
    bool* ownerIsType) {
    if (ownerIsType) *ownerIsType = false;
    if (method)
        for (const ast::GenericParam& gp : method->genericParams)
            if (frozenArrayElementNamesParam(ctx, element, gp.name))
                return method;
    if (method && ext)
        for (const std::string& nm : frozenArrayExtensionParamNames(ext))
            if (frozenArrayElementNamesParam(ctx, element, nm))
                return method;
    if (type)
        for (const Symbol* gp : type->genericParams)
            if (gp && frozenArrayElementNamesParam(ctx, element, gp->name)) {
                if (ownerIsType) *ownerIsType = true;
                return typeParamOwnerKey(type);
            }
    return nullptr;
}

}  // namespace bezel::sema
