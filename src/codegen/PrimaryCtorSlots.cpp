#include "codegen/PrimaryCtorSlots.hpp"

#include <vector>

#include "codegen/LlvmBackend_impl.hpp"
#include "codegen/RefCounting.hpp"
#include "codegen/TypeInstantiator.hpp"

namespace bezel::codegen {

llvm::Value* PrimaryCtorSlots::store(llvm::StructType* objectTy,
                                     llvm::Value* object,
                                     const sema::FieldSymbol* fs,
                                     llvm::Value* v, const ast::Expr* src,
                                     const TypeSubstitution::Bindings& srcScope,
                                     bool outlived) {
    llvm::IRBuilder<>& b = em_.builder_;
    const unsigned slot = em_.fieldIndex_.find(fs)->second;
    const sema::TypeRef* declared = em_.recordMemberTypeResolved(fs);
    const sema::TypeRef* slotTy =
        em_.types_->substitute(declared, em_.subst_.semaTypes());
    // §5.1: the conversion of the argument to the type of the parameter.
    v = em_.convertToDeclaredType(v, declared, src);
    if (src) {
        // §8.6: a value where `Object` or an interface is expected is boxed.
        llvm::Value* outerMint = em_.lastBoxMint_;
        em_.lastBoxMint_ = nullptr;
        {
            TypeSubstitution::Scope scope(em_.subst_, srcScope);
            v = em_.boxForTarget(v, slotTy, src);
        }
        em_.lastBoxMint_ = outerMint;
        // §29.11: the view of a collection at an `IEnumerable<T>` parameter.
        // The object keeps it, so the scope of the argument disposes it only
        // where the object does not outlive that scope.
        std::vector<Emitter::Disposal> kept;
        std::vector<llvm::AllocaInst*> ownedWraps;
        v = em_.wrapEnumerableArg(v, slotTy,
                                  fs->posParam ? fs->posParam->modifier : "",
                                  src, ownedWraps, /*minted=*/nullptr,
                                  outlived ? &kept : nullptr);
        em_.dischargeOwnedArgWraps(ownedWraps);
    }
    v = em_.coerceNumericToType(v, objectTy->getElementType(slot),
                                src && em_.isUnsignedTargetExpr(*src));
    // §37.8: a `string` slot, also one declared `T` at `T := string` (§14.1),
    // has a reference of its own. A new string brings one.
    if (v->getType()->isPointerTy() &&
        (em_.isStringStorageMember(fs) ||
         em_.isTypeParamStringStorageMember(fs)) &&
        !(src && em_.isPlusOneStringProducer(src)))
        em_.refs_->emitStringRetain(v);
    em_.forwardIntoHeapSlot(em_.followManaged(ManagedValue{}, v), src);
    b.CreateStore(v, b.CreateStructGEP(objectTy, object, slot));
    return v;
}

}  // namespace bezel::codegen
