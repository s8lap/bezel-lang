#pragma once

// The instance methods the stdlib declares on the built-in types, as method
// symbols a method reference can name (§27.6).
//
// A built-in type has no declaration in the program, so `cts.Cancel` names no
// MethodSymbol and a reference to it has nothing to be typed or formed from.
// Here the stdlib's own declaration blocks are read by the compiler's parser,
// and each constructed receiver type gets one symbol per declared method with
// the signature the stdlib gives it.

#include <string_view>

#include "sema/SemaContext.hpp"
#include "sema/Symbol.hpp"
#include "sema/TypeRef.hpp"

namespace bezel::sema {

// The methods the type `recv` declares or inherits, as the `members` of a
// symbol made for this one receiver type, or null when `recv` is not a type
// this table knows. A type the program declares has the four members of
// `Object` only (§8.1).
const TypeSymbol* builtinMethods(SemaContext& ctx, const TypeRef* recv);

}  // namespace bezel::sema
