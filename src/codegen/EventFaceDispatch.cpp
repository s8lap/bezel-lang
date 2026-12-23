#include "codegen/EventFaceDispatch.hpp"

#include <unordered_set>

#include "codegen/TypeIdentity.hpp"
#include "sema/TypeBoundConformance.hpp"

namespace bezel::codegen::event_face {

namespace {

constexpr std::string_view kFaces[] = {"IEvent", "IAsyncEvent", "ISharedEvent"};

// A global whose address is an itmap key. It is linkonce_odr under a fixed
// name, so every module agrees on it (§2.8.3); its contents are never read.
llvm::GlobalVariable* keyGlobal(llvm::Module& module, const std::string& name) {
    if (llvm::GlobalVariable* gv = module.getNamedGlobal(name)) return gv;
    auto* ptr = llvm::PointerType::getUnqual(module.getContext());
    auto* ty = llvm::ArrayType::get(ptr, 1);
    return new llvm::GlobalVariable(module, ty, /*isConstant=*/true,
                                    llvm::GlobalValue::LinkOnceODRLinkage,
                                    llvm::ConstantAggregateZero::get(ty), name);
}

std::string tableName(const sema::TypeSymbol* ts, std::string_view face,
                      std::size_t index, const std::string& suffix) {
    return "itab$" + type_identity::mangledTypeName(ts) + "$bz$" +
           std::string(face) + "$" + std::to_string(index) + suffix;
}

}  // namespace

bool listsAny(const sema::TypeSymbol* ts) {
    for (std::string_view face : kFaces)
        if (sema::inheritsBuiltinInterface(ts, face)) return true;
    return false;
}

llvm::GlobalVariable* sharedKey(llvm::Module& module, std::string_view head) {
    return keyGlobal(module, "td$bz$" + std::string(head));
}

llvm::GlobalVariable* instanceKey(llvm::Module& module,
                                  const sema::TypeRef* face) {
    if (!face || face->genericArgs.size() != 1 ||
        !type_identity::ifaceInstArgsConcrete({face->genericArgs[0]}))
        return nullptr;
    return keyGlobal(module, "td$bz$" + std::string(face->headName()) + "<" +
                                 type_identity::typeIdentitySpelling(
                                     face->genericArgs[0]) +
                                 ">");
}

void appendItables(llvm::Module& module, sema::SemaContext& ctx,
                   const sema::TypeSymbol* ts,
                   const std::vector<sema::TypeRef*>& args,
                   const std::string& suffix, const BodyOf& bodyOf,
                   std::vector<llvm::Constant*>& itmap) {
    auto* ptr = llvm::PointerType::getUnqual(module.getContext());
    auto* tableTy = llvm::ArrayType::get(ptr, 1);
    for (std::string_view face : kFaces) {
        if (!sema::inheritsBuiltinInterface(ts, face)) continue;
        llvm::GlobalVariable* first = nullptr;
        std::unordered_set<llvm::GlobalVariable*> seen;
        std::size_t index = 0;
        for (const sema::BuiltinIfaceWitness& w :
             sema::builtinIfaceMethodWitnesses(ctx, ts, args, face, "Subscribe",
                                               1)) {
            const std::size_t at = index++;
            llvm::Constant* body = bodyOf(w.method);
            if (!body) continue;  // abstract: no object has this class (§12.5)
            auto* table = new llvm::GlobalVariable(
                module, tableTy, /*isConstant=*/true,
                llvm::GlobalValue::InternalLinkage,
                llvm::ConstantArray::get(tableTy, {body}),
                tableName(ts, face, at, suffix));
            if (!first) first = table;
            llvm::GlobalVariable* key = instanceKey(module, w.listed);
            if (key && seen.insert(key).second) {
                itmap.push_back(key);
                itmap.push_back(table);
            }
        }
        // Reached by a view at another instantiation, which variance allows
        // (§12.9), and where the instantiation is not known.
        if (first) {
            itmap.push_back(sharedKey(module, face));
            itmap.push_back(first);
        }
    }
}

void patchItables(llvm::Module& module, sema::SemaContext& ctx,
                  const sema::TypeSymbol* ts, const BodyOf& bodyOf) {
    for (std::string_view face : kFaces) {
        if (!sema::inheritsBuiltinInterface(ts, face)) continue;
        std::size_t index = 0;
        for (const sema::BuiltinIfaceWitness& w :
             sema::builtinIfaceMethodWitnesses(ctx, ts, {}, face, "Subscribe",
                                               1)) {
            llvm::GlobalVariable* table = module.getNamedGlobal(
                tableName(ts, face, index++, /*suffix=*/""));
            if (!table) continue;
            if (llvm::Constant* body = bodyOf(w.method))
                table->setInitializer(llvm::ConstantArray::get(
                    llvm::cast<llvm::ArrayType>(table->getValueType()),
                    {body}));
        }
    }
}

}  // namespace bezel::codegen::event_face
