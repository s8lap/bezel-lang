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
    if (!ts->localPlace.empty()) cls = ts->localPlace + "+" + cls;
    if (ts->localOwner) return mangledTypeName(ts->localOwner) + "#" + cls;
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

// Every delimiter is a character that no identifier, module name or arity can
// contain, and the first character of a node decides its production:
//
//   T      := Node ['?']                    '?' = nullable, postfix
//   Node   := Decl ['<' T {',' T} '>']      a declared Named type
//           | '%' Ident ['<' T {',' T} '>'] a declaration-less builtin head
//           | '%p.' Ident ['.' Arity] ['<' … '>']   a synthesized prelude type
//           | '%' PrimKeyword | '%unit' | '%err' | '%v'
//           | '[' Size ['o'] ']' T          an inline array (o = owned)
//           | '(' [Param {',' Param}] ')=' ['owned:'] '{' T '}'   a function type
//   Param  := [Modifier ':'] T
//
// `Decl` is `mangledTypeName`. The braces around a function's return type keep
// the postfix '?' unambiguous: `(A)={B?}` returns `B?`, and `(A)={B}?` is a
// nullable function returning `B`. A synthesized prelude type (`DayOfWeek`) is
// injected into every module under that module's name, so it is spelled without
// one.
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

// Appends the structural key of `t`. Two types give the same key iff `is` and
// `as` must treat them as one: same declaration, same arguments, same
// nullability. Every nested list is bracketed and every node is terminated, so
// one node's key cannot run into the next.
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
                // A builtin generic (`Array<T>`, `Task<T>`) has no declaration,
                // but its arguments are part of its identity all the same.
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
            // The size and ownedness are part of the type (§12.7). Were they
            // left out, `Box<[3]int>` would pass a cast to `Box<[4]int>` and be
            // read out of bounds. An unfolded size is -1.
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

bool descTypeArgConcrete(const sema::TypeRef* a) {
    if (!a) return false;
    if (a->kind == sema::TypeRef::Kind::InlineArray)
        return a->arraySizeValue >= 0 && descTypeArgConcrete(a->arrayElement);
    if (a->kind == sema::TypeRef::Kind::Named) {
        // A declared head is not enough: an inner argument may still be erased,
        // as in `Wrap<Inner<(int) -> int>>`. This must agree with
        // `sema::typeArgRuntimeReified`.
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
    // The unit type is one concrete type, like a primitive (§3.2, §8.6).
    return a->kind == sema::TypeRef::Kind::Primitive ||
           a->kind == sema::TypeRef::Kind::Unit;
}

bool descArgsConcrete(const std::vector<const sema::TypeRef*>& args) {
    for (const sema::TypeRef* a : args)
        if (!descTypeArgConcrete(a)) return false;
    return true;
}

// The per-argument test of `ifaceInstArgsConcrete`. It has the shape of
// `descTypeArgConcrete` but must stay separate: a runtime type test keeps
// refusing a function-typed argument (§12.7, §12.9, §17.4), while an itab key
// only has to tell two static instantiations apart.
static bool itabTypeArgConcrete(const sema::TypeRef* a) {
    if (!a) return false;
    switch (a->kind) {
        case sema::TypeRef::Kind::Named: {
            // A type parameter names no type.
            if (!a->declaration && a->genericArgs.empty()) return false;
            for (const sema::TypeRef* g : a->genericArgs)
                if (!itabTypeArgConcrete(g)) return false;
            return true;
        }
        case sema::TypeRef::Kind::Function:
            // §12.7: a function type is identified by its slot types, modifiers
            // and return type.
            for (const auto& p : a->funcParams)
                if (!itabTypeArgConcrete(p.type)) return false;
            return itabTypeArgConcrete(a->funcReturn);
        case sema::TypeRef::Kind::InlineArray:
            // The size is part of the key, so it must be known.
            return a->arraySizeValue >= 0 &&
                   itabTypeArgConcrete(a->arrayElement);
        default:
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
