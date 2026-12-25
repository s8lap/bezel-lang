#include "codegen/TypeSubstitution.hpp"

#include <utility>
#include <vector>

#include "sema/GenericParams.hpp"

namespace bezel::codegen {

// Every inline site binds the receiver's type arguments before it lowers the
// owner's body, so the answer tells whether the owner's instantiation is the
// active one (#8127, §18.5).
bool TypeSubstitution::bindsParametersOf(const sema::TypeSymbol* ts) const {
    if (!ts) return false;
    for (std::string_view n : sema::genericParamNames(ts)) {
        auto it = active_.semaTypes.find(n);
        if (it == active_.semaTypes.end() || !it->second) return false;
    }
    return true;
}

std::optional<TypeSubstitution::Bindings> TypeSubstitution::instantiationOf(
        const sema::TypeSymbol* ts) const {
    if (!ts) return std::nullopt;
    const std::vector<std::string_view> names = sema::genericParamNames(ts);
    if (names.empty()) return std::nullopt;
    Bindings inst;
    for (std::string_view n : names) {
        auto llvmIt = active_.llvmTypes.find(n);
        auto semaIt = active_.semaTypes.find(n);
        if (llvmIt == active_.llvmTypes.end() || !llvmIt->second ||
            semaIt == active_.semaTypes.end() || !semaIt->second)
            return std::nullopt;
        inst.llvmTypes.emplace(n, llvmIt->second);
        inst.semaTypes.emplace(n, semaIt->second);
    }
    return inst;
}

std::optional<TypeSubstitution::Bindings> TypeSubstitution::withPlaceholders(
        const std::vector<std::string_view>& names, llvm::Type* llvmType,
        const sema::TypeRef* semaType) const {
    std::optional<Bindings> out;
    for (std::string_view n : names) {
        auto bound = active_.semaTypes.find(n);
        if (bound != active_.semaTypes.end() && bound->second) continue;
        if (!out) out = active_;
        out->llvmTypes[n] = llvmType;
        out->semaTypes[n] = semaType;
    }
    return out;
}

TypeSubstitution::Scope::Scope(TypeSubstitution& subst,
                               std::optional<Bindings> bindings)
    : subst_(subst) {
    if (bindings)
        replaced_ = std::exchange(subst_.active_, std::move(*bindings));
}

TypeSubstitution::Scope::~Scope() {
    if (replaced_) subst_.active_ = std::move(*replaced_);
}

}  // namespace bezel::codegen
