#include "codegen/RefCounting.hpp"

#include "codegen/ManagedValueDefect.hpp"
#include "codegen/RuntimeFunctions.hpp"

namespace bezel::codegen {

llvm::Function* RefCounting::declare(const char* name) {
    return runtime_.declare(name, ir_.builder.getVoidTy(),
                            {ir_.builder.getPtrTy()});
}

llvm::Function* RefCounting::emitCall(const char* name, llvm::Value* v) {
    if (!v) return nullptr;
    llvm::Function* fn = declare(name);
    ir_.builder.CreateCall(fn, {v});
    return fn;
}

llvm::Value* RefCounting::emitStringRefCount(llvm::Value* s) {
    llvm::IRBuilder<>& b = ir_.builder;
    return b.CreateCall(runtime_.declare("bz_string_ref_count", b.getInt64Ty(),
                                         {b.getPtrTy()}),
                        {s}, "argtmp.refs");
}

llvm::Value* RefCounting::emitStringHold(llvm::Value* s) {
    llvm::IRBuilder<>& b = ir_.builder;
    return b.CreateCall(
        runtime_.declare("bz_string_hold", b.getPtrTy(), {b.getPtrTy()}), {s},
        "rec.held");
}

void RefCounting::emitStringReleaseAfterCall(llvm::Value* s,
                                             llvm::Value* holders,
                                             llvm::Value* before,
                                             bool resultOwns) {
    llvm::IRBuilder<>& b = ir_.builder;
    llvm::Function* fn = runtime_.declare(
        "bz_string_release_after_call", b.getVoidTy(),
        {b.getPtrTy(), b.getInt64Ty(), b.getInt64Ty(), b.getInt64Ty()});
    b.CreateCall(fn, {s, holders, before, b.getInt64(resultOwns)});
}

void RefCounting::emitRcRetain(llvm::Value* v, bool isStr) {
    if (isStr)
        emitStringRetain(v);
    else
        emitClosureRetain(v);
}

void RefCounting::emitRcRelease(llvm::Value* v, bool isStr) {
    if (isStr)
        emitStringRelease(v);
    else
        emitClosureRelease(v);
}

void RefCounting::emitRetainValue(llvm::Value* v, RcKind k,
                                  const sema::TypeRef* /*ty*/,
                                  SourceLocation where) {
    switch (k) {
    case RcKind::None:
        return;
    case RcKind::String:
        emitStringRetain(v);
        return;
    case RcKind::Closure:
        emitClosureRetain(v);
        return;
    case RcKind::Box:
        emitBoxRetain(v);
        return;
    case RcKind::ObjectView:
    case RcKind::Aggregate:
        break;
    }
    reportManagedValueDefect(diagnostics_, where,
                             "a retain of an Object view or an aggregate is "
                             "emitted before its migration step");
}

void RefCounting::emitReleaseValue(llvm::Value* v, RcKind k,
                                   const sema::TypeRef* /*ty*/,
                                   SourceLocation where) {
    switch (k) {
    case RcKind::None:
        return;
    case RcKind::String:
        emitStringRelease(v);
        return;
    case RcKind::Closure:
        emitClosureRelease(v);
        return;
    case RcKind::Box:
        emitBoxRelease(v);
        return;
    case RcKind::ObjectView:
    case RcKind::Aggregate:
        break;
    }
    reportManagedValueDefect(diagnostics_, where,
                             "a release of an Object view or an aggregate is "
                             "emitted before its migration step");
}

}  // namespace bezel::codegen
