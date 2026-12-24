#include "codegen/BuiltinFaceDispatch.hpp"

#include <unordered_set>

#include "codegen/TypeIdentity.hpp"
#include "sema/BuiltinIfaceMembers.hpp"
#include "sema/TypeBoundConformance.hpp"

namespace bezel::codegen::builtin_face {

namespace {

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

// The itmap key of the face `head` at any instantiation.
llvm::GlobalVariable* sharedKey(llvm::Module& module, std::string_view head) {
    return keyGlobal(module, "face$bz$" + std::string(head));
}

// The itmap key of the constructed face `face` (`IEvent<int>`), which a class
// that lists the face at several instantiations needs (§11.1). An argument that
// is still a type parameter gives a key that no object has, and the lookup falls
// back to the shared one.
llvm::GlobalVariable* instanceKey(llvm::Module& module,
                                  const sema::TypeRef* face) {
    if (!face || face->genericArgs.size() != 1) return nullptr;
    return keyGlobal(module, "face$bz$" + std::string(face->headName()) + "<" +
                                 type_identity::typeIdentitySpelling(
                                     face->genericArgs[0]) +
                                 ">");
}

}  // namespace

bool listsAny(const sema::TypeSymbol* ts) {
    for (const sema::BuiltinIfaceMember& m : sema::kBuiltinIfaceMembers)
        if (m.inItmap && sema::inheritsBuiltinInterface(ts, m.iface))
            return true;
    return false;
}

bool answers(const sema::TypeRef& t, const sema::TypeRef& face) {
    if (!t.declaration) return true;
    return (t.declaration->kind == ast::TypeDeclKind::Class ||
            t.declaration->kind == ast::TypeDeclKind::Interface) &&
           sema::inheritsBuiltinInterface(t.declaration, face.headName());
}

llvm::Value* lookUp(llvm::IRBuilder<>& builder, llvm::Module& module,
                    RuntimeFunctions& runtime, llvm::Value* obj,
                    const sema::TypeRef& face) {
    auto* ptr = builder.getPtrTy();
    llvm::Value* shared = sharedKey(module, face.headName());
    llvm::Value* instance = instanceKey(module, &face);
    llvm::Value* vptr = builder.CreateLoad(ptr, obj, "face.vptr");
    llvm::Value* itmap = builder.CreateLoad(
        ptr, builder.CreateGEP(ptr, vptr, {builder.getInt32(1)}), "face.itmap");
    return builder.CreateCall(
        runtime.declare("bz_itable_lookup_inst", ptr, {ptr, ptr, ptr}),
        {itmap, instance ? instance : shared, shared}, "face.itab");
}

void appendItables(llvm::Module& module, sema::SemaContext& ctx,
                   const sema::TypeSymbol* ts,
                   const std::vector<sema::TypeRef*>& args,
                   const std::string& suffix, const BodyOf& bodyOf,
                   std::vector<llvm::Constant*>& itmap) {
    auto* ptr = llvm::PointerType::getUnqual(module.getContext());
    auto* tableTy = llvm::ArrayType::get(ptr, 1);
    for (const sema::BuiltinIfaceMember& m : sema::kBuiltinIfaceMembers) {
        if (!m.inItmap || !sema::inheritsBuiltinInterface(ts, m.iface)) continue;
        llvm::GlobalVariable* first = nullptr;
        std::unordered_set<llvm::GlobalVariable*> seen;
        std::size_t index = 0;
        for (const sema::BuiltinIfaceWitness& w :
             sema::builtinIfaceMethodWitnesses(ctx, ts, args, m.iface, m.member,
                                               m.arity)) {
            const std::size_t at = index++;
            llvm::Constant* body = bodyOf(w.method);
            if (!body) continue;  // abstract: no object has this class (§12.5)
            auto* table = new llvm::GlobalVariable(
                module, tableTy, /*isConstant=*/true,
                llvm::GlobalValue::InternalLinkage,
                llvm::ConstantArray::get(tableTy, {body}),
                tableName(ts, m.iface, at, suffix));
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
            itmap.push_back(sharedKey(module, m.iface));
            itmap.push_back(first);
        }
    }
}

void patchItables(llvm::Module& module, sema::SemaContext& ctx,
                  const sema::TypeSymbol* ts, const BodyOf& bodyOf) {
    for (const sema::BuiltinIfaceMember& m : sema::kBuiltinIfaceMembers) {
        if (!m.inItmap || !sema::inheritsBuiltinInterface(ts, m.iface)) continue;
        std::size_t index = 0;
        for (const sema::BuiltinIfaceWitness& w :
             sema::builtinIfaceMethodWitnesses(ctx, ts, {}, m.iface, m.member,
                                               m.arity)) {
            llvm::GlobalVariable* table = module.getNamedGlobal(
                tableName(ts, m.iface, index++, /*suffix=*/""));
            if (!table) continue;
            if (llvm::Constant* body = bodyOf(w.method))
                table->setInitializer(llvm::ConstantArray::get(
                    llvm::cast<llvm::ArrayType>(table->getValueType()),
                    {body}));
        }
    }
}

}  // namespace bezel::codegen::builtin_face
