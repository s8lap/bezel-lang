#include "codegen/TypeIdentity.hpp"

#include <cstddef>
#include <cstdint>

#include "sema/TypeRef.hpp"

namespace bezel::codegen::type_identity {

std::string mangledTypeName(const sema::TypeSymbol* ts) {
    if (!ts) return "";
    std::string cls(ts->name);
    if (!ts->enclosingTypePath.empty()) {
        // `enclosingTypePath` is the dotted §11.6 surface path ("A.B");
        // re-spell its separators for the linker.
        std::string path = ts->enclosingTypePath;
        for (char& c : path)
            if (c == '.') c = '+';
        cls = path + "+" + cls;
    }
    if (!ts->genericParams.empty())
        cls += "." + std::to_string(ts->genericParams.size());
    if (ts->moduleName.empty()) return cls;
    return ts->moduleName + "." + cls;
}

std::string mangleTypeRefForSymbol(const sema::TypeRef* t) {
    if (!t) return "v";
    std::string s;
    switch (t->kind) {
        case sema::TypeRef::Kind::Named:
            if (t->declaration) {
                s = mangledTypeName(t->declaration);
            } else {
                // Builtin generic head with no declaration symbol
                // (OwningArray<T>, Task<T>, ... per §2.5/§29.3) —
                // headName() is the alias-transparent syntactic head.
                s = std::string(t->headName());
                if (s.empty()) s = "u";
            }
            for (const sema::TypeRef* a : t->genericArgs)
                s += "_" + mangleTypeRefForSymbol(a);
            break;
        case sema::TypeRef::Kind::Primitive:
            switch (t->primitive) {
                case sema::PrimitiveType::Bool:    s = "bool";    break;
                case sema::PrimitiveType::Char:    s = "char";    break;
                case sema::PrimitiveType::String:  s = "string";  break;
                case sema::PrimitiveType::Byte:    s = "byte";    break;
                case sema::PrimitiveType::SByte:   s = "sbyte";   break;
                case sema::PrimitiveType::Short:   s = "short";   break;
                case sema::PrimitiveType::UShort:  s = "ushort";  break;
                case sema::PrimitiveType::Int:     s = "int";     break;
                case sema::PrimitiveType::UInt:    s = "uint";    break;
                case sema::PrimitiveType::Long:    s = "long";    break;
                case sema::PrimitiveType::ULong:   s = "ulong";   break;
                case sema::PrimitiveType::Float:   s = "float";   break;
                case sema::PrimitiveType::Double:  s = "double";  break;
                case sema::PrimitiveType::Decimal: s = "decimal"; break;
                case sema::PrimitiveType::Object:  s = "object";  break;
                default:                           s = "prim";   break;
            }
            break;
        case sema::TypeRef::Kind::Unit:
            s = "unit";
            break;
        case sema::TypeRef::Kind::InlineArray:
            s = "arr" + std::to_string(t->arraySizeValue) +
                (t->arrayOwned ? "o" : "") + "_" +
                mangleTypeRefForSymbol(t->arrayElement);
            break;
        case sema::TypeRef::Kind::Function:
            s = "fn";
            for (const auto& p : t->funcParams)
                s += "_" + mangleTypeRefForSymbol(p.type);
            s += "_r" + mangleTypeRefForSymbol(t->funcReturn);
            break;
        case sema::TypeRef::Kind::Error:
        default:
            s = "err";
            break;
    }
    if (t->nullable) s += "n";
    return s;
}

// fix #10833 (§11.1 / §11.2, §2.8.3 rule 3 and 4, v0.363): the ONE injective
// spelling of a type argument inside a program-wide linkonce_odr symbol name
// — the box vtable of a generic record (#10782) and the ITAB KEY of a generic
// interface instantiation (#10561) both name their arguments with it, so two
// distinct instantiations never merge onto one global and every module spells
// the one type the one way.
//
// The argument identity must be INJECTIVE over the type grammar — two
// different types must never spell the same name, or the linker merges
// their box vtables (the round-1/round-2 SIGSEGV). `mangleTypeRefForSymbol`
// is NOT injective: it marks a nullable type by appending `n` and joins
// arguments with `_`, so `Q?` and a record named `Qn` both spell
// `MA.Qn`, and `Q2<int>?` and `Q2<int?>` both spell `MA.Q2.1_intn`
// (MEASURED, three real modules: SIGSEGV, or `True` for two unrelated
// types). So the box vtable spells its arguments with its OWN encoding, a
// serialization of the TypeRef tree in which every delimiter is a
// character no identifier, module name or arity can contain:
//
//   T      := Node ['?']                    '?' = nullable, postfix
//   Node   := Decl ['<' T {',' T} '>']      a declared Named type
//           | '%' Ident ['<' T {',' T} '>'] a declaration-less builtin head
//           | '%p.' Ident ['.' Arity] ['<' … '>']   a synthesized PRELUDE type
//           | '%' PrimKeyword | '%unit' | '%err' | '%v'
//           | '[' Size ['o'] ']' T          an inline array (o = owned)
//           | '(' [Param {',' Param}] ')=' ['owned:'] '{' T '}'   a function type
//   Param  := [Modifier ':'] T
//
// `Decl` is `mangledTypeName` — the declaring module, the enclosing-type
// path and the arity, the rule-3 key the descriptors and class vtables
// already use — and consists only of identifier characters, `.`, `+`
// and digits. None of `% [ ] ( ) < > , ? = :` can occur in it, and the
// first character of every Node decides its production, so for the
// argument shapes that reach the box vtable (declared and builtin Named
// types with their arguments, primitives, unit, inline arrays, at any
// depth) the string parses back to exactly one tree (an LL(1) grammar):
// two distinct TypeRefs have two distinct spellings. A FUNCTION type
// brackets its return type (`(A)={B?}` is a function returning `B?`,
// `(A)={B}?` a nullable function returning `B`) so the trailing `?`
// cannot read both ways; the function spelling reaches the itab key
// (#10833: `IA<(A)=B?>` beside `IA<((A)=B)?>`). A synthesized PRELUDE type
// (`DayOfWeek`, …) is injected into EVERY module with that module's
// `moduleName`, so it is spelled module-independently (`%p.DayOfWeek`,
// `descriptorGlobalName`'s convention, #10783 round 1) — ONE name for
// the one type, distinct from every user type (`%` never starts a Decl).
std::string typeIdentitySpelling(const sema::TypeRef* t) {
    using TK = sema::TypeRef::Kind;
    if (!t) return "%v";
    auto argList = [&](const sema::TypeRef* n) {
        std::string l;
        if (n->genericArgs.empty()) return l;
        l += "<";
        for (std::size_t i = 0; i < n->genericArgs.size(); ++i) {
            if (i) l += ",";
            l += typeIdentitySpelling(n->genericArgs[i]);
        }
        l += ">";
        return l;
    };
    std::string s;
    switch (t->kind) {
        case TK::Named:
            if (t->declaration && t->declaration->isSynthesizedPrelude) {
                const sema::TypeSymbol* d = t->declaration;
                s = "%p." + std::string(d->name);
                if (!d->genericParams.empty())
                    s += "." + std::to_string(d->genericParams.size());
            } else if (t->declaration) {
                s = mangledTypeName(t->declaration);
            } else {
                s = "%" + std::string(t->headName());
            }
            s += argList(t);
            break;
        case TK::Primitive: {
            sema::TypeRef bare = *t;
            bare.nullable = false;
            s = "%" + mangleTypeRefForSymbol(&bare);
            break;
        }
        case TK::Unit:
            s = "%unit";
            break;
        case TK::InlineArray:
            s = "[" + std::to_string(t->arraySizeValue) +
                (t->arrayOwned ? "o" : "") + "]" +
                typeIdentitySpelling(t->arrayElement);
            break;
        case TK::Function:
            s = "(";
            for (std::size_t i = 0; i < t->funcParams.size(); ++i) {
                if (i) s += ",";
                if (!t->funcParams[i].modifier.empty())
                    s += std::string(t->funcParams[i].modifier) + ":";
                s += typeIdentitySpelling(t->funcParams[i].type);
            }
            s += ")=";
            if (t->funcReturnOwned) s += "owned:";
            s += "{" + typeIdentitySpelling(t->funcReturn) + "}";
            break;
        case TK::Error:
        default:
            s = "%err";
            break;
    }
    if (t->nullable) s += "?";
    return s;
}

// fix #10561 (§11.1 / §11.2, v0.361): the NAME of an instantiation's itab
// key — the deterministic, linker-safe spelling of (interface, arguments).
//
// The interface is named by `mangledTypeName` (module-qualified, §2.8.2
// clause 3) and each argument by `typeIdentitySpelling` — an INJECTIVE
// structural spelling (fix #10833: `mangleTypeRefForSymbol` is not — it
// writes a nullable `Q?` and a record `Qn` the same, so `IGet<Q?>` and
// `IGet<Qn>` shared ONE key and the second itab overwrote the first), which
// spells a function type's PARAMETERS and RETURN TYPE. So `IA<(string) -> int>` and
// `IA<(int) -> int>` are two names, and `IA<int>` and `IA<string>` are two
// names.
std::string ifaceInstItabKeyName(
        const sema::TypeSymbol* iface,
        const std::vector<const sema::TypeRef*>& args) {
    std::string name = "itabkey$";
    name += mangledTypeName(iface);
    for (const sema::TypeRef* a : args) {
        name += "$";
        name += typeIdentitySpelling(a);
    }
    return name;
}

// A structural, pointer-based cache key for a constructed generic type. Unlike
// the readable name, this disambiguates distinct declarations sharing a name
// (declaration pointer) and primitives by enum value, and recurses through the
// argument list — so two type-arg lists produce the same key iff they denote the
// same type (pointer identity + nullability), which is exactly the runtime
// identity `is`/`as` must honor.
static void appendDescKey(const sema::TypeRef* t, std::string& out) {
    if (!t) { out += "0;"; return; }
    switch (t->kind) {
        case sema::TypeRef::Kind::Named:
            if (t->declaration) {
                out += 'C';
                out += std::to_string(reinterpret_cast<std::uintptr_t>(
                    static_cast<const void*>(t->declaration)));
                out += '<';
                for (const sema::TypeRef* a : t->genericArgs) appendDescKey(a, out);
                out += '>';
            } else {
                // #2013 (§12.7 type-test invariance, §2.8.3 rule 4 monomorphization,
                // §17.4): a null-DECLARATION builtin generic type (Array<T>,
                // Dictionary<K,V>, Task<T>, … — declaration intentionally null, per
                // TypeResolution_Names §2.5/§29.3) MUST recurse into its generic
                // arguments, exactly as the resolved-Named branch above does.
                // Emitting only "U"+headName made `Array<int>` and
                // `Array<string>` share ONE key ("UArray") — collapsing them
                // onto one runtime descriptor (descIdentityKey) and one
                // method-specialization body (typeRefIdentityKey /
                // buildSpecializedMethodFn), so the second instantiation reused
                // the first's — the descriptor-identity / monomorphization
                // collision this key must honor (the null-decl-NO-arg case,
                // e.g. IOException vs ArgumentException, was already fixed by
                // #1944 via headName; this is its generic-ARG counterpart). The
                // '<' '>' delimit the arg keys so they cannot bleed into a
                // following sibling key, mirroring the declaration branch.
                out += "U";
                out += std::string(t->headName());
                out += '<';
                for (const sema::TypeRef* a : t->genericArgs) appendDescKey(a, out);
                out += '>';
            }
            break;
        case sema::TypeRef::Kind::Primitive:
            out += "P";
            out += std::to_string(static_cast<int>(t->primitive));
            break;
        case sema::TypeRef::Kind::InlineArray:
            // #2001 (§2.8.3 rule 4 value/inline-array type args, §12.7 type-test
            // invariance): the key MUST encode the inline-array size N (and
            // ownedness) — otherwise `C<Box<[3]int>>` and `C<Box<[4]int>>`
            // produce the SAME key, collapse onto ONE runtime descriptor, and a
            // runtime `is`/`as` cannot tell them apart (a memory-unsafe type
            // confusion: the object has the small layout, the cast admits the
            // large layout → OOB heap access). arraySizeValue is the folded
            // compile-time size (TypeRef.hpp; -1 when unfolded, which keeps the
            // conservative collapse for a not-statically-known size). The ':'
            // terminates the size digits so they cannot bleed into the element
            // key that follows.
            out += "A";
            out += (t->arrayOwned ? "o" : "");
            out += std::to_string(t->arraySizeValue);
            out += ':';
            appendDescKey(t->arrayElement, out);
            break;
        case sema::TypeRef::Kind::Function:
            out += "F";
            break;
        default:
            out += "X";
            break;
    }
    if (t->nullable) out += "?";
    out += ';';
}

std::string descIdentityKey(
    const sema::TypeSymbol* ts,
    const std::vector<const sema::TypeRef*>& args) {
    std::string key = "C";
    key += std::to_string(
        reinterpret_cast<std::uintptr_t>(static_cast<const void*>(ts)));
    key += '<';
    for (const sema::TypeRef* a : args) appendDescKey(a, key);
    key += '>';
    return key;
}

// #1947: recursive structural key of one constructed type argument. Mirrors the
// per-argument encoding descIdentityKey applies to a type's arg list, so it
// distinguishes a self-nested instantiation (Wrap<int> vs Wrap<Wrap<int>>) —
// exactly the discrimination the runtime `is`/`as` descriptor honors and the
// monomorphization cache must too.
std::string typeRefIdentityKey(const sema::TypeRef* t) {
    std::string key;
    appendDescKey(t, key);
    return key;
}

const void* typeRefIdentityToken(const sema::TypeRef* rt) {
    if (!rt) return nullptr;
    if (rt->kind == sema::TypeRef::Kind::Named && rt->declaration)
        return static_cast<const void*>(rt->declaration);
    if (rt->kind == sema::TypeRef::Kind::Primitive)
        // Tag primitives into a tiny address range that cannot alias a real
        // TypeSymbol*; +1 so PrimitiveType::None (0) is still non-null.
        return reinterpret_cast<const void*>(
            static_cast<std::uintptr_t>(rt->primitive) + 1);
    return nullptr;
}

// Is ONE type argument concrete enough to key a per-monomorphization descriptor?
// Mirrors typeRefIdentityToken's non-null set (a resolved Named declaration or a
// primitive tag; an unbound generic-parameter placeholder is Named with
// declaration == nullptr → not concrete). #2001 (§2.8.3 rule 4 / §12.7): a FOLDED-size
// inline array (`[N]T`, N known) whose element is itself concrete is ALSO
// distinguishable — appendDescKey now encodes its N (and ownedness), so
// `Box<[3]int>` and `Box<[4]int>` mint DISTINCT descriptors. An UNFOLDED size
// (< 0) stays conservatively non-concrete (its key still collapses).
// #2022 (§12.7 type-test invariance, §2.8.3 rule 4 monomorphization, §17.4 is/as): a
// null-DECLARATION builtin generic (Array<T>, Dictionary<K,V>, Task<T>, … —
// declaration intentionally null per §2.5/§29.3) with NON-EMPTY genericArgs
// that are recursively concrete is ALSO distinguishable: appendDescKey recurses
// into its args (#2013, "U"+headName+"<argkeys>"), so the descriptor keys
// (descIdentityKey) for Wrap<Array<int>> and Wrap<Array<string>> are distinct
// → a per-monomorphization descriptor can be soundly minted. A bare parameter
// placeholder (null-decl + no args) stays non-concrete — it has no arg key and
// would collapse onto a single erased key. The empty-args split mirrors
// refMentionsTypeVariable / typeTestTargetMentionsTypeVariable, which already
// treat a null-decl-no-args Named as a type-variable mention.
bool descTypeArgConcrete(const sema::TypeRef* a) {
    if (!a) return false;
    if (a->kind == sema::TypeRef::Kind::InlineArray)
        return a->arraySizeValue >= 0 && descTypeArgConcrete(a->arrayElement);
    if (a->kind == sema::TypeRef::Kind::Named) {
        // #2184 (§12.7/§2.8.3 rule 4/§17.4/#2069 ruling): a DECLARED-Named head is
        // not, by itself, "concrete" for descriptor-key purposes — the inner
        // genericArgs might still collapse (a function-typed arg, an erased
        // builtin, an unfolded inline-array size). Recurse into the args,
        // matching sema::typeArgRuntimeReified (the strict oracle the #2012
        // collapse guard uses), so the lax oracle here stops admitting
        // `Wrap<Inner<(int)->int>>` / `Wrap<Inner<(string)->string>>` as
        // distinct-concrete when the INNER (int)->int vs (string)->string
        // arg is erased — those two instantiate to a colliding descriptor key
        // and would route a runtime type-test to the wrong class (#2001
        // memory-unsafety class; nested-erased-arg collapse, the issue #2184
        // repro shape). The recursion is the safe direction (falls back to
        // the shared descriptor, no false-positive admission). Per the
        // sema-side split (the strict oracle's #2022 null-decl-with-args
        // rule), a DECLARED head with non-empty genericArgs recurses; a
        // null-decl head with no args (a bare parameter placeholder) stays
        // non-concrete.
        if (a->declaration) {
            for (const sema::TypeRef* g : a->genericArgs)
                if (!descTypeArgConcrete(g)) return false;
            return true;
        }
        if (a->genericArgs.empty()) return false;  // bare param placeholder
        for (const sema::TypeRef* g : a->genericArgs)
            if (!descTypeArgConcrete(g)) return false;
        return true;
    }
    // fix #3714 (§3.2/§8.6, v0.294): the unit type `()` has no generic-argument
    // ambiguity — it is a single concrete type, exactly like a Primitive tag —
    // so it belongs alongside Kind::Primitive here. Without this arm a
    // unit-typed element (e.g. `[3]()`) read as "not concrete", which made
    // `Emitter::inlineArrayBoxable` (the sole caller reachable from a runtime
    // boxing site) refuse to mint a box vtable for `[3]()`; the resulting
    // `Object`-boxed value was never validly vtabled, so any later virtual
    // dispatch on it (`.ToString()`) silently failed to lower and fell into
    // the pre-existing #3079 "argument failed to lower" degrade guard — a
    // loud-by-design warning, but for the wrong reason (a missing arm, not a
    // genuine non-concrete type argument).
    return a->kind == sema::TypeRef::Kind::Primitive ||
           a->kind == sema::TypeRef::Kind::Unit;
}

bool descArgsConcrete(const std::vector<const sema::TypeRef*>& args) {
    for (const sema::TypeRef* a : args)
        if (!descTypeArgConcrete(a)) return false;
    return true;
}

// fix #10561 (§11.1 / §11.2, v0.361): the ITAB-level concreteness predicate.
//
// The runtime erases a FUNCTION type for TYPE IDENTITY (§12.7: a function
// value carries no runtime type test), so `descTypeArgConcrete` — the oracle
// that decides whether a per-monomorphization DESCRIPTOR can be minted —
// refuses a function-typed argument, and `appendDescKey` collapses every
// function-typed argument onto the single key "F;". The PER-INSTANTIATION
// ITAB mechanism needs less: it must tell two instantiations of one generic
// interface APART, and a function type is a STATIC type — `(string) -> int`
// and `(int) -> int` are two instantiations, each met by its own witness
// overload (§11.1 / §11.2).
//
// The rule is therefore the weaker one: the argument must name no type
// PARAMETER. A bare declaration-less placeholder anywhere inside it — a
// function type's parameters and return type included — leaves the itab key
// ambiguous; a concrete type, function-typed or not, does not.
//
// (Mirrors `descTypeArgConcrete`'s shape, but INDEPENDENT of it: the runtime
// type-identity rules — §12.7 / §12.9 / §17.4 and the #2184 alignment with
// `sema::typeArgRuntimeReified` — keep refusing a function-typed argument,
// so no per-monomorphization DESCRIPTOR is minted for one and no `is`/`as`
// target may name one. The itab key is not a type descriptor: it is the
// address the runtime compares to pick an itab.)
static bool itabTypeArgConcrete(const sema::TypeRef* a) {
    if (!a) return false;
    switch (a->kind) {
        case sema::TypeRef::Kind::Named: {
            // A bare parameter placeholder (no declaration, no arguments)
            // names no type — the one shape that cannot be keyed.
            if (!a->declaration && a->genericArgs.empty()) return false;
            for (const sema::TypeRef* g : a->genericArgs)
                if (!itabTypeArgConcrete(g)) return false;
            return true;
        }
        case sema::TypeRef::Kind::Function:
            // §12.7: a function type's identity is its slot types,
            // modifiers and return type — so its parameters and its return
            // type are read, and a type PARAMETER inside one leaves the key
            // ambiguous.
            for (const auto& p : a->funcParams)
                if (!itabTypeArgConcrete(p.type)) return false;
            return itabTypeArgConcrete(a->funcReturn);
        case sema::TypeRef::Kind::InlineArray:
            // The folded size is part of the key (mangleTypeRefForSymbol
            // spells it), so an UNFOLDED size stays ambiguous.
            return a->arraySizeValue >= 0 &&
                   itabTypeArgConcrete(a->arrayElement);
        default:
            // Primitive / Unit: a single concrete type, exactly as for
            // `descTypeArgConcrete`.
            return true;
    }
}

bool ifaceInstArgsConcrete(
        const std::vector<const sema::TypeRef*>& args) {
    for (const sema::TypeRef* a : args)
        if (!itabTypeArgConcrete(a)) return false;
    return true;
}

}  // namespace bezel::codegen::type_identity
