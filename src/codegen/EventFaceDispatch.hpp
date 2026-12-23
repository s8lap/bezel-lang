#pragma once

#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "llvm/IR/Constants.h"
#include "llvm/IR/GlobalVariable.h"
#include "llvm/IR/Module.h"

#include "sema/SemaContext.hpp"
#include "sema/Symbol.hpp"
#include "sema/TypeRef.hpp"

// The dispatch of `Subscribe` on an event face (stdlib §6.5: `IEvent<T>`,
// `IAsyncEvent<T>`, `ISharedEvent<T>`). A value of a face is either a stdlib
// event source or an instance of a user class that lists the face (§11.2), and
// only the object knows which. The faces have no declaration, so they have no
// itable of their own: a class that lists one carries, in its itmap, a one-slot
// itable that holds its `Subscribe`. A stdlib source has the runtime's empty
// itmap, so the lookup finds nothing there.
namespace bezel::codegen::event_face {

// Does `ts` list an event face, itself or through a base (§14.2)?
bool listsAny(const sema::TypeSymbol* ts);

// The itmap key of the face `head` at any instantiation.
llvm::GlobalVariable* sharedKey(llvm::Module& module, std::string_view head);

// The itmap key of the constructed face `face` (`IEvent<int>`), which a class
// that lists the face at several instantiations needs (§11.1). Null when an
// argument is still a type parameter.
llvm::GlobalVariable* instanceKey(llvm::Module& module,
                                  const sema::TypeRef* face);

// The function that runs a class's `Subscribe`, or null when there is none.
using BodyOf = std::function<llvm::Constant*(sema::MethodSymbol*)>;

// Appends the (key, itable) pairs of every event face `ts` at `args` lists to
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

}  // namespace bezel::codegen::event_face
