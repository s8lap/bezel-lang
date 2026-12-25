#pragma once

// fix #11451 (§14.1 / §22.2, v0.377): the generic method bodies that are
// being INLINED into a caller RIGHT NOW — the frames of the inline route.
//
// WHY. §22.2 (v0.377): "`=> expression` replaces the block" — so an
// expression-bodied generic method and its block-bodied twin must agree. The
// BLOCK body is MONOMORPHISED (a REAL function per instantiation, so a call
// inside it is an ordinary recursive call in the GENERATED program), while
// the EXPRESSION body is INLINED into the CALLER's function: its lowering
// happens at the call site, with the parameters bound into the caller's
// frame. A body that calls a generic method back — itself, directly or
// through a cycle of generic methods — is then inlined FOREVER: the
// compiler's own recursion, not the program's, ends in a stack overflow
// (SIGSEGV) with no diagnostic at all.
//
// The frames are the guard's own state, so they live HERE and not in class
// `Emitter`: a member of `Emitter` is visible to every codegen file, and
// docs/ops/lane-contract.md (item 7b) sends a new member to the class or
// helper header that uses it. The state is THREAD-LOCAL, like the other
// re-entrancy guards in codegen (the receiver walk's depth in
// LlvmBackend_Assign.cpp, the disposal walk's depth in
// LlvmBackend_Disposal.cpp, the fresh-record walk's
// depth in LlvmBackend_EscapeAnalysis.cpp): the frames are balanced by the
// scope guard below, and they hold only the DECLARATION symbol of the method
// being expanded — a symbol of the module being lowered, so the frames of one
// module's lowering can never name a method of another.

#include <algorithm>
#include <vector>

#include "sema/Symbol.hpp"

namespace bezel::codegen {

// The frames, innermost last. A function-local `thread_local` of an INLINE
// function is ONE entity across the translation units.
inline std::vector<const sema::MethodSymbol*>& inlineGenericFrames() {
    static thread_local std::vector<const sema::MethodSymbol*> frames;
    return frames;
}

// True when the body of `ms` is being inlined right now. A call that reaches
// `ms` again must take the MONOMORPHISATION route
// (`emitGenericSpecialization` -> `buildSpecializedMethodFn`) instead of
// inlining the body again.
inline bool inlineGenericFrameInProgress(const sema::MethodSymbol* ms) {
    const std::vector<const sema::MethodSymbol*>& frames = inlineGenericFrames();
    return std::find(frames.begin(), frames.end(), ms) != frames.end();
}

// The scope of ONE inline frame: `ms` is on the stack for the guard's
// lifetime, however the scope ends.
class InlineGenericFrameScope {
public:
    explicit InlineGenericFrameScope(const sema::MethodSymbol* ms) {
        inlineGenericFrames().push_back(ms);
    }
    ~InlineGenericFrameScope() { inlineGenericFrames().pop_back(); }
    InlineGenericFrameScope(const InlineGenericFrameScope&) = delete;
    InlineGenericFrameScope& operator=(const InlineGenericFrameScope&) = delete;
};

}  // namespace bezel::codegen
