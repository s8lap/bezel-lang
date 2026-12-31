#pragma once

#include "codegen/IrContext.hpp"
#include "codegen/LlvmBackend_ManagedValue.hpp"
#include "support/SourceLocation.hpp"

namespace llvm {
class Function;
class Value;
}  // namespace llvm

namespace bezel {
class DiagnosticEngine;
}  // namespace bezel

namespace bezel::codegen {

class RuntimeFunctions;

// Emits the retain and the release of one runtime-managed reference (§28.9): a
// string, a function value or a box. It owns the record of which box functions
// it has declared. It does not know who owns a reference or when it ends: the
// caller decides that a retain or a release is due.
class RefCounting {
public:
    RefCounting(const IrContext& ir, RuntimeFunctions& runtime,
                DiagnosticEngine& diagnostics)
        : ir_(ir), runtime_(runtime), diagnostics_(diagnostics) {}

    // Each emits one runtime call at the builder's position, and nothing for a
    // C++ null. The runtime ignores a null reference. The last release of a
    // reference frees it.

    // A string literal is not counted: both calls ignore it (§4.6).
    void emitStringRetain(llvm::Value* s) { emitCall("bz_string_retain", s); }
    void emitStringRelease(llvm::Value* s) { emitCall("bz_string_release", s); }

    // A string given to a call whose result may hold it (§9.7): the count
    // before the call, and the release after it, which passes the reference to
    // the result when the callee took fewer than the `holders` (an i64)
    // components of the result that hold the string.
    llvm::Value* emitStringRefCount(llvm::Value* s);
    void emitStringReleaseAfterCall(llvm::Value* s, llvm::Value* holders,
                                    llvm::Value* before, bool resultOwns);

    // The strings of a returned record value (fix #6288, §37.8, v0.387; see the
    // functions in bezel_runtime.h). `emitStringHold` gives the string that is
    // held, which is null for a dead one.
    llvm::Value* emitStringHold(llvm::Value* s);
    void emitStringPassToResult(llvm::Value* s) {
        emitCall("bz_string_pass_to_result", s);
    }
    void emitStringKeepInResult(llvm::Value* s) {
        emitCall("bz_string_keep_in_result", s);
    }
    void emitStringSettle(llvm::Value* s) { emitCall("bz_string_settle", s); }

    // `c` is the closure cell. The last release also disposes its environment.
    void emitClosureRetain(llvm::Value* c) { emitCall("bz_closure_retain", c); }
    void emitClosureRelease(llvm::Value* c) { emitCall("bz_closure_release", c); }

    // `b` must be a box (§8.6), not a class instance held as `Object`: the
    // calls count in the box header. The last release frees the box only.
    void emitBoxRetain(llvm::Value* b) {
        if (auto* fn = emitCall("bz_box_retain", b)) boxRetainFn_ = fn;
    }
    void emitBoxRelease(llvm::Value* b) {
        if (auto* fn = emitCall("bz_box_release", b)) boxReleaseFn_ = fn;
    }

    // The two kinds §19.3 names: a string (`isStr`) or a function value.
    void emitRcRetain(llvm::Value* v, bool isStr);
    void emitRcRelease(llvm::Value* v, bool isStr);

    // The same by kind. An `Object` view or an aggregate is a defect, reported
    // at `where`. `ty` is the type of the reference; no kind needs it yet.
    void emitRetainValue(llvm::Value* v, RcKind k, const sema::TypeRef* ty,
                         SourceLocation where);
    void emitReleaseValue(llvm::Value* v, RcKind k, const sema::TypeRef* ty,
                          SourceLocation where);

    // The declaration `emitStringRelease` calls, for a caller that emits the
    // call itself.
    llvm::Function* stringReleaseFn() { return declare("bz_string_release"); }

    // The box functions, or null while no box retain (release) was emitted here.
    llvm::Function* boxRetainFn() const { return boxRetainFn_; }
    llvm::Function* boxReleaseFn() const { return boxReleaseFn_; }

private:
    // The runtime function `name`, which takes one reference.
    llvm::Function* declare(const char* name);
    // Calls it on `v` and returns it; null for a null `v`.
    llvm::Function* emitCall(const char* name, llvm::Value* v);

    IrContext ir_;
    RuntimeFunctions& runtime_;
    DiagnosticEngine& diagnostics_;
    llvm::Function* boxRetainFn_ = nullptr;
    llvm::Function* boxReleaseFn_ = nullptr;
};

}  // namespace bezel::codegen
