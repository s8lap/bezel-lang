// Regression tests for issue #9396 — the built-in `TextReader` (stdlib §7.4)
// as an `owned` PARAMETER of an ASYNC or an ITERATOR method was NEVER
// discharged at the frame's terminal auto-dispose.
//
// THE ISSUE. The built-in `TextReader` is a declaration-less built-in CLASS: it
// has no user `TypeDecl`, so `TypeRef::declaration == nullptr`. The ONE
// routing decision for an owned-parameter capture's terminal dispose —
// `emitOwnedParamCaptureDispose` (src/codegen/LlvmBackend_Disposal.cpp), the
// function all THREE frame emitters share (the plain-async terminal sweep and
// the async-iterator Dispose sweep, LlvmBackend_Async.cpp; the sync
// iterator's owned-param sweep, LlvmBackend_Iterators.cpp) — gated its
// class arm (3) on `pt->declaration` and its arm (4) on the `IDisposable` /
// `IAsyncDisposable` heads. BOTH missed the built-in reader, so EVERY
// `owned r: TextReader` parameter of an async or an iterator method fell to
// arm (5), which reports
//
//     internal: emitOwnedParamCaptureDispose: unrecognised owned parameter
//     type; no Task arm, no vtable-less built-in arm, no recognised class
//     declaration; the slot is left un-reclaimed (a bounded leak) — #3157
//
// and — in an ASYNC or an ITERATOR frame — that report IS the whole
// behaviour: the owned reader is never reclaimed, so the object leaks once
// per call.
//
// THIS IS IN-FAMILY, NOT A NEW STORY. It is the SAME declaration-blindness
// #6345 fixed at this very site for the §31.4 built-in EXCEPTIONS (whose fix
// widened arm (3) to `pt->declaration || isBuiltinExceptionTypeRef(pt)`), and
// the same family #3157 opened; #6367 and #6368 widened the same function
// for a generic substitution and for the vtable-less built-in COLLECTION
// family. The SYNC spelling's twin — `registerUnwindOwnedParam`, the CALLEE's
// scope-end auto-drop — is #9304's site, not this one.
//
// WHAT IS OBSERVABLE ON THIS TREE, AND WHY THE ROWS ARE SHAPED THIS WAY.
//
//   * The `internal: emitOwnedParamCaptureDispose` report IS raised on this
//     tree, and it is the issue's own quoted symptom: it names the shape the
//     compiler does not understand, and it says the slot is left un-reclaimed.
//     The rows below compile the program through the REAL pipeline and read
//     the compiler's OWN diagnostics, so the report is observed DIRECTLY.
//
//   * The LEAK the report describes is not reachable on this tree, and the
//     reason is the `TextReader` head's representation, not the frame sweep:
//     `lowerTypeRef` answers the console reader's `i32` DESCRIPTOR for the
//     built-in `TextReader` (the head is not in the registry's heap-pointer
//     table), so a `TextReader`-typed value is not an object reference at
//     all. MEASURED on this tree's base (r30-c1 @ 4e63ae00e):
//       - `async method Use(owned r: TextReader)` + `Use(new R())` —
//         "Call parameter type does not match function signature!" (an
//         IR-verify failure: the callee's parameter is `i32`, the argument is
//         a `%class.R*`);
//       - `Use(Console.In)` — "internal: lowerExpr returned null for call
//         argument in buildOrderedArgs — #1386";
//       - `Use(move loc)` with `var loc: TextReader := new R()` — the same
//         IR-verify failure;
//       - the NULLABLE spelling `owned r: TextReader?` — the same (the
//         nullable descriptor is the `{ i8, i32 }` carrier).
//     So on this tree an `owned TextReader` parameter can never hold a heap
//     object, and there is no leak to measure: the frame's capture slot is
//     not a pointer and holds no object to reclaim. The fix therefore makes
//     the sweep UNDERSTAND the head (it no longer reports a leak it cannot
//     have), and — where the slot DOES hold an object reference — it
//     discharges the reader through its vtable, exactly once, the way the
//     user-class arm (3) does. The leak rows that need a heap object live
//     with the `TextReader` object representation (#9304); the rows below
//     pin what this tree can observe, and they are RED without the fix.
//
// THE NON-VACUITY OF THE DIAGNOSTIC ORACLE. `runAot` fills
// `JitResult::diagnostics` only on a REJECT, so a Warning on a program that
// COMPILES is invisible through that channel (the #3138 trap). These rows
// therefore do NOT read `runAot`'s diagnostics: they drive the real pipeline
// (lexer → parser → sema → ownership → codegen) in the calling process and
// read the compiler's own `DiagnosticEngine`. Each row ALSO asserts that
// that channel is live — the same compile raises the §28.3 must-use advisory
// ("owned parameter `r` is implicitly disposed by the frame at teardown"), so
// the absence of the `internal:` report is a real absence, not an empty
// channel.
//
// Spec: §28.3 (the must-use auto-drop of an `owned` parameter), §28.8 (only
// an owned reference carries the disposal obligation; the callee owns it),
// §29.8 (an iterator's state machine disposes its owned parameters at
// iterator-Dispose), §30.1 (an async frame's terminal state disposes its
// owned parameters), stdlib §7.4 (the built-in `TextReader` is a class), §2.1
// (`Console.In` is its one library instance), §8.1 / §28.2 (`Dispose` is
// synthesised for every class). Revision v0.359.

