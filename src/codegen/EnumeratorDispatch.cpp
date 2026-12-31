#include "codegen/EnumeratorDispatch.hpp"

#include <vector>

#include "codegen/LlvmBackend_ManagedValue.hpp"
#include "codegen/RefCounting.hpp"
#include "codegen/RuntimeFunctions.hpp"
#include "llvm/IR/Constants.h"
#include "llvm/IR/DerivedTypes.h"
#include "llvm/IR/Function.h"
#include "llvm/IR/GlobalVariable.h"
#include "llvm/IR/Module.h"

namespace bezel::codegen {

namespace {

constexpr const char* kItmapKeyPrefix = "td$bz$IEnumerator$";
constexpr const char* kSourceKey = "td$bz$IEnumerable";

// The slots of a vtable in iterator format (§29.11). Slot 0 is the vtable
// itself, where a class vtable has the type descriptor.
constexpr unsigned kIteratorDispose = 1;
constexpr unsigned kIteratorMoveNext = 2;
constexpr unsigned kIteratorCurrent = 3;
constexpr unsigned kIteratorSlots = 5;

// The slots of a class vtable.
constexpr unsigned kClassItmap = 1;
constexpr unsigned kClassDispose = 2;

// The slots of a members table.
constexpr unsigned kMembersMoveNext = 0;
constexpr unsigned kMembersCurrent = 1;

// The slot of a source table.
constexpr unsigned kSourceGetEnumerator = 0;

// The fields of a view.
constexpr unsigned kViewVtable = 0;
constexpr unsigned kViewEnumerator = 1;
constexpr unsigned kViewObject = 2;
constexpr unsigned kViewOwnsObject = 3;
constexpr unsigned kViewHeld = 4;
constexpr unsigned kViewMembers = 5;

// A name for the representation of `t`: equal for two types that are passed and
// returned alike, in every module.
std::string representationName(llvm::Type* t) {
    if (auto* s = llvm::dyn_cast<llvm::StructType>(t)) {
        std::string name = "{";
        for (llvm::Type* e : s->elements()) name += representationName(e) + ",";
        return name + "}";
    }
    if (auto* a = llvm::dyn_cast<llvm::ArrayType>(t))
        return "[" + std::to_string(a->getNumElements()) + "x" +
               representationName(a->getElementType()) + "]";
    if (t->isIntegerTy()) return "i" + std::to_string(t->getIntegerBitWidth());
    if (t->isFloatTy()) return "f32";
    if (t->isDoubleTy()) return "f64";
    if (t->isPointerTy()) return "ptr";
    return "type" + std::to_string(t->getTypeID());
}

}  // namespace

// ---------------------------------------------------------------------------
// The members table and the source table
// ---------------------------------------------------------------------------

namespace {

// Only its address counts, and that is one per process (§2.8.4 rule 5).
llvm::Constant* itmapKeyNamed(llvm::Module& module, const std::string& name) {
    if (auto* key = module.getNamedGlobal(name)) return key;
    llvm::Type* ptr = llvm::PointerType::get(module.getContext(), 0);
    return new llvm::GlobalVariable(
        module, ptr, /*isConstant=*/true,
        llvm::GlobalValue::LinkOnceODRLinkage,
        llvm::Constant::getNullValue(ptr), name);
}

}  // namespace

llvm::Constant* EnumeratorDispatch::itmapKey(llvm::Type* element) {
    return itmapKeyNamed(ir_.module,
                         kItmapKeyPrefix + representationName(element));
}

// One key for every `T`: a class has one `GetEnumerator` (§11.3), and the
// members table of the enumerator it returns names the element.
llvm::Constant* EnumeratorDispatch::sourceKey() {
    return itmapKeyNamed(ir_.module, kSourceKey);
}

llvm::GlobalVariable* EnumeratorDispatch::table(
    const std::string& name, const std::vector<llvm::Constant*>& elements) {
    auto* type = llvm::ArrayType::get(ir_.builder.getPtrTy(), elements.size());
    return new llvm::GlobalVariable(
        ir_.module, type, /*isConstant=*/true,
        llvm::GlobalValue::InternalLinkage,
        llvm::ConstantArray::get(type, elements), name);
}

llvm::GlobalVariable* EnumeratorDispatch::withTables(
    llvm::GlobalVariable* itmap, llvm::Function* moveNext,
    llvm::Function* current, const Source* source) {
    llvm::PointerType* ptr = ir_.builder.getPtrTy();
    const std::string base = itmap->getName().str();

    // An itmap is a list of (key, itab) pairs that ends with a null.
    std::vector<llvm::Constant*> pairs;
    if (current)
        pairs = {itmapKey(current->getReturnType()),
                 table(base + "$enumerator", {moveNext, current})};
    if (source) {
        pairs.push_back(sourceKey());
        pairs.push_back(
            table(base + "$source", {getEnumeratorFunction(*source)}));
    }
    llvm::Constant* old = itmap->getInitializer();
    const unsigned size =
        llvm::cast<llvm::ArrayType>(old->getType())->getNumElements();
    for (unsigned i = 0; i + 1 < size; i += 2) {
        llvm::Constant* key = old->getAggregateElement(i);
        // The erased template's table does not fit an instantiation (§14.2).
        if (current && key->getName().starts_with(kItmapKeyPrefix)) continue;
        if (source && key->getName() == kSourceKey) continue;
        pairs.push_back(key);
        pairs.push_back(old->getAggregateElement(i + 1));
    }
    pairs.push_back(llvm::ConstantPointerNull::get(ptr));
    return table(base, pairs);
}

std::pair<llvm::Constant*, llvm::Constant*> EnumeratorDispatch::boxedSource(
    const std::string& name, llvm::Function* getEnumerator,
    unsigned headerWords) {
    llvm::IRBuilder<>& b = ir_.builder;
    llvm::IRBuilderBase::InsertPointGuard guard(b);
    llvm::Type* ptr = b.getPtrTy();
    auto* ofBox = llvm::Function::Create(
        llvm::FunctionType::get(ptr, {ptr}, false),
        llvm::Function::InternalLinkage, name + "$getenumerator", ir_.module);
    b.SetInsertPoint(llvm::BasicBlock::Create(ir_.context, "entry", ofBox));
    // A record's or a choice's member takes the address of the value; an
    // enum's takes the value itself (§10).
    llvm::Value* self = b.CreateConstGEP1_32(ptr, ofBox->getArg(0), headerWords);
    llvm::Type* selfType = getEnumerator->getFunctionType()->getParamType(0);
    if (!selfType->isPointerTy()) self = b.CreateLoad(selfType, self, "box.value");
    b.CreateRet(b.CreateCall(getEnumerator, {self}, "enum.get"));
    return {sourceKey(), table(name + "$source", {ofBox})};
}

std::pair<llvm::Constant*, llvm::Constant*> EnumeratorDispatch::refusedSource(
    const std::string& name, const std::string& message) {
    llvm::IRBuilder<>& b = ir_.builder;
    llvm::IRBuilderBase::InsertPointGuard guard(b);
    llvm::Type* ptr = b.getPtrTy();
    auto* stop = llvm::Function::Create(
        llvm::FunctionType::get(ptr, {ptr}, false),
        llvm::Function::InternalLinkage, name + "$getenumerator", ir_.module);
    b.SetInsertPoint(llvm::BasicBlock::Create(ir_.context, "entry", stop));
    b.CreateCall(runtime_.declare("bz_debug_assert_fail", b.getVoidTy(), {ptr}),
                 {stringLiteral_(message)});
    b.CreateUnreachable();
    return {sourceKey(), table(name + "$source", {stop})};
}

llvm::Value* EnumeratorDispatch::loadSlot(llvm::Value* table, unsigned slot) {
    llvm::IRBuilder<>& b = ir_.builder;
    return b.CreateLoad(b.getPtrTy(),
                        b.CreateConstGEP1_32(b.getPtrTy(), table, slot));
}

llvm::Value* EnumeratorDispatch::emitHasIteratorFormat(llvm::IRBuilder<>& b,
                                                       llvm::Value* object,
                                                       const char* name) {
    llvm::Value* vtable = b.CreateLoad(b.getPtrTy(), object);
    llvm::Value* slot0 = b.CreateLoad(b.getPtrTy(), vtable);
    return b.CreateICmpEQ(slot0, vtable, name);
}

// The members table of an enumerator in iterator format; null for a class
// instance.
llvm::Value* EnumeratorDispatch::emitIteratorMembers(llvm::Value* enumerator) {
    llvm::IRBuilder<>& b = ir_.builder;
    llvm::Value* iteratorFormat = emitHasIteratorFormat(b, enumerator);
    llvm::Value* vtable = b.CreateLoad(b.getPtrTy(), enumerator);
    return b.CreateSelect(
        iteratorFormat,
        b.CreateConstGEP1_32(b.getPtrTy(), vtable, kIteratorMoveNext),
        llvm::ConstantPointerNull::get(b.getPtrTy()));
}

// `ptr (ptr enumerator, ptr key)`
llvm::Function* EnumeratorDispatch::membersFunction() {
    static constexpr const char* kName = "bz$enumerator$members";
    if (auto* f = ir_.module.getFunction(kName)) return f;
    llvm::IRBuilder<>& b = ir_.builder;
    llvm::IRBuilderBase::InsertPointGuard guard(b);
    llvm::Type* ptr = b.getPtrTy();
    auto* f = llvm::Function::Create(
        llvm::FunctionType::get(ptr, {ptr, ptr}, false),
        llvm::Function::InternalLinkage, kName, ir_.module);
    auto block = [&](const char* name) {
        return llvm::BasicBlock::Create(ir_.context, name, f);
    };
    auto* entry = block("entry");
    auto* iterator = block("iterator");
    auto* instance = block("instance");
    auto* found = block("found");
    auto* none = block("none");

    b.SetInsertPoint(entry);
    llvm::Value* own = emitIteratorMembers(f->getArg(0));
    b.CreateCondBr(b.CreateIsNotNull(own), iterator, instance);
    b.SetInsertPoint(iterator);
    b.CreateRet(own);

    b.SetInsertPoint(instance);
    llvm::Value* itmap = loadSlot(b.CreateLoad(ptr, f->getArg(0)), kClassItmap);
    llvm::Value* itab =
        b.CreateCall(runtime_.declare("bz_itable_lookup", ptr, {ptr, ptr}),
                     {itmap, f->getArg(1)});
    b.CreateCondBr(b.CreateIsNotNull(itab), found, none);
    b.SetInsertPoint(found);
    b.CreateRet(itab);

    b.SetInsertPoint(none);
    b.CreateCall(
        runtime_.declare("bz_debug_assert_fail", b.getVoidTy(), {ptr}),
        {stringLiteral_("the enumerator that GetEnumerator returned has no "
                        "MoveNext and Current for the element type of this "
                        "IEnumerable<T> (spec 29.2)")});
    b.CreateUnreachable();
    return f;
}

llvm::Value* EnumeratorDispatch::emitMembers(llvm::Value* enumerator,
                                             const Element& element) {
    return ir_.builder.CreateCall(membersFunction(),
                                  {enumerator, itmapKey(element.type)},
                                  "enum.members");
}

llvm::Value* EnumeratorDispatch::emitMoveNext(llvm::Value* members,
                                              llvm::Value* enumerator) {
    llvm::IRBuilder<>& b = ir_.builder;
    return b.CreateCall(
        llvm::FunctionType::get(b.getInt1Ty(), {b.getPtrTy()}, false),
        loadSlot(members, kMembersMoveNext), {enumerator}, "enum.moved");
}

llvm::Value* EnumeratorDispatch::emitCurrent(llvm::Value* members,
                                             llvm::Value* enumerator,
                                             const Element& element,
                                             llvm::Value* held) {
    llvm::IRBuilder<>& b = ir_.builder;
    llvm::Value* current = b.CreateCall(
        llvm::FunctionType::get(element.type, {b.getPtrTy()}, false),
        loadSlot(members, kMembersCurrent), {enumerator}, "enum.current");
    if (element.isString) {
        // The iterator format lends its element.
        llvm::Value* lent =
            b.CreateICmpEQ(members, emitIteratorMembers(enumerator));
        llvm::Value* previous = b.CreateLoad(b.getPtrTy(), held);
        b.CreateStore(
            b.CreateSelect(lent, llvm::ConstantPointerNull::get(b.getPtrTy()),
                           current),
            held);
        refs_.emitReleaseValue(previous, RcKind::String, nullptr, {});
    }
    if (element.settle) element.settle(current);
    return current;
}

llvm::Value* EnumeratorDispatch::emitGetEnumerator(const Source& source,
                                                   llvm::Value* object) {
    llvm::IRBuilder<>& b = ir_.builder;
    if (source.function)
        return b.CreateCall(source.function, {object}, "enum.get");
    if (source.ofObject)
        return b.CreateCall(getEnumeratorFunction(source), {object},
                            "enum.get");
    return b.CreateCall(
        llvm::FunctionType::get(b.getPtrTy(), {b.getPtrTy()}, false),
        loadSlot(b.CreateLoad(b.getPtrTy(), object), source.slot), {object},
        "enum.get");
}

// A function of the source is the function itself. The two others are one
// function for every class: the call through the vtable slot, and the call
// through the source table of the object's class.
llvm::Function* EnumeratorDispatch::getEnumeratorFunction(const Source& source) {
    if (source.function) return source.function;
    const std::string name =
        source.ofObject ? std::string("bz$enumerable$getenumerator")
                        : "bz$enumerable$slot" + std::to_string(source.slot);
    if (auto* f = ir_.module.getFunction(name)) return f;
    llvm::IRBuilder<>& b = ir_.builder;
    llvm::IRBuilderBase::InsertPointGuard guard(b);
    llvm::Type* ptr = b.getPtrTy();
    auto* type = llvm::FunctionType::get(ptr, {ptr}, false);
    auto* f = llvm::Function::Create(type, llvm::Function::InternalLinkage,
                                     name, ir_.module);
    auto block = [&](const char* blockName) {
        return llvm::BasicBlock::Create(ir_.context, blockName, f);
    };
    llvm::Value* object = f->getArg(0);
    b.SetInsertPoint(block("entry"));
    if (!source.ofObject) {
        b.CreateRet(emitGetEnumerator(source, object));
        return f;
    }
    auto* found = block("found");
    auto* none = block("none");
    llvm::Value* itmap = loadSlot(b.CreateLoad(ptr, object), kClassItmap);
    llvm::Value* table =
        b.CreateCall(runtime_.declare("bz_itable_lookup", ptr, {ptr, ptr}),
                     {itmap, sourceKey()});
    b.CreateCondBr(b.CreateIsNotNull(table), found, none);
    b.SetInsertPoint(found);
    b.CreateRet(b.CreateCall(type, loadSlot(table, kSourceGetEnumerator),
                             {object}, "enum.get"));

    b.SetInsertPoint(none);
    b.CreateCall(
        runtime_.declare("bz_debug_assert_fail", b.getVoidTy(), {ptr}),
        {stringLiteral_("the type of this object does not name its "
                        "GetEnumerator for a value of an interface that "
                        "extends IEnumerable<T> (spec 29.2)")});
    b.CreateUnreachable();
    return f;
}

// ---------------------------------------------------------------------------
// The view
// ---------------------------------------------------------------------------

llvm::StructType* EnumeratorDispatch::viewType() {
    static constexpr const char* kName = "userenumenum";
    if (auto* t = llvm::StructType::getTypeByName(ir_.context, kName)) return t;
    llvm::Type* ptr = ir_.builder.getPtrTy();
    return llvm::StructType::create(
        ir_.context, {ptr, ptr, ptr, ir_.builder.getInt1Ty(), ptr, ptr}, kName);
}

llvm::Function* EnumeratorDispatch::viewVtablePredicate(llvm::Module& module) {
    static constexpr const char* kName = "bz$userenumenum$isview";
    if (auto* f = module.getFunction(kName)) return f;
    llvm::LLVMContext& c = module.getContext();
    auto* f = llvm::Function::Create(
        llvm::FunctionType::get(llvm::Type::getInt1Ty(c),
                                {llvm::PointerType::get(c, 0)}, false),
        llvm::Function::InternalLinkage, kName, module);
    llvm::ReturnInst::Create(c, llvm::ConstantInt::getFalse(c),
                             llvm::BasicBlock::Create(c, "none", f));
    return f;
}

// The family of functions depends on how `GetEnumerator` is called and on the
// element, and on nothing else, so these make the name.
llvm::GlobalVariable* EnumeratorDispatch::viewVtable(const Source& source,
                                                     const Element& element) {
    const std::string family =
        "bz$userenumenum$" +
        (source.function ? source.function->getName().str()
         : source.ofObject ? std::string("object")
                           : "slot" + std::to_string(source.slot)) +
        "$" + (element.isString ? "string" : representationName(element.type)) +
        "$";
    if (auto* v = ir_.module.getNamedGlobal(family + "vtable")) return v;

    llvm::IRBuilder<>& b = ir_.builder;
    llvm::IRBuilderBase::InsertPointGuard guard(b);
    llvm::Type* ptr = b.getPtrTy();
    auto method = [&](const char* name, llvm::Type* result) {
        auto* f = llvm::Function::Create(
            llvm::FunctionType::get(result, {ptr}, false),
            llvm::Function::InternalLinkage, family + name, ir_.module);
        b.SetInsertPoint(llvm::BasicBlock::Create(ir_.context, "entry", f));
        return f;
    };
    auto* dispose = method("Dispose", b.getVoidTy());
    defineViewDispose(dispose, element);
    auto* moveNext = method("MoveNext", b.getInt1Ty());
    defineViewMoveNext(moveNext);
    auto* current = method("Current", element.type);
    defineViewCurrent(current, element);
    auto* getEnumerator = method("GetEnumerator", ptr);
    defineViewGetEnumerator(getEnumerator, source, element);

    auto* type = llvm::ArrayType::get(ptr, kIteratorSlots);
    auto* vtable = new llvm::GlobalVariable(
        ir_.module, type, /*isConstant=*/true,
        llvm::GlobalValue::InternalLinkage, nullptr, family + "vtable");
    vtable->setInitializer(llvm::ConstantArray::get(
        type, {vtable, dispose, moveNext, current, getEnumerator}));

    // Add `vtable` to the predicate, as a test before the ones it has.
    llvm::Function* isView = viewVtablePredicate(ir_.module);
    llvm::BasicBlock* rest = &isView->getEntryBlock();
    auto* test = llvm::BasicBlock::Create(ir_.context, "is", isView, rest);
    auto* yes = llvm::BasicBlock::Create(ir_.context, "yes", isView, rest);
    b.SetInsertPoint(test);
    b.CreateCondBr(b.CreateICmpEQ(isView->getArg(0), vtable), yes, rest);
    b.SetInsertPoint(yes);
    b.CreateRet(b.getTrue());
    return vtable;
}

llvm::Value* EnumeratorDispatch::emitNewView(llvm::Value* vtable,
                                             llvm::Value* object,
                                             llvm::Value* enumerator,
                                             llvm::Value* members,
                                             llvm::Value* ownsObject) {
    llvm::IRBuilder<>& b = ir_.builder;
    llvm::StructType* type = viewType();
    llvm::Value* view = b.CreateCall(
        runtime_.declare("calloc", b.getPtrTy(), {b.getInt64Ty(), b.getInt64Ty()}),
        {b.getInt64(1), b.getInt64(ir_.dataLayout.getTypeAllocSize(type))},
        "userenumenum");
    auto store = [&](llvm::Value* v, unsigned field) {
        b.CreateStore(v, b.CreateStructGEP(type, view, field));
    };
    store(vtable, kViewVtable);
    store(enumerator, kViewEnumerator);
    store(object, kViewObject);
    store(ownsObject, kViewOwnsObject);
    store(members, kViewMembers);
    return view;
}

llvm::Value* EnumeratorDispatch::emitView(const Source& source,
                                          const Element& element,
                                          llvm::Value* object,
                                          llvm::Value* enumerator,
                                          bool ownsObject) {
    llvm::IRBuilder<>& b = ir_.builder;
    llvm::Value* null = llvm::ConstantPointerNull::get(b.getPtrTy());
    return emitNewView(
        viewVtable(source, element), object, enumerator ? enumerator : null,
        enumerator ? emitMembers(enumerator, element) : null,
        b.getInt1(ownsObject));
}

llvm::Value* EnumeratorDispatch::emitViewMoveNext(llvm::Value* view) {
    llvm::IRBuilder<>& b = ir_.builder;
    return b.CreateCall(
        llvm::FunctionType::get(b.getInt1Ty(), {b.getPtrTy()}, false),
        loadSlot(b.CreateLoad(b.getPtrTy(), view), kIteratorMoveNext), {view},
        "enum.moved");
}

llvm::Value* EnumeratorDispatch::emitViewCurrent(llvm::Value* view,
                                                 const Element& element) {
    llvm::IRBuilder<>& b = ir_.builder;
    return b.CreateCall(
        llvm::FunctionType::get(element.type, {b.getPtrTy()}, false),
        loadSlot(b.CreateLoad(b.getPtrTy(), view), kIteratorCurrent), {view},
        "enum.current");
}

void EnumeratorDispatch::callVoid(llvm::Value* function, llvm::Value* object) {
    llvm::IRBuilder<>& b = ir_.builder;
    b.CreateCall(llvm::FunctionType::get(b.getVoidTy(), {b.getPtrTy()}, false),
                 function, {object});
}

// `object` is a class instance.
void EnumeratorDispatch::emitDisposeAndFree(llvm::Value* object) {
    llvm::IRBuilder<>& b = ir_.builder;
    callVoid(loadSlot(b.CreateLoad(b.getPtrTy(), object), kClassDispose), object);
    callVoid(runtime_.declare("free", b.getVoidTy(), {b.getPtrTy()}), object);
}

void EnumeratorDispatch::defineViewDispose(llvm::Function* f,
                                         const Element& element) {
    llvm::IRBuilder<>& b = ir_.builder;
    llvm::StructType* type = viewType();
    llvm::Value* self = f->getArg(0);
    auto load = [&](llvm::Type* t, unsigned field) {
        return b.CreateLoad(t, b.CreateStructGEP(type, self, field));
    };
    auto block = [&](const char* name) {
        return llvm::BasicBlock::Create(ir_.context, name, f);
    };
    auto* some = block("enumerator");
    auto* iterator = block("enumerator.iterator");
    auto* instance = block("enumerator.instance");
    auto* source = block("source");
    auto* disposeSource = block("source.owned");
    auto* end = block("end");

    llvm::Value* enumerator = load(b.getPtrTy(), kViewEnumerator);
    llvm::Value* object = load(b.getPtrTy(), kViewObject);
    // A source that is its own enumerator (§29.1) belongs to the source's owner,
    // which may have disposed it already: it is not read here.
    b.CreateCondBr(b.CreateAnd(b.CreateIsNotNull(enumerator),
                               b.CreateICmpNE(enumerator, object)),
                   some, source);

    b.SetInsertPoint(some);
    b.CreateCondBr(b.CreateIsNotNull(emitIteratorMembers(enumerator)), iterator,
                   instance);
    // `Dispose` of the iterator format frees the object.
    b.SetInsertPoint(iterator);
    callVoid(loadSlot(b.CreateLoad(b.getPtrTy(), enumerator), kIteratorDispose),
             enumerator);
    b.CreateBr(source);
    b.SetInsertPoint(instance);
    emitDisposeAndFree(enumerator);
    b.CreateBr(source);

    b.SetInsertPoint(source);
    b.CreateCondBr(load(b.getInt1Ty(), kViewOwnsObject), disposeSource, end);
    b.SetInsertPoint(disposeSource);
    emitDisposeAndFree(object);
    b.CreateBr(end);

    b.SetInsertPoint(end);
    if (element.isString)
        refs_.emitReleaseValue(load(b.getPtrTy(), kViewHeld), RcKind::String,
                               nullptr, {});
    callVoid(runtime_.declare("free", b.getVoidTy(), {b.getPtrTy()}), self);
    b.CreateRetVoid();
}

void EnumeratorDispatch::defineViewMoveNext(llvm::Function* f) {
    llvm::IRBuilder<>& b = ir_.builder;
    auto load = [&](unsigned field) {
        return b.CreateLoad(b.getPtrTy(),
                            b.CreateStructGEP(viewType(), f->getArg(0), field));
    };
    b.CreateRet(emitMoveNext(load(kViewMembers), load(kViewEnumerator)));
}

void EnumeratorDispatch::defineViewCurrent(llvm::Function* f,
                                         const Element& element) {
    llvm::IRBuilder<>& b = ir_.builder;
    auto field = [&](unsigned i) {
        return b.CreateStructGEP(viewType(), f->getArg(0), i);
    };
    b.CreateRet(emitCurrent(b.CreateLoad(b.getPtrTy(), field(kViewMembers)),
                            b.CreateLoad(b.getPtrTy(), field(kViewEnumerator)),
                            element, field(kViewHeld)));
}

// Each call gives an enumerator of its own (§29.11). It does not own the
// source: the owner of this view does, or the view itself.
void EnumeratorDispatch::defineViewGetEnumerator(llvm::Function* f,
                                               const Source& source,
                                               const Element& element) {
    llvm::IRBuilder<>& b = ir_.builder;
    llvm::Value* self = f->getArg(0);
    llvm::Value* object = b.CreateLoad(
        b.getPtrTy(), b.CreateStructGEP(viewType(), self, kViewObject));
    llvm::Value* enumerator = emitGetEnumerator(source, object);
    // The caller sees the pending exception when `GetEnumerator` throws.
    auto* raised = llvm::BasicBlock::Create(ir_.context, "raised", f);
    auto* ok = llvm::BasicBlock::Create(ir_.context, "ok", f);
    llvm::Value* pending = b.CreateLoad(
        b.getPtrTy(),
        b.CreateCall(runtime_.declare("bz_exc_addr", b.getPtrTy(), {})));
    b.CreateCondBr(b.CreateIsNotNull(pending), raised, ok);
    b.SetInsertPoint(raised);
    b.CreateRet(llvm::ConstantPointerNull::get(b.getPtrTy()));
    b.SetInsertPoint(ok);
    b.CreateRet(emitNewView(b.CreateLoad(b.getPtrTy(), self), object, enumerator,
                            emitMembers(enumerator, element), b.getFalse()));
}

}  // namespace bezel::codegen
