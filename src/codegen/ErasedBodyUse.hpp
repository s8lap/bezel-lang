#pragma once

// §2.8.3 rule 4 / §14.1 (v0.366): the code generator's side of
// common/ErasedBodyUse.hpp.
//
// The defining module compiles one body for each member of a generic class,
// every type parameter represented as an `int`. When every body is complete,
// `recordUses` establishes for each member what that body needs of the
// instantiation, from two sources:
//
//   * the member's declaration. Every statement, expression and pattern of it
//     is read by a case written for its kind, and a kind without a case makes
//     the record say "unknown" (ErasedBodyUse::Gap). A member of the object
//     that the body uses is read in the same way, and so on: a property with
//     an arrow body is lowered inside the expression that reads it, so only
//     its declaration shows what it does;
//   * the code of the member and of what that code calls or refers to in this
//     module, for the members of the object that it addresses, each with the
//     offset the code uses.
//
// An importer that is about to call the compiled body asks `fit` whether it
// is right for one instantiation. Every such call asks this one question.

#include <string>

#include "llvm/ADT/STLFunctionalExtras.h"
#include "llvm/ADT/SmallVector.h"

#include "common/ErasedBodyUse.hpp"
#include "sema/SemaContext.hpp"

namespace llvm {
class DataLayout;
class Function;
class Module;
class StructType;
}  // namespace llvm

namespace bezel::codegen::erased_body {

// Whether a type is a type parameter that has no binding where it is asked.
using TypeParameterTest = llvm::function_ref<bool(const sema::TypeRef&)>;

// Whether `type`, or a type it is built from, is such a type parameter.
bool namesTypeParameter(const sema::TypeRef* type, TypeParameterTest isParameter);

// For each property and each method without type parameters of its own, of
// each generic class and record of this module, records in `ctx` what its
// compiled body needs (SemaContext::setErasedBodyUse). `erasedLayout` gives
// the layout of a type with no binding for its type parameters, or null;
// `compiledBodies` appends the functions that hold a member's body under no
// binding.
//
// What counts as a use of a type parameter: an expression whose type names
// one, and a type named in the body that does. Five uses of the object do not
// depend on what the parameter is bound to and are read otherwise:
//   * the object as the receiver of a member access, an index or a call
//     (`this.F`, `base.M()`): the member is read instead, as described above;
//   * the object as an argument of a method that is not generic: every member
//     of the object that a slot holds, which is all that the callee can reach
//     through it, is read instead;
//   * the class named to call a static method of its own (`C<T>.M()`): the
//     method is read instead;
//   * a collection of which only `Count` or `Length` is read;
//   * an object of a class or of an interface that is only compared with
//     `null`. A field of the object of the type `T?` that is only compared
//     with `null` is recorded apart (testsNullOfTypeParameter).
// A call through a slot of the object runs what the slot holds. The record
// counts the member that the class itself puts there (the one of that name
// nearest to the class). A class derived from it can put another there, so
// whoever fills a slot for an instantiation asks `fit` about the body that it
// puts there.
void recordUses(
    sema::SemaContext& ctx, llvm::Module& module, TypeParameterTest isParameter,
    llvm::function_ref<llvm::StructType*(const sema::TypeSymbol&)> erasedLayout,
    llvm::function_ref<void(const sema::Symbol&,
                            llvm::SmallVectorImpl<llvm::Function*>&)>
        compiledBodies);

// Whether the defining module's one body of a member is right for an
// instantiation of the member's class.
enum class Fit {
    Fits,
    // The record does not cover the body (ErasedBodyUse::Gap), or there is
    // none. Nothing is known, so the body fits no instantiation.
    Unknown,
    // The body asks what a type parameter is, or uses the static state of the
    // class: it fits no instantiation, not even one at `int`.
    DependsOnTypeIdentity,
    // The body uses a type parameter, or a value of the member's own type or
    // of a parameter's type is represented otherwise than for `int`, and an
    // argument of this instantiation is not `int`.
    UsesTypeParameter,
    // The body addresses a member of the object at an offset that this
    // instantiation does not have it at.
    StorageMoved,
    // The body is right for these arguments, since it uses no value of a type
    // parameter, but a value that crosses the call is represented otherwise
    // than for `int`: a parameter that the body leaves alone. A caller that
    // passes values as the placeholder is passed can call it: a slot of the
    // vtable has the signature that the defining module gave it.
    SignatureDiffers,
};

// `use`: the recorded fact, or null. `argumentsAreInt`: every type argument of
// the class is `int` (a `char` or a `bool` is not: the body formats and
// compares an `int`). That proves the layout and the representation, and
// nothing about a question of type identity. `argumentsAreStoredAsInt`: every
// type argument is stored as an `int` is (`uint`, `char`, an enum), which is
// enough for a body that only moves values. `argumentsAreValues`: every type
// argument is a value type, whose nullable form carries a tag.
// `signatureLikeInt`: the value of the member and each of its parameters are
// represented as for `int`, which the importer reads from the member's
// declaration. `object`: the layout of the class at this instantiation.
Fit fit(const common::ErasedBodyUse* use, bool argumentsAreInt,
        bool argumentsAreStoredAsInt, bool argumentsAreValues,
        bool signatureLikeInt, llvm::StructType* object,
        const llvm::DataLayout& layout);

// §14.1, §2.8.2: whether the body reads a member of the object at an offset
// that the instantiation does not have it at. `here` is the layout of the class
// at the instantiation and `erased` the one the body was compiled for. Only a
// member with one type in both counts: `X: T` before `V: int` moves V at
// `string`. Without a complete record (`use`) every member counts as read.
// False is not a proof that the body is right, as `Fit::Fits` is. The body may
// read the `T`-typed member itself, which it takes for an `int`. The record does
// not list a member that is read elsewhere for the body: in a member called
// through a slot, in a static or a generic method, through the parameter of a
// lambda, or in an object of another generic class at `T`.
bool readsMovedMember(const common::ErasedBodyUse* use,
                      llvm::StructType* here, llvm::StructType* erased,
                      const llvm::DataLayout& layout);

// Why `fit` answered as it did, for a diagnostic: the end of a sentence that
// begins "the defining module compiled it once, for an `int` argument, and".
// `owner`: the name of the member's class.
std::string reason(Fit fit, const common::ErasedBodyUse* use,
                   const std::string& owner);

}  // namespace bezel::codegen::erased_body
