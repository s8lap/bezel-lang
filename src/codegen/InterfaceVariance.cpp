#include "codegen/InterfaceVariance.hpp"

#include <memory>
#include <string_view>
#include <unordered_set>
#include <utility>

#include "codegen/RuntimeFunctions.hpp"
#include "codegen/TypeIdentity.hpp"
#include "codegen/TypeInstantiator.hpp"
#include "common/BuiltinRegistry.hpp"
#include "llvm/IR/Constants.h"
#include "llvm/IR/DerivedTypes.h"
#include "llvm/IR/Function.h"
#include "llvm/IR/GlobalVariable.h"
#include "llvm/IR/Module.h"
#include "sema/GenericParams.hpp"
#include "sema/SemaContext.hpp"

namespace bezel::codegen {

namespace {

using Kind = sema::TypeRef::Kind;

// These three match `bz_type_rec` and `bz_type_arg` in the runtime.
enum RecordKind : int { kValue = 0, kReference = 1, kObject = 2 };
enum ArgumentMarks : int { kNullable = 1, kOut = 2, kIn = 4 };

constexpr const char* kTypeKey = "bz_itmap_type_key";
constexpr const char* kChoiceKey = "bz_itmap_choice_key";

bool isUserType(const sema::TypeRef* t) {
    return t->kind == Kind::Named && sema::isUserDeclaredTypeSym(t->declaration);
}

// The name of a built-in type. It reaches code generation with no declaration
// or with one the compiler made; both spell the same type.
std::string_view builtinName(const sema::TypeRef* t) {
    return t->declaration ? t->declaration->name : t->headName();
}

// A function type counts as concrete: it has an identity here (§27.1), and
// only that. `Exception` and the like are declared nowhere and take no
// arguments, as a type parameter does, so the reserved names tell them apart.
bool isConcrete(const sema::TypeRef* t) {
    if (!t) return false;
    switch (t->kind) {
        case Kind::Named:
            if (!t->declaration && t->genericArgs.empty() &&
                !t->isResolvedNonTypeParam() &&
                (t->isResolvedTypeParam() ||
                 (!common::isReservedBuiltinTypeName(t->headName()) &&
                  !common::isBuiltinExceptionName(t->headName()))))
                return false;
            if (t->declaration &&
                t->genericArgs.size() != t->declaration->genericParams.size() &&
                isUserType(t))
                return false;
            for (const sema::TypeRef* a : t->genericArgs)
                if (!isConcrete(a)) return false;
            return true;
        case Kind::InlineArray:
            return t->arraySizeValue >= 0 && isConcrete(t->arrayElement);
        case Kind::Function:
            for (const auto& p : t->funcParams)
                if (!isConcrete(p.type)) return false;
            return isConcrete(t->funcReturn);
        case Kind::Primitive:
        case Kind::Unit:
            return true;
        default:
            return false;
    }
}

// A function type is a reference type, but its value and that value as an
// `Object` are different pointers (§8.1), so no variance conversion of the
// two keeps the reference. It converts to itself only.
RecordKind kindOf(const sema::TypeRef* t) {
    if (t->kind == Kind::Primitive) {
        if (t->primitive == sema::PrimitiveType::Object) return kObject;
        return t->primitive == sema::PrimitiveType::String ? kReference : kValue;
    }
    if (t->kind != Kind::Named) return kValue;
    if (isUserType(t))
        return t->declaration->kind == ast::TypeDeclKind::Class ||
                       t->declaration->kind == ast::TypeDeclKind::Interface
                   ? kReference
                   : kValue;
    return common::isNonHeapReservedBuiltin(builtinName(t)) ||
                   sema::isBuiltinValueTypeRef(t)
               ? kValue
               : kReference;
}

// The marker of the i-th parameter of the head of `t` (§12.9).
int varianceOf(const sema::TypeRef* t, std::size_t i) {
    std::string_view v;
    if (t->declaration) {
        if (t->declaration->kind == ast::TypeDeclKind::Interface)
            v = sema::genericParamVariance(t->declaration, i);
    } else {
        v = sema::builtinInterfaceParamVariance(t->headName());
    }
    return v == "out" ? kOut : v == "in" ? kIn : 0;
}

bool isVariantInterface(const sema::TypeRef* t) {
    if (t->kind != Kind::Named) return false;
    for (std::size_t i = 0; i < t->genericArgs.size(); ++i)
        if (varianceOf(t, i)) return true;
    return false;
}

std::string headSpelling(const sema::TypeRef* t) {
    return isUserType(t) ? type_identity::identityTypeName(t->declaration)
                         : "%" + std::string(builtinName(t));
}

// The injective name of a type, its own `?` left out. It differs from
// `typeIdentitySpelling` in that a built-in type has one name whether or not
// the compiler made a declaration for it.
std::string spelling(const sema::TypeRef* t) {
    if (t->kind != Kind::Named) {
        sema::TypeRef bare = *t;
        bare.nullable = false;
        return type_identity::typeIdentitySpelling(&bare);
    }
    std::string s = headSpelling(t);
    if (t->genericArgs.empty()) return s;
    char open = '<';
    for (const sema::TypeRef* a : t->genericArgs) {
        s += open + spelling(a);
        if (a->nullable) s += "?";
        open = ',';
    }
    return s + ">";
}

}  // namespace

llvm::Constant* InterfaceVariance::runtimeKey(const char* name) {
    return ir_.module.getOrInsertGlobal(name, ir_.builder.getInt8Ty());
}

const sema::TypeRef* InterfaceVariance::named(std::string_view builtinName) {
    auto t = std::make_unique<sema::TypeRef>();
    t->kind = Kind::Named;
    t->importedName = builtinName;
    return types_.adopt(std::move(t));
}

const sema::TypeRef* InterfaceVariance::instantiation(
    const sema::TypeSymbol* ts, const std::vector<const sema::TypeRef*>& args) {
    auto t = std::make_unique<sema::TypeRef>();
    t->kind = Kind::Named;
    t->declaration = const_cast<sema::TypeSymbol*>(ts);
    for (const sema::TypeRef* a : args)
        t->genericArgs.push_back(const_cast<sema::TypeRef*>(a));
    return types_.adopt(std::move(t));
}

// A conversion to a built-in collection interface makes a view, another object
// (§29.2), so those are left out: a value reached through the variance would
// not have the representation its new type promises.
std::vector<const sema::TypeRef*> InterfaceVariance::supertypesOf(
    const sema::TypeRef* type) {
    std::vector<const sema::TypeRef*> out;
    std::unordered_set<std::string> seen{spelling(type)};
    auto add = [&](const sema::TypeRef* t) {
        if (t && isConcrete(t) && seen.insert(spelling(t)).second)
            out.push_back(t);
    };
    auto addBasesOf = [&](const sema::TypeRef* t) {
        if (t->kind != Kind::Named) return;
        if (!isUserType(t)) {
            const std::string_view name = builtinName(t);
            if (!common::isBuiltinExceptionName(name)) return;
            if (std::string_view p = common::builtinExceptionParentOf(name);
                !p.empty())
                add(named(p));
            if (common::isBuiltinFailureMarkedException(name))
                add(named("IFailure"));
            return;
        }
        const sema::TypeSymbol* ts = t->declaration;
        std::unordered_map<std::string_view, const sema::TypeRef*> arguments;
        for (std::size_t i = 0; i < ts->genericParams.size(); ++i)
            arguments[sema::genericParamNameAt(ts, i)] = t->genericArgs[i];
        for (std::size_t i = 0; i < ts->baseTypes.size(); ++i) {
            const sema::TypeRef* b =
                i < ts->baseTypeRefs.size() ? ts->baseTypeRefs[i] : nullptr;
            if (b) add(types_.substitute(b, arguments));
        }
        for (const sema::TypeRef* b : sema::nonSymbolBaseRefsOf(ts)) {
            if (!b || b->kind != Kind::Named) continue;
            const std::string_view name = b->headName();
            if (common::isBuiltinExceptionName(name) || name == "TextWriter" ||
                name == "TextReader" || name == "Stream" ||
                name == "IDisposable")
                add(b);
        }
        // Every class conforms to it (§8.7).
        if (ts->kind == ast::TypeDeclKind::Class) add(named("IDisposable"));
    };
    addBasesOf(type);
    // The list ends: §14.6 bounds the closure of a recursive generic.
    for (std::size_t i = 0; i < out.size(); ++i) addBasesOf(out[i]);
    return out;
}

llvm::GlobalVariable* InterfaceVariance::recordOf(const sema::TypeRef* type) {
    const std::string name = "trec$" + spelling(type);
    auto [slot, isNew] = records_.try_emplace(name, nullptr);
    if (!isNew) return slot->second;

    llvm::Type* ptr = ir_.builder.getPtrTy();
    llvm::Type* i64 = ir_.builder.getInt64Ty();
    auto* argType = llvm::StructType::get(ir_.context, {ptr, i64});
    const std::size_t argCount =
        type->kind == Kind::Named ? type->genericArgs.size() : 0;
    auto* argsType = llvm::ArrayType::get(argType, argCount);
    auto* recType = llvm::StructType::get(ir_.context,
                                          {i64, ptr, ptr, ptr, i64, argsType});
    auto* record = new llvm::GlobalVariable(
        ir_.module, recType, /*isConstant=*/true,
        llvm::GlobalValue::LinkOnceODRLinkage, /*Initializer=*/nullptr, name);
    // Before the fields: `class D: ISink<D>` names itself in a supertype.
    slot->second = record;

    auto linkOnce = [&](llvm::Constant* value, const std::string& n) {
        if (auto* gv = ir_.module.getNamedGlobal(n)) return gv;
        return new llvm::GlobalVariable(ir_.module, value->getType(),
                                        /*isConstant=*/true,
                                        llvm::GlobalValue::LinkOnceODRLinkage,
                                        value, n);
    };
    llvm::Constant* null = llvm::Constant::getNullValue(ptr);
    llvm::Constant* head = null;
    llvm::Constant* itabKey = null;
    if (isVariantInterface(type)) {
        head = linkOnce(ir_.builder.getInt8(0), "trechead$" + headSpelling(type));
        if (type->declaration) {
            std::vector<const sema::TypeRef*> args(type->genericArgs.begin(),
                                                   type->genericArgs.end());
            if (auto* key = itabKey_(type->declaration, args)) itabKey = key;
        }
    }
    std::vector<llvm::Constant*> args;
    for (std::size_t i = 0; i < argCount; ++i) {
        const sema::TypeRef* a = type->genericArgs[i];
        args.push_back(llvm::ConstantStruct::get(
            argType, {recordOf(a),
                      llvm::ConstantInt::get(
                          i64, varianceOf(type, i) | (a->nullable ? kNullable : 0))}));
    }
    std::vector<llvm::Constant*> supers;
    for (const sema::TypeRef* s : supertypesOf(type)) supers.push_back(recordOf(s));
    supers.push_back(null);
    auto* supersType = llvm::ArrayType::get(ptr, supers.size());
    llvm::Constant* supersList =
        supers.size() == 1
            ? null
            : linkOnce(llvm::ConstantArray::get(supersType, supers),
                       "trecsup$" + name.substr(5));
    record->setInitializer(llvm::ConstantStruct::get(
        recType, {llvm::ConstantInt::get(i64, kindOf(type)), head, itabKey,
                  supersList, llvm::ConstantInt::get(i64, argCount),
                  llvm::ConstantArray::get(argsType, args)}));
    return record;
}

llvm::GlobalVariable* InterfaceVariance::targetRecord(
    const sema::TypeRef* target) {
    // A built-in interface has no run-time identity to test yet (#4887).
    if (!target || target->kind != Kind::Named || !isUserType(target) ||
        !isConcrete(target))
        return nullptr;
    for (std::size_t i = 0; i < target->genericArgs.size(); ++i)
        if (varianceOf(target, i) && kindOf(target->genericArgs[i]) != kValue)
            return recordOf(target);
    return nullptr;
}

llvm::Value* InterfaceVariance::emitConverts(llvm::Value* object,
                                             llvm::GlobalVariable* record) {
    llvm::IRBuilder<>& b = ir_.builder;
    llvm::Type* ptr = b.getPtrTy();
    return b.CreateICmpNE(
        b.CreateCall(
            runtime_.declare("bz_type_converts", b.getInt32Ty(), {ptr, ptr}),
            {object, record}, "isa.variant"),
        b.getInt32(0));
}

llvm::Value* InterfaceVariance::emitBoxConverts(const sema::TypeRef* valueType,
                                                llvm::GlobalVariable* record) {
    llvm::IRBuilder<>& b = ir_.builder;
    if (!valueType || !isConcrete(valueType)) return b.getInt1(false);
    llvm::Type* ptr = b.getPtrTy();
    return b.CreateICmpNE(
        b.CreateCall(
            runtime_.declare("bz_type_rec_converts", b.getInt32Ty(), {ptr, ptr}),
            {recordOf(valueType), record}, "isa.boxvariant"),
        b.getInt32(0));
}

llvm::Value* InterfaceVariance::emitItabLookup(
    llvm::Value* itmap, llvm::GlobalVariable* instKey, llvm::Value* sharedKey,
    const sema::TypeSymbol* iface,
    const std::vector<const sema::TypeRef*>& args) {
    llvm::IRBuilder<>& b = ir_.builder;
    llvm::Type* ptr = b.getPtrTy();
    if (llvm::GlobalVariable* record = targetRecord(instantiation(iface, args)))
        return b.CreateCall(runtime_.declare("bz_itable_lookup_variant", ptr,
                                             {ptr, ptr, ptr, ptr}),
                            {itmap, instKey, sharedKey, record}, "itab");
    return b.CreateCall(
        runtime_.declare("bz_itable_lookup_inst", ptr, {ptr, ptr, ptr}),
        {itmap, instKey, sharedKey}, "itab");
}

llvm::GlobalVariable* InterfaceVariance::withTypeRecord(
    llvm::GlobalVariable* itmap, const sema::TypeSymbol* ts,
    const std::vector<const sema::TypeRef*>& args) {
    if (!itmap->hasInitializer()) return itmap;
    const sema::TypeRef* self = instantiation(ts, args);
    if (!isConcrete(self)) return itmap;
    // The itab keys of the instantiations of a variant interface start so.
    std::vector<std::string> variantKeys;
    for (const sema::TypeRef* s : supertypesOf(self))
        if (isVariantInterface(s) && s->declaration)
            variantKeys.push_back(
                type_identity::ifaceInstItabKeyName(s->declaration, {}) + "$");
    if (variantKeys.empty()) return itmap;
    auto isVariantKey = [&](llvm::Constant* key) {
        for (const std::string& prefix : variantKeys)
            if (key->getName().starts_with(prefix)) return true;
        return false;
    };

    llvm::GlobalVariable* record = recordOf(self);
    llvm::Constant* typeKey = runtimeKey(kTypeKey);
    llvm::Constant* choiceKey = runtimeKey(kChoiceKey);
    llvm::Constant* old = itmap->getInitializer();
    const unsigned size =
        llvm::cast<llvm::ArrayType>(old->getType())->getNumElements();
    std::vector<llvm::Constant*> pairs;
    bool afterVariantKey = false;
    for (unsigned i = 0; i + 1 < size; i += 2) {
        llvm::Constant* key = old->getAggregateElement(i);
        const bool variantKey = isVariantKey(key);
        // The entry all instantiations share comes last of an interface. A
        // lookup that ends there finds the record right before it.
        if (afterVariantKey && !variantKey) {
            pairs.push_back(choiceKey);
            pairs.push_back(record);
        }
        afterVariantKey = variantKey;
        pairs.push_back(key);
        pairs.push_back(old->getAggregateElement(i + 1));
    }
    pairs.push_back(typeKey);
    pairs.push_back(record);
    pairs.push_back(llvm::Constant::getNullValue(ir_.builder.getPtrTy()));
    auto* type = llvm::ArrayType::get(ir_.builder.getPtrTy(), pairs.size());
    return new llvm::GlobalVariable(
        ir_.module, type, /*isConstant=*/true,
        llvm::GlobalValue::InternalLinkage, llvm::ConstantArray::get(type, pairs),
        itmap->getName().str());
}

}  // namespace bezel::codegen
