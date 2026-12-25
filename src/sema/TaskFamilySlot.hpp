#pragma once

// §36.6 *`Task`-family substitutions are excluded from bare-parameter
// function slots* (spec §36.6, v0.376) — the parameter-side rule.
//
// THE RULE, VERBATIM (spec §36.6, v0.376):
//
//   "a member whose declared type or signature contains, anywhere within a
//   parameter's declared type, a function type whose return slot is a bare
//   type parameter is inadmissible at an instantiation substituting a
//   `Task`-family type (`Task`/`Task<T>`/`OwningTask<T>`) for that parameter
//   — rejected at the instantiation under §3.6 rules 2/4's per-instantiation
//   pattern, the diagnostic naming the instantiation and the sound
//   spellings: a slot declared with a `Task`-family return (`f: () ->
//   Task<T>`, pre-substitution mint-classified) or a concrete function type,
//   or the task collection built by statement (`tasks.Add(FetchAsync(x))`)."
//
// and its own carve-out, immediately after:
//
//   "Every non-mint substitution is untouched; a bare parameter in a
//   function type's parameter slots, or as a plain parameter type
//   (`Pick<T>(a: T, b: T): T` at `T = Task<int>` — a sound argument-sourced
//   lend), is outside this rule."
//
// WHY THE RULE EXISTS (the seam it closes, §36.6's own words): "The
// pre-substitution keying cannot see through a function slot, and
// post-substitution keying is the recorded decline; the seam is closed by
// admissibility". A slot declared `f: () -> T` is pre-substitution NOT
// mint-announcing (§36.4's calls-mint clause 7 reads the DECLARED,
// pre-substitution return slot, and a bare type parameter is never
// mint-announcing), so a lambda formed at that slot is admitted as a LEND
// (§36.6's *Bare-type-parameter returns* caller side). But the CALLER of
// the value invokes it under the SUBSTITUTED return type, and at a
// `Task`-family substitution that invocation MINTS (§36.4's
// announcement table, function-value column): two owners over one minted
// frame — the leak the recorded residual #1802 named.
//
// TWO SITES, ONE PREDICATE. §3.6 rule 2 splits the rule's two shapes:
//
//   * a generic METHOD's own type parameter — "a use of a generic method's
//     own parameter ... is checked at each instantiation of the method, a
//     call at explicit or inferred type arguments or a method-reference
//     formation at its type arguments (§27.6) among them" (§3.6 rule 2).
//     The site is the CALL; the substitution is the call's type arguments.
//
//   * a generic TYPE's own type parameter — "A use of a generic type's
//     parameter, in any member body, accessor, constructor, initializer or
//     destructor the program declares for the type, is therefore a
//     requirement of the constructed type, checked at every site that names
//     it whether or not the program reaches that member" (§3.6 rule 2).
//     The site is the INSTANTIATION of the type; the substitution is the
//     type arguments.
//
// Both ask the SAME question — "does this member parameter's declared type
// carry a function type whose return slot is a bare type parameter that
// this instantiation binds to a `Task`-family type?" — so the question has
// ONE predicate HERE, and the two sites each supply their own
// (declaration, substitution) pair.
//
// THE TASK FAMILY. `Task`, `Task<T>` and `OwningTask<T>` (spec §36.6's own
// parenthetical). The compiler's own authority for the family is
// `common::isTaskFamilyHead` (src/common/BuiltinRegistry.cpp), the SAME
// table the announcement table's rows 2-3 and §36.4's calls-mint rule
// read — so this rule cannot disagree with them about which types mint.
//
// NOT IN SCOPE. The iterable family: §36.6's parameter-side rule names the
// `Task` family only, and the iterable family's exclusion is reached
// INHABITANT-SIDE ("At a parameter's slots the iterable family needs no
// per-substitution exclusion ... the mint-laundering inhabitants are
// rejected inhabitant-side", §36.6). The non-parameter positions (a return
// type, a field, a property) are §36.6's *Exported mint slots* — a
// different rule, and not this one.

#include <cstddef>
#include <string>
#include <string_view>
#include <unordered_map>