#include <memory>
#include <string>

#include "support/aot_harness.hpp"
#include "support/aot_support.hpp"   // runAotChecked — AOT + ASan/LSan oracle
#include "support/codegen_support.hpp"   // ensureNativeTargetInitialized
#include "test_harness.hpp"

#include "codegen/LlvmBackend.hpp"
#include "lexer/Lexer.hpp"
#include "ownership/Ownership.hpp"
#include "parser/Parser.hpp"
#include "sema/ExprTypecheck.hpp"
#include "sema/SemaContext.hpp"
#include "sema/SymbolCollection.hpp"
#include "sema/TypeResolution.hpp"
#include "support/Diagnostic.hpp"

#include "llvm/IR/LLVMContext.h"
#include "llvm/IR/Module.h"

using bezel::test::runAotChecked;

namespace {

// The `internal:` report this issue is about. It is raised by arm (5) of
// `emitOwnedParamCaptureDispose` — the arm that fires when NO other arm
// recognises the owned parameter's declared type.
const char* kInternalOwnedParamReport = "emitOwnedParamCaptureDispose";

// The §28.3 must-use advisory the SAME compile raises: "owned parameter `r` is
// implicitly disposed by the frame at teardown (§28.3/§29.8/§30.1 must-use /
// auto-drop)". Its presence is what makes the row's absence-assertion
// non-vacuous: the diagnostic channel is demonstrably live.
const char* kFrameAutoDropAdvisory = "is implicitly disposed by the frame at teardown";

// What the compile produced.
struct CompileOutcome {
    bool compiled = false;        // the module was emitted and there was no error
    std::string diagnosticText;   // every diagnostic the compiler reported
};

// The REAL pipeline, driven in the calling process, so the compiler's own
// diagnostics are observable (the #3138 trap: `runAot`'s channel is
// reject-only, so a Warning on a compiling program never reaches it).
//
// This mirrors the real driver (src/driver/Driver.cpp): the front end, the
// ownership pass, then codegen — the same order, and the same
// `ensureNativeTargetInitialized()` the codegen needs.
CompileOutcome compileInProcess(const std::string& src) {
    bezel::DiagnosticEngine diags;
    bezel::Lexer lexer(src, diags);
    bezel::Parser parser(lexer, diags);
    auto unit = parser.parseCompilationUnit();
    if (!unit) return {};
    bezel::sema::SemaContext ctx(diags);
    bezel::sema::collectSymbols(*unit, ctx);
    bezel::sema::resolveTypes(*unit, ctx);
    bezel::sema::typecheckExpressions(*unit, ctx);
    bezel::ownership::checkOwnership(*unit, ctx);
    bezel::test::ensureNativeTargetInitialized();
    auto llvmCtx = std::make_unique<llvm::LLVMContext>();
    auto module = bezel::codegen::emitModule(*unit, ctx, *llvmCtx,
                                             bezel::codegen::CodegenOptions{});
    CompileOutcome o;
    o.compiled = module != nullptr && !diags.hasErrors();
    for (const auto& d : diags.diagnostics()) {
        o.diagnosticText += d.message;
        o.diagnosticText += "\n";
    }
    return o;
}

// The user subclass of the built-in reader (stdlib §7.4 / §1 Extensibility).
// It is declared so the program has a reader-shaped type to talk about; on
// this tree it cannot be passed at a `TextReader` parameter at all (see the
// header), which is why these rows pin the frame sweep's UNDERSTANDING of
// the head rather than a leak.
const char* kReaderClass =
    "public class R : TextReader "
    "  public override method Read(): int return -1; end Read; "
    "  public override method ReadLine(): string? return \"a\"; end ReadLine; "
    "end R; ";

// A program with an `owned TextReader` parameter on the member declared by
// `memberDecl` (the shape under test) and a `Main` that prints one line. The
// parameter is never called: on this tree an `owned TextReader` parameter
// cannot receive a value at all (the head has no object representation), so a
// program that CALLS it is refused before it can run — which is a different
// defect (#9304's), not this one.
std::string programWith(const std::string& memberDecl,
                        const std::string& body) {
    return std::string("module M; ") + kReaderClass +
           "public class Program "
           "  public static " + memberDecl + " " + body +
           "  end Gen; "
           "  public static method Main(): int "
           "    Console.WriteLine(\"ok\"); "
           "    return 0; "
           "  end Main; "
           "end Program; ";
}

// The three frame shapes that route through `emitOwnedParamCaptureDispose`.
// The third is the ASYNC ITERATOR's Dispose sweep (LlvmBackend_Async.cpp), the
// second the SYNC iterator's owned-param sweep (LlvmBackend_Iterators.cpp), the
// first the plain-async terminal sweep (LlvmBackend_Async.cpp) — so "widening
// the ONE routing function closes all three populations" is ASSERTED, not
// assumed, exactly as #6345's rows do for the built-in exceptions.
const char* kAsyncMember = "async method Gen(owned r: TextReader): Task<int>";
const char* kAsyncIteratorMember =
    "async method Gen(owned r: TextReader): IAsyncEnumerable<int>";
const char* kSyncIteratorMember =
    "method Gen(owned r: TextReader): IEnumerable<int>";

// The bodies: the plain-async one awaits and returns; the two iterator ones
// yield (stdlib §5's `IEnumerable` / `IAsyncEnumerable` shape).
const char* kAsyncBody = "await Task.Delay(0); return 1;";
const char* kYieldBody = "yield return 1;";

}  // namespace

