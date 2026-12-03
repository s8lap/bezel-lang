#pragma once

// §21.4 (v0.361): the ELEMENT type a `for var x in <source>` loop iterates —
// the type the loop variable has when it carries no annotation, and the type
// an annotation is checked against ("An optional type annotation must match or
// be implicitly convertible from the source's element type").
//
// WHY THIS IS SHARED (fix #10017). Two layers ask this question and must
// answer it identically:
//
//   * sema — `ExprTC::visitStmt`'s `ForStmt` arm types the loop variable and
//     checks the annotation against the answer;
//   * codegen — `Emitter::lowerForBody`'s annotation conversion (§5.1) must
//     know the SOURCE element type to convert it: widening, nullable lift and
//     the §8.6 boxing of a value-typed element into an `Object` / interface
//     slot. It used to re-derive the element from the iterable's FIRST generic
//     argument, which is wrong or absent for a `string` (no generic
//     arguments, element `char`), a `Dictionary<K,V>` / `SortedDictionary<K,V>`
//     (first argument is the KEY; the element is `DictionaryEntry<K,V>`), an
//     `IGrouping<K,T>` and a user `IEnumerable<E>` class, so the Object-
//     annotated loop over those sources read an unboxed value as an `Object`.
//
// Spelling the recognizer twice is how those two drift; this is the ONE
// definition and both read it. The body is the one the sema arm had inline.

#include <string_view>

#include "ast/Node.hpp"
#include "sema/EnumerableElem.hpp"
#include "sema/GroupingElem.hpp"
#include "sema/SemaContext.hpp"
#include "sema/Symbol.hpp"
#include "sema/TypeRef.hpp"