#include "common/BuiltinRegistry.hpp"
#include "sema/TypeRef.hpp"
#include "sema/TypeSpelling.hpp"

namespace bezel::sema {

// The §36.6 VERDICT for ONE member parameter, given the substitution its
// instantiation binds.
struct TaskFamilySlotVerdict {
    // true — the parameter is inadmissible at this instantiation.
    bool rejected = false;
    // The bare type parameter the function type's return slot carries (the
    // one the substitution binds). Empty when `rejected` is false.
    std::string_view typeParamName;
    // The Task-family type argument the substitution binds it to. Null when
    // `rejected` is false.
    const TypeRef* taskArg = nullptr;
};

// Is `name` one of the type-parameter names the substitution binds? The
// substitution's KEYS are that set — the caller supplies the declaration's
// own type parameters and what each instantiation binds them to, so a bare
// type parameter that is NOT among them (a class's parameter seen from a
// generic method's call site, or a method's own parameter seen from the
// class's instantiation site) is not this rule's subject.
inline bool substitutionBindsTypeParam(
        const std::unordered_map<std::string_view, TypeRef*>& subst,
        std::string_view name) {
    return name.empty() ? false : subst.find(name) != subst.end();
}

// The SHAPE: a Named TypeRef with no declaration, no type arguments and a
// name — the compiler's own shape for a bare type parameter (the resolver
// writes it as "a Named with no declaration", TypeResolution_Names.cpp;
// the loader writes it as a Named with `typeParam = Param`,
// ModuleLoader.cpp). The name decides whether it is one of the type
// parameters THIS substitution binds, so a built-in that happens to share a
// name with one (a class `Box<Stopwatch>`) is not captured.
inline bool isBareTypeParameterRef(const TypeRef* t) {
    return t && t->kind == TypeRef::Kind::Named && !t->declaration &&
           t->genericArgs.empty();
}

// Walk `declared` — a member parameter's DECLARED type — for a function
// type whose RETURN slot is a bare type parameter the substitution binds.
//
// "anywhere within a parameter's declared type" (§36.6): the walk descends
// into a type argument (`Array<() -> T>`) and into a nested function type's
// slots. It does NOT descend into a function type's PARAMETER slots for the
// purpose of finding a RETURN slot — the SPEC puts a type parameter inside a
// function type that is itself inside a function type out of bounds (§36.6's
// depth rule, "A type parameter occurs in a function type at depth one only":
// `reg: (() -> T) -> ()` and its siblings "are compile errors naming this
// rule").
//
// BUT THIS COMPILER DOES NOT ENFORCE THAT BOUND (fix #11099 follow-up,
// v0.377): the depth rule is UNIMPLEMENTED, a pre-existing gap — the shape
// `reg: (() -> T) -> ()` is ACCEPTED by the compiler, on this tree and on the
// base alike (MEASURED). So the sentence this comment used to carry — "such a
// shape is already refused at the declaration" — was FALSE of this compiler,
// and would have led a maintainer to believe the depth bound was enforced.
// The truth is narrower: such a shape is NOT refused at the declaration, so
// the walk's refusal to descend into a function type's parameter slots leaves
// that shape UNEXAMINED here.
//
// THE BEHAVIOUR IS NEVERTHELESS CORRECT: §36.6's own carve-out puts "a bare
// parameter in a function type's parameter slots" outside the rule ("Every
// non-mint substitution is untouched; a bare parameter in a function type's
// parameter slots, or as a plain parameter type (`Pick<T>(a: T, b: T): T` at
// `T = Task<int>` — a sound argument-sourced lend), is outside this rule"),
// so a shape the depth rule would have refused is one this rule does not
// reach anyway.
//
// The RETURN slot is read with the nullability stripped (§36.4's keying
// rule: "with nullability stripped"), so `() -> T?` is the same slot as
// `() -> T`.
inline const TypeRef* findBareParameterFunctionSlot(
        const TypeRef* declared,
        const std::unordered_map<std::string_view, TypeRef*>& subst,
        std::string_view* outParamName) {
    if (!declared) return nullptr;
    switch (declared->kind) {
    case TypeRef::Kind::Function: {
        const TypeRef* ret = declared->funcReturn;
        if (!ret) return nullptr;
        if (isBareTypeParameterRef(ret) &&
            substitutionBindsTypeParam(subst, ret->headName())) {
            if (outParamName) *outParamName = ret->headName();
            return ret;
        }
        // A nested function type's own return slot (`() -> () -> T`) — the
        // depth rule refuses that shape at the declaration, so this arm
        // finds nothing in a program that got this far; it is here so the
        // walk is total.
        return findBareParameterFunctionSlot(ret, subst, outParamName);
    }
    case TypeRef::Kind::Named: {
        for (const TypeRef* arg : declared->genericArgs) {
            const TypeRef* hit =
                findBareParameterFunctionSlot(arg, subst, outParamName);
            if (hit) return hit;
        }
        return nullptr;
    }
    case TypeRef::Kind::InlineArray:
        return findBareParameterFunctionSlot(declared->arrayElement, subst,
                                             outParamName);
    default:
        return nullptr;
    }
}

// THE PREDICATE. Given a member parameter's DECLARED type and the
// substitution its instantiation binds, decide §36.6's verdict.
//
// `subst` maps the DECLARATION's own type-parameter names to the type
// arguments the instantiation binds them to. A parameter type that names a
// type parameter outside that set is not this rule's subject (the class's
// parameters seen from a method's call site, and the method's own
// parameters seen from the class's instantiation site — each is the other
// site's subject).
inline TaskFamilySlotVerdict taskFamilyBareParameterSlot(
        const TypeRef* declaredParamType,
        const std::unordered_map<std::string_view, TypeRef*>& subst) {
    TaskFamilySlotVerdict v;
    if (subst.empty()) return v;
    std::string_view paramName;
    const TypeRef* slot = findBareParameterFunctionSlot(declaredParamType, subst,
                                                        &paramName);
    if (!slot) return v;
    auto it = subst.find(paramName);
    if (it == subst.end() || !it->second) return v;
    const TypeRef* arg = it->second;
    if (arg->kind != TypeRef::Kind::Named) return v;
    // The `Task` family: `Task`, `Task<T>` and `OwningTask<T>` (§36.6's own
    // parenthetical) — the compiler's own family table, the SAME one the
    // announcement table's rows 2-3 read.
    if (!common::isTaskFamilyHead(arg->headName())) return v;
    v.rejected = true;
    v.typeParamName = paramName;
    v.taskArg = arg;
    return v;
}

// THE DIAGNOSTIC. §36.6 asks for a diagnostic that "names the
// instantiation and the sound spellings: a slot declared with a `Task`-family
// return (`f: () -> Task<T>`, pre-substitution mint-classified) or a concrete
// function type, or the task collection built by statement
// (`tasks.Add(FetchAsync(x))`)".
//
// `instantiationName` names the instantiation being refused (`Make<Task<int>>`
// for a generic method, `S<Task<int>>` for a generic type); `memberName` and
// `paramName` name the member and the offending parameter.
inline std::string taskFamilyBareParameterSlotMessage(
        const std::string& instantiationName, const std::string& memberName,
        const std::string& paramName, const TaskFamilySlotVerdict& v) {
    std::string msg = "`" + instantiationName + "` is not admissible: the "
                      "parameter `" + paramName + "` of `" + memberName +
                      "` has a declared type carrying a function type whose "
                      "return slot is the bare type parameter `" +
                      std::string(v.typeParamName) +
                      "`; binding it to the `Task`-family type `" +
                      spellTypeRefWithArgs(v.taskArg) +
                      "` lets a caller of that parameter's value mint a frame "
                      "the implementation lends (§36.6): declare the "
                      "parameter with a `Task`-family return "
                      "(`f: () -> Task<T>`), with a concrete function type, or "
                      "collect the tasks by statement "
                      "(`tasks.Add(FetchAsync(x))`) (§36.6, §3.6 rule 2)";
    return msg;
}

}  // namespace bezel::sema