// ===========================================================================
// THE FAIL-WITHOUT BLOCK — every row RED on the base, GREEN with the fix.
// ===========================================================================

// §28.8 / §30.1 (#9396) — the PLAIN-ASYNC frame's terminal auto-dispose. The
// parameter is `owned`, so the CALLEE owns the reader and §30.1 puts the
// frame's terminal auto-dispose at the frame's end; on the base the frame's
// sweep did not recognise the head and reported the slot as un-reclaimed.
//
// RED on the base: the compile raises the `internal:
// emitOwnedParamCaptureDispose` report (twice — the success edge and the
// fault edge of the terminal sweep). GREEN with the fix: the report is gone
// and the §28.3 must-use advisory is still raised.
BEZEL_TEST(codegen_async_owned_textreader_param_frame_discharge_9396,
           async_owned_TextReader_param_frame_understands_the_head_28_8) {
    const std::string src = programWith(kAsyncMember, kAsyncBody);
    auto c = compileInProcess(src);
    BEZEL_EXPECT_TRUE(c.compiled);
    // The diagnostic channel is live: the same compile raises the §28.3
    // must-use advisory for the very parameter under test.
    BEZEL_EXPECT_TRUE(c.diagnosticText.find(kFrameAutoDropAdvisory) !=
                       std::string::npos);
    // The frame's sweep UNDERSTANDS the head: no `internal:` report.
    BEZEL_EXPECT_TRUE(c.diagnosticText.find(kInternalOwnedParamReport) ==
                      std::string::npos);
}

// §29.8 (#9396) — the SYNC ITERATOR's owned-param sweep (the third emitter
// routed by the same function, LlvmBackend_Iterators.cpp). Same declaration,
// same recogniser, third caller.
BEZEL_TEST(codegen_async_owned_textreader_param_frame_discharge_9396,
           sync_iterator_owned_TextReader_param_frame_understands_the_head_29_8) {
    auto c = compileInProcess(programWith(kSyncIteratorMember, kYieldBody));
    BEZEL_EXPECT_TRUE(c.compiled);
    BEZEL_EXPECT_TRUE(c.diagnosticText.find(kFrameAutoDropAdvisory) !=
                       std::string::npos);
    BEZEL_EXPECT_TRUE(c.diagnosticText.find(kInternalOwnedParamReport) ==
                      std::string::npos);
}

// §29.8 / §30.1 (#9396) — the ASYNC ITERATOR's Dispose sweep (the second
// emitter, LlvmBackend_Async.cpp).
BEZEL_TEST(codegen_async_owned_textreader_param_frame_discharge_9396,
           async_iterator_owned_TextReader_param_frame_understands_the_head_29_8) {
    auto c = compileInProcess(programWith(kAsyncIteratorMember, kYieldBody));
    BEZEL_EXPECT_TRUE(c.compiled);
    BEZEL_EXPECT_TRUE(c.diagnosticText.find(kFrameAutoDropAdvisory) !=
                       std::string::npos);
    BEZEL_EXPECT_TRUE(c.diagnosticText.find(kInternalOwnedParamReport) ==
                      std::string::npos);
}

// §28.2 / §28.3 (#9396) — the AOT half: the same program COMPILES, LINKS and
// RUNS through the real driver (the shipping `bezelc` AOT path) under
// generated-code AddressSanitizer with LeakSanitizer armed, and leaks
// nothing. The three rows above read the compiler's diagnostics; this row
// reads the program's behaviour, so the two halves together pin "the compiler
// understands the head AND the program it emits is sound".
//
// The program is the sync-iterator shape (the widest of the three: a
// `TextReader` parameter captured in an iterator's frame and swept at
// iterator-Dispose). Its exit code and stdout are asserted, so a row that
// merely "ran" cannot pass.
BEZEL_TEST(codegen_async_owned_textreader_param_frame_discharge_9396,
           owned_TextReader_param_program_runs_and_leaks_nothing_28_2) {
    auto r = runAotChecked(programWith(kSyncIteratorMember, kYieldBody));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.ran ? r.exitCode : -999, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("ok\n"));
}