namespace bezel::sema {

// The element type of `fs`'s iterable, or nullptr when it cannot be inferred.
// `*owningDictionarySource` is set when the source is an `OwningDictionary<K,V>`
// (stdlib §4.9: not directly iterable) so the sema caller can diagnose it; a
// codegen caller passes nullptr.
inline TypeRef* forInElementType(SemaContext& ctx, const ast::ForStmt* fs,
                                 bool* owningDictionarySource = nullptr) {
    TypeRef* elem = nullptr;
    if (auto* range =
                   dynamic_cast<const ast::RangeExpr*>(
                       fs->iterable.get())) {
        if (range->lo)
            elem = ctx.exprType(*range->lo);
        else if (range->hi)
            elem = ctx.exprType(*range->hi);
    } else if (fs->iterable) {
        TypeRef* userForInElem = nullptr;   // fix #9899
        // §15.1: `for var x in a` over an inline array — the
        if (auto* tt = ctx.exprType(*fs->iterable)) {
            // §15.1: `for var x in a` over an inline array.
            if (tt->kind == TypeRef::Kind::InlineArray &&
                tt->arrayElement) {
                elem = tt->arrayElement;
            // §4.6: `for var c in s` over a string → char.
            } else if (tt->kind == TypeRef::Kind::Primitive &&
                       tt->primitive == PrimitiveType::String) {
                elem =
                    ctx.primitiveTypeRef(PrimitiveType::Char);
            // fix #5125 (stdlib §3.3 / §4.16, v0.307): `for var c in sp`
            // over a `ReadOnlyStringSpan` — `string.AsSpan()` types the
            // call as a Named TypeRef with `declaration = nullptr` and
            // a synthetic `astNode` naming "ReadOnlyStringSpan"
            // (ExprTypecheck_Calls.cpp), so this is non-generic
            // (TypeResolution_Names.cpp: arity 0) and has no
            // `declaration` to search for a `GetEnumerator` — it never
            // reached the `!genericArgs.empty()` branch below, nor the
            // `declaration`-driven user-IEnumerable BFS branch (it is
            // iterated via the §4.16 direct-indexed-loop shape,
            // mirroring the indexer's element type at
            // ExprTypecheck_Exprs.cpp: "§3.3 (#883):
            // ReadOnlyStringSpan[i] → char"). Without this case
            // `elem` stayed null, so the loop variable's
            // type never reached the §3.5 char-arithmetic gate
            // (`reportBoolOperandExcludedFromArithmeticOrOrdering`)
            // and `sum + c` was silently admitted. Match on
            // `headName()` (not `declaration->name`, which is null
            // here) — the same head-name style already used for
            // ReadOnlyStringSpan's indexer element type below.
            } else if (tt->kind == TypeRef::Kind::Named &&
                       tt->headName() == "ReadOnlyStringSpan") {
                elem =
                    ctx.primitiveTypeRef(PrimitiveType::Char);
            // fix #9899 (§29.2, §14.1, v0.360): a USER class or
            // interface that IMPLEMENTS `IEnumerable<E>` — "typed as
            // `IEnumerable<T>` (or implements `IEnumerable<T>` through
            // inheritance)", §29.2's `var x := __enumerator.Current`
            // is the implemented interface's `E`, with the receiver's
            // instantiation applied to it. It is NOT the user type's
            // OWN first generic argument (`GSrc<T>: IEnumerable<int>`
            // read at `GSrc<string>` iterates `int`, not `string`;
            // `GSrc<K, V>: IEnumerable<V>` iterates `V`). Read by the
            // shared recognizer (`sema/EnumerableElem.hpp`) the §5
            // operators already use, BEFORE the builtin-collection
            // `genericArgs[0]` shortcut below.
            } else if (tt->kind == TypeRef::Kind::Named &&
                       tt->declaration && tt->declaration->decl &&
                       (userForInElem =
                            userEnumerableElemType(tt, &ctx))) {
                elem = userForInElem;
            // §3 / §29.2: runtime Array<T> or other IEnumerable<T>
            // with a Named TypeRef — element type from first generic arg.
            // Guard: Dictionary<K,V> and OwningDictionary<K,V> are NOT
            // directly iterable (stdlib §4.8 / §4.9 — no default
            // `for var e in d` iteration is provided). Blindly taking
            // genericArgs[0] (K) mis-types the element and causes a
            // confusing late failure; emit a clear diagnostic instead.
            } else if (tt->kind == TypeRef::Kind::Named &&
                       !tt->genericArgs.empty() &&
                       tt->genericArgs[0]) {
                // Check whether the Named type is Dictionary or
                // OwningDictionary.
                // §4.8 v0.135 (#548): Dictionary<K,V> is directly
                // iterable — `for var e in d` yields DictionaryEntry<K,V>
                // (the ICollection element type), one per live entry in
                // insertion order.
                // §4.9 v0.135: OwningDictionary<K,V> is NOT directly
                // iterable — the #530 diagnostic is narrowed to it only.
                std::string_view colTypeName;
                if (tt->astNode && tt->astNode->name &&
                    !tt->astNode->name->parts.empty())
                    colTypeName = tt->headName();
                else if (!tt->importedName.empty())
                    colTypeName = tt->importedName;
                if ((colTypeName == "Dictionary" ||
                     colTypeName == "SortedDictionary") &&
                    tt->genericArgs.size() >= 2 &&
                    tt->genericArgs[1]) {
                    // per stdlib §4.8 (v0.135) / §4.12 (v0.165) / §21:
                    // `for var e in d` on Dictionary<K,V> or
                    // SortedDictionary<K,V> yields DictionaryEntry<K,V>.
                    // DictionaryEntry<K,V> is a builtin record with no
                    // user TypeSymbol; represent it as a synthetic Named
                    // TypeRef with importedName="DictionaryEntry" and
                    // genericArgs=[K, V] so sema can type e.Key/e.Value.
                    static const char kDictEntryName[] = "DictionaryEntry";
                    auto* entryTy = ctx.makeTypeRef();
                    entryTy->kind = TypeRef::Kind::Named;
                    entryTy->declaration = nullptr;
                    entryTy->astNode = nullptr;
                    entryTy->importedName = kDictEntryName;
                    entryTy->genericArgs.push_back(tt->genericArgs[0]); // K
                    entryTy->genericArgs.push_back(tt->genericArgs[1]); // V
                    elem = entryTy;
                } else if (colTypeName == "OwningDictionary") {
                    // per §4.9 (v0.135): OwningDictionary direct iteration
                    // is not provided (#530 diagnostic, narrowed from
                    // both dict kinds to owning kind only).
                    if (owningDictionarySource) *owningDictionarySource = true;
                } else if (TypeRef* grpElem =
                               iGroupingElemTypeRef(tt)) {
                    // stdlib §5 / fix #6627: `IGrouping<TKey, T> :
                    // IEnumerable<T>` — the loop variable takes the
                    // ELEMENT type T (genericArgs[1]); genericArgs[0] is
                    // the KEY type. Taken before the genericArgs[0]
                    // fallback below, which would type the loop
                    // variable as the key (the issue's own symptom:
                    // `for var q in g do … q.age …` reported "string
                    // member `.age`" because `q` was the string key).
                    elem = grpElem;
                } else {
                    // Covers Array<T>, Stack<T>, Queue<T>, Set<T>,
                    // LinkedList<T>, and other IEnumerable<T> types that
                    // expose their element type T as genericArgs[0].
                    elem = tt->genericArgs[0];
                }
            } else if (tt->kind == TypeRef::Kind::Named &&
                       tt->declaration) {
                // §29.2: user-defined IEnumerable<T> — find GetEnumerator
                // and read its return type's first generic arg (T).
                auto* ts = tt->declaration;
                // Walk ts and its base types (simple BFS).
                std::vector<const TypeSymbol*> queue = {ts};
                for (std::size_t qi = 0; qi < queue.size(); ++qi) {
                    const TypeSymbol* t = queue[qi];
                    for (auto* m : t->members) {
                        auto* ms = dynamic_cast<MethodSymbol*>(m);
                        if (ms && ms->name == "GetEnumerator" && ms->decl) {
                            // SEAM-DEBT: #10235 a GetEnumerator MethodDecl return-type read (#10017): read off the sema symbol, not its AST decl.
                            auto* md = dynamic_cast<const ast::MethodDecl*>(ms->decl);
                            if (md && md->returnType) {
                                auto* rt = ctx.resolvedType(*md->returnType);
                                if (rt && !rt->genericArgs.empty() && rt->genericArgs[0])
                                    elem = rt->genericArgs[0];
                            }
                            break;
                        }
                    }
                    if (elem) break;
                    for (auto* bt : t->baseTypes) if (bt) queue.push_back(bt);
                }
            }
        } else if (auto* cl =
                       dynamic_cast<const ast::CollectionLiteralExpr*>(
                           fs->iterable.get())) {
            // §16: `for var x in [e1, e2, ...]` — infer element
            // type from first element.
            if (!cl->isDict && !cl->elements.empty() &&
                cl->elements[0]) {
                elem = ctx.exprType(*cl->elements[0]);
            }
        }
    }
    return elem;
}

}  // namespace bezel::sema
