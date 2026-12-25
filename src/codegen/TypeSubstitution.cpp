#include "codegen/TypeSubstitution.hpp"

#include <utility>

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
