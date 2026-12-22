#pragma once

// Questions about a declaration that its symbol alone answers.

#include "sema/Symbol.hpp"
#include "sema/TypeRef.hpp"

namespace bezel::codegen::symbol_queries {

// The base class of `t`: the first class among its base types, or null.
const sema::TypeSymbol* baseClassOf(const sema::TypeSymbol* t);

// The TypeRef through which `child` names its base `base` (it carries the
// generic arguments); null when none is recorded.
const sema::TypeRef* baseTypeRefOf(const sema::TypeSymbol* child,
                                   const sema::TypeSymbol* base);

// Is `ms` called without a receiver? An operator always is (§25).
bool isStaticMethod(const sema::MethodSymbol* ms);

}  // namespace bezel::codegen::symbol_queries
