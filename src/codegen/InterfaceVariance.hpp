#pragma once

#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

#include "codegen/IrContext.hpp"
#include "sema/Symbol.hpp"
#include "sema/TypeRef.hpp"

namespace llvm {
class Constant;
class GlobalVariable;
class Value;
}  // namespace llvm

namespace bezel::codegen {

class RuntimeFunctions;
class TypeInstantiator;

// The run-time side of §12.9: does the type of a value convert to an interface
// instantiation? The type tests of §12.7, the patterns of §19.3, the `catch`
// arms of §31.2.1 and the choice of an itab all ask it here.
//
// The descriptor of a class lists the instantiations it conforms to, and no
// list can hold the instantiations those convert to: another module can write
// `is IProducer<Animal>` long after the class was compiled. So a module emits
// a TYPE RECORD, which describes a type instead of a test:
//
//     { kind, head, itabKey, supertypes, argument count,
//       [ { record of the argument, marks } ... ] }
//
// `bz_type_rec` in bezel_runtime_itable.cpp has the layout and the relation.
// A record is linkonce_odr under the injective name of its type, so one type
// has one record in a program, and two arguments are identical exactly where
// their records have one address. It depends on the declarations alone, so
// every module emits the same contents.
//
// The itmap of a class (or of the box of a value type) that conforms to a
// variant interface names the record of that type. A test that needs no
// variance never reads it.
class InterfaceVariance {
public:
    // The itab key of `iface` at `args`, or null (`ifaceInstItabKeyName`).
    using ItabKey = std::function<llvm::GlobalVariable*(
        const sema::TypeSymbol* iface,
        const std::vector<const sema::TypeRef*>& args)>;

    InterfaceVariance(const IrContext& ir, RuntimeFunctions& runtime,
                      TypeInstantiator& types, ItabKey itabKey)
        : ir_(ir), runtime_(runtime), types_(types),
          itabKey_(std::move(itabKey)) {}

    // The record of `target` when another instantiation could convert to it: a
    // user interface with an `in` or `out` parameter at a reference type.
    // Null for every other type; identity then decides the test. `target` has
    // no open type parameter, or the answer is null.
    llvm::GlobalVariable* targetRecord(const sema::TypeRef* target);

    // i1: does the type of `object` convert to the type `record` describes?
    // False at null. `object` has a vtable at word 0, so it is no string.
    llvm::Value* emitConverts(llvm::Value* object,
                              llvm::GlobalVariable* record);

    // i1: the same question about the box of a value of type `valueType`.
    llvm::Value* emitBoxConverts(const sema::TypeRef* valueType,
                                 llvm::GlobalVariable* record);

    // The itab in `itmap` that answers calls on `iface` at `args`: the one of
    // that instantiation, else the one of the first listed instantiation that
    // converts to it, else the one all instantiations share. `instKey` is the
    // key of the instantiation, `sharedKey` that of the interface.
    llvm::Value* emitItabLookup(llvm::Value* itmap,
                                llvm::GlobalVariable* instKey,
                                llvm::Value* sharedKey,
                                const sema::TypeSymbol* iface,
                                const std::vector<const sema::TypeRef*>& args);

    // `itmap` with the record of `self` at `args`, the type whose objects carry
    // it. The same itmap when that type conforms to no variant interface, or
    // when `args` do not make it a type (an erased class body).
    llvm::GlobalVariable* withTypeRecord(
        llvm::GlobalVariable* itmap, const sema::TypeSymbol* self,
        const std::vector<const sema::TypeRef*>& args);

private:
    llvm::GlobalVariable* recordOf(const sema::TypeRef* type);
    // Every type `type` converts to by its declaration, itself not included:
    // base classes and interfaces, at the arguments the base clauses give.
    std::vector<const sema::TypeRef*> supertypesOf(const sema::TypeRef* type);
    const sema::TypeRef* named(std::string_view builtinName);
    const sema::TypeRef* instantiation(
        const sema::TypeSymbol* ts, const std::vector<const sema::TypeRef*>& args);
    llvm::Constant* runtimeKey(const char* name);

    IrContext ir_;
    RuntimeFunctions& runtime_;
    TypeInstantiator& types_;
    ItabKey itabKey_;
    std::unordered_map<std::string, llvm::GlobalVariable*> records_;
};

}  // namespace bezel::codegen
