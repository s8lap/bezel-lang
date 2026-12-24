#pragma once

#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "llvm/IR/Constants.h"
#include "llvm/IR/GlobalVariable.h"
#include "llvm/IR/IRBuilder.h"
#include "llvm/IR/Module.h"

#include "codegen/RuntimeFunctions.hpp"
#include "sema/SemaContext.hpp"
#include "sema/Symbol.hpp"
#include "sema/TypeRef.hpp"

// The dispatch of the built-in interface members that a class answers from its
// itmap (`sema::BuiltinIfaceMember::inItmap`): `Subscribe` of the event faces
// (stdlib §6.5). These interfaces have no declaration, so they have no itable of
// their own: a class that lists one (§11.2) carries, in its itmap, a one-slot
// itable that holds its member. A value of an event face can also be a stdlib
// event source. That has the runtime's empty itmap, so the lookup finds nothing
// there.
namespace bezel::codegen::builtin_face {

// Does `ts` list such an interface, itself or through a base (§14.2)?
bool listsAny(const sema::TypeSymbol* ts);

// Does every object of the type `t` have an itmap that is right for `face`? A
// class or an interface that lists `face` does (§14.2). A record is no object.
bool answers(const sema::TypeRef& t, const sema::TypeRef& face);

// The itable of `face` in the itmap of `obj`, null at run time when `obj` is a
// stdlib event source. `face` is read at the instantiation of the body.
llvm::Value* lookUp(llvm::IRBuilder<>& builder, llvm::Module& module,
                    RuntimeFunctions& runtime, llvm::Value* obj,
                    const sema::TypeRef& face);

// The function that runs a class's member, or null when there is none.
using BodyOf = std::function<llvm::Constant*(sema::MethodSymbol*)>;

// Appends the (key, itable) pairs of every such interface `ts` at `args` lists to
// `itmap`. `suffix` names the tables of one specialization.
void appendItables(llvm::Module& module, sema::SemaContext& ctx,
                   const sema::TypeSymbol* ts,
                   const std::vector<sema::TypeRef*>& args,
                   const std::string& suffix, const BodyOf& bodyOf,
                   std::vector<llvm::Constant*>& itmap);

// Puts the functions `bodyOf` gives into the tables `appendItables` made for
// `ts` with an empty suffix. A null answer keeps the slot.
void patchItables(llvm::Module& module, sema::SemaContext& ctx,
                  const sema::TypeSymbol* ts, const BodyOf& bodyOf);

}  // namespace bezel::codegen::builtin_face
