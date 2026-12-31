#pragma once

#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "codegen/IrContext.hpp"

namespace llvm {
class Constant;
class Function;
class FunctionType;
class GlobalVariable;
class StructType;
class Type;
class Value;
}  // namespace llvm

namespace bezel::codegen {

class RefCounting;
class RuntimeFunctions;

// Drives the object that a user class's `GetEnumerator` returns (§29.2).
//
// The declared return is the interface `IEnumerator<T>`, so the object can be
// of any class, one of another module included, and its own `MoveNext` and
// `Current` run. The object names them in its MEMBERS TABLE:
//
//     [0] MoveNext: i1 (ptr)      [1] Current: T (ptr)
//
// An object in iterator format (§29.11: a built-in enumerator, a generator, a
// view) has the two functions at slots 2 and 3 of its vtable, so its members
// table is that part of the vtable. A class instance has a table of its own in
// its itmap, under a key that names the LLVM type of `T`. A caller can thus
// never call a `Current` that returns another type.
//
// The compiler drives it through a view, an object in iterator format that
// calls these members. A `string` that a class's `Current` returns is a new
// reference, and the view releases it.
//
// A class that is a source (§29.1) names its `GetEnumerator` in the same way,
// in its SOURCE TABLE, under one key for every `T`:
//
//     [0] GetEnumerator: ptr (ptr)
//
// A value whose static type does not say which class it is (an interface that
// extends `IEnumerable<T>`, §11.2) is enumerated through it.
class EnumeratorDispatch {
public:
    // `stringLiteral` gives the runtime string for a message.
    EnumeratorDispatch(
        const IrContext& ir, RuntimeFunctions& runtime, RefCounting& refs,
        std::function<llvm::Constant*(const std::string&)> stringLiteral)
        : ir_(ir), runtime_(runtime), refs_(refs),
          stringLiteral_(std::move(stringLiteral)) {}

    // What a source yields.
    struct Element {
        llvm::Type* type = nullptr;
        bool isString = false;
        // fix #6288: called with the value of `Current`, before a place that
        // does not count its strings takes it (`settleAggregateResult`).
        std::function<void(llvm::Value*)> settle;
    };

    // The `GetEnumerator` of a source: a function, or without one the slot of
    // the source's vtable, or with `ofObject` the one in the source table of
    // the object's own class.
    struct Source {
        llvm::Function* function = nullptr;
        unsigned slot = 0;
        bool ofObject = false;
    };

    // A copy of `itmap` with the tables of the class: the members table
    // `{moveNext, current}` when it is an enumerator, and the source table of
    // `source` when it is a source. Either may be null, not both.
    llvm::GlobalVariable* withTables(llvm::GlobalVariable* itmap,
                                     llvm::Function* moveNext,
                                     llvm::Function* current,
                                     const Source* source);
    // The pair that names the `GetEnumerator` of a boxed value (§8.6) in the
    // itmap `name` of its box: the key and the source table. The value is
    // `headerWords` words into the box; `getEnumerator` takes its address (a
    // record, a choice) or the value itself (an enum, §10).
    std::pair<llvm::Constant*, llvm::Constant*> boxedSource(
        const std::string& name, llvm::Function* getEnumerator,
        unsigned headerWords);
    // The same pair for a boxed value that cannot be enumerated yet: its
    // `GetEnumerator` stops the program with `message` and reads nothing of
    // the box.
    std::pair<llvm::Constant*, llvm::Constant*> refusedSource(
        const std::string& name, const std::string& message);

    // Each of these emits code at the builder's position. The caller checks for
    // a pending exception after a call of a user member.

    llvm::Value* emitGetEnumerator(const Source& source, llvm::Value* object);

    // The `IEnumerable<T>` view of `object` (§5.1): a new object in iterator
    // format. Its `GetEnumerator` (slot 4) calls the source's and gives a view
    // around that enumerator. `enumerator` is the one this view itself drives,
    // or null when it is only asked for enumerators. Its `Dispose` disposes
    // `enumerator`, and `object` too with `ownsObject`.
    llvm::Value* emitView(const Source& source, const Element& element,
                          llvm::Value* object, llvm::Value* enumerator,
                          bool ownsObject);
    // The members of a view. The element is a borrow, and a `string` that
    // `Current` built lives until the next `Current` or `Dispose`.
    llvm::Value* emitViewMoveNext(llvm::Value* view);
    llvm::Value* emitViewCurrent(llvm::Value* view, const Element& element);

    // Is `object` in iterator format? The one definition of this test (#6381):
    // slot 0 of its vtable is the vtable itself, where a class vtable has the
    // type descriptor. The caller guards against null.
    static llvm::Value* emitHasIteratorFormat(llvm::IRBuilder<>& b,
                                              llvm::Value* object,
                                              const char* name = "");

    // `i1 (ptr vtable)`: is it the vtable of a view? The source object is
    // field 2 of a view (§8.5: `ToString` of the view is that of the source).
    static llvm::Function* viewVtablePredicate(llvm::Module& module);

private:
    llvm::Constant* itmapKey(llvm::Type* element);
    llvm::Constant* sourceKey();
    llvm::GlobalVariable* table(const std::string& name,
                                const std::vector<llvm::Constant*>& elements);
    llvm::Function* membersFunction();
    // `ptr (ptr object)`: the `GetEnumerator` that `source` names.
    llvm::Function* getEnumeratorFunction(const Source& source);
    llvm::StructType* viewType();
    llvm::GlobalVariable* viewVtable(const Source& source,
                                     const Element& element);
    llvm::Value* emitNewView(llvm::Value* vtable, llvm::Value* object,
                             llvm::Value* enumerator, llvm::Value* members,
                             llvm::Value* ownsObject);
    void defineViewDispose(llvm::Function* f, const Element& element);
    void defineViewMoveNext(llvm::Function* f);
    void defineViewCurrent(llvm::Function* f, const Element& element);
    void defineViewGetEnumerator(llvm::Function* f, const Source& source,
                                 const Element& element);

    llvm::Value* loadSlot(llvm::Value* table, unsigned slot);
    llvm::Value* emitIteratorMembers(llvm::Value* enumerator);
    // Stops the program when `enumerator` has no table for this element type.
    llvm::Value* emitMembers(llvm::Value* enumerator, const Element& element);
    llvm::Value* emitMoveNext(llvm::Value* members, llvm::Value* enumerator);
    // `held` is the address of the reference that keeps a `string` element
    // alive until the next call.
    llvm::Value* emitCurrent(llvm::Value* members, llvm::Value* enumerator,
                             const Element& element, llvm::Value* held);
    void emitDisposeAndFree(llvm::Value* object);
    void callVoid(llvm::Value* function, llvm::Value* object);

    IrContext ir_;
    RuntimeFunctions& runtime_;
    RefCounting& refs_;
    std::function<llvm::Constant*(const std::string&)> stringLiteral_;
};

// How to enumerate an instance of a user class.
struct UserEnumerable {
    EnumeratorDispatch::Source source;
    EnumeratorDispatch::Element element;
};

}  // namespace bezel::codegen
