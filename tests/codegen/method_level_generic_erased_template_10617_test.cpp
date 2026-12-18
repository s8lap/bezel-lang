// Spec-derived regression test for issue #10617 — a method-level generic of a
// NON-generic class, called at INFERRED (or explicit) type arguments, must bind
// a real per-instantiation CLONE; the ERASED TEMPLATE must never be the call
// target.
//
// WHAT THE DOCUMENTS REQUIRE.
//
// spec §14.1 "Generic declarations" (v0.363) — *Instantiation and its site*:
// "a call to a generic member at explicit or inferred type arguments — … — is
// an instantiation site". The INSTANTIATION is "the constructed type or
// constructed member obtained by substituting type arguments for its type
// parameters", and §3.6 rule 2 (v0.363) evaluates every generic requirement
// PER INSTANTIATION, at the instantiation site. So the call binds the
// instantiation, never the erased template.
//
// spec §14.5 "Type-argument inference for generic methods" (v0.363): the
// INFERRED type argument and the EXPLICIT one name the SAME instantiation
// ("When a full explicit list is supplied, no inference runs" — the list and
// the inference agree on the instantiation they form), so the two spellings of
// the call must bind the same body and produce the same diagnostics.
//
// spec §22.2 "Expression-bodied methods" (v0.363): "When the body is a single
// expression, `=> expression` replaces the block." So the arrow spelling and
// the block spelling of one method are the same method, and must behave the
// same way at the call site.
//
// WHAT THE DEFECT WAS. For a method-level generic of a NON-generic class
// (`class C { public method Get<T>(x: T): int => x[0]; }`), the call `c.Get(1)`
// bound the ERASED TEMPLATE `bz$M.C$Get$T` — no clone was built at all. The
// template's body is written against the ABSTRACT type parameter, so `x[0]` on
// a bare `T` has no indexer to lower to and the template's value ALWAYS
// degrades to the zero/null fallback. #10591's ARROW-BODY gate
// (`!emittingGenericTemplateBody_`) silences the template's `internal:` #2491
// note — correctly, for a generic CLASS's member, whose template is dead code
// — but here the template IS the live code, so the program returned the
// degraded value with NO diagnostic at all.
//
// MEASURED on r30-c1 (the base), by shape:
//
//   * inferred instance call (`c.Get(1)`)      → NO diagnostic, exit 0
//   * explicit instance call (`c.Get<int>(1)`) → NO diagnostic, exit 0
//   * inferred static call  (`C.Get(1)`)       → NO diagnostic, exit 0
//   * explicit static call  (`C.Get<int>(1)`) → NO diagnostic, exit 0
//   * two inferred types in one program        → the `string` call passes a
//     `ptr` to the template's `i32` parameter and the IR VERIFIER REJECTS the
//     module ("Call parameter type does not match function signature!")
//   * the BLOCK-bodied twin (`return x[0];`)   → ONE `internal:` #2491 note
//     and the call binds a real clone (`C$Get$spec`) — the two spellings
//     disagreed.
//
// AFTER the fix every one of those shapes agrees with the block twin: the
// call binds a per-instantiation clone, the clone's own degrade keeps its
// #2491 note, and the value is still the zero/null fallback (#2491's other
// half).
//
// ── THE ORACLE (this is the part that needed care) ─────────────────────────
//
// ⚠ THE VACUOUS-ORACLE TRAP. `runAot` fills `JitResult::diagnostics` only on
// a REJECT, so a row that asserted "the program compiled" — or that
// inspected `r.diagnostics` — would NOT see this Warning AT ALL, on either
// arm: the program compiles, so the warning is discarded with the rest of a
// successful compile's stderr. Such a row is VACUOUS: it cannot fail
// without the fix.
//
// ⇒ THE DIAGNOSTIC ORACLE HERE IS AN IN-PROCESS FRONT-END + CODEGEN RUN
// (`codegen::emitModule` over the test's OWN `DiagnosticEngine`), the pattern
// tests/codegen/generic_template_arrow_degrade_10591_test.cpp (this issue's
// direct sibling) already uses for the same gates.
// `DiagnosticEngine::report` records EVERY severity (src/support/
// Diagnostic.cpp), so the codegen's Warning lands in the test's engine and the
// row can assert its presence AND its absence. The AOT `runAot` oracle is
// used for the VALUE channel only (and for the sanitizer leg).
//
// ROWS (each is pinned here; each is RED on the base):
//
//   1. INFERRED, instance — the issue's literal repro ⇒ exactly ONE #2491
//      note (the LIVE clone's own degrade) and the program still exits 0 with
//      the zero/null fallback as its result.
//   2. EXPLICIT, instance — the same shape with `c.Get<int>(1)` ⇒ the SAME
//      ONE note and the SAME result: the inferred and the explicit type
//      argument name the same instantiation (§14.5), so they must agree.
//   3. INFERRED, static — the static arm of the same shape ⇒ ONE #2491 note.
//   4. EXPLICIT, static — the static arm with an explicit type argument ⇒
//      ONE #2491 note, i.e. the same as row 3.
//   5. TWO DIFFERENT INFERRED TYPES in one program (`c.Get(1)` and
//      `c.Get("s")`) ⇒ TWO #2491 notes (one per clone — the two inferred
//      types are two instantiations, so two clones), and the program COMPILES
//      and RUNS: on the base the `string` call reached the erased template's
//      `i32` parameter and the IR verifier rejected the module.
//   6. THE LEAK LEG — the issue's repro looped 200× ⇒ ONE #2491 note, the
//      program prints `1400` (200 × the working method's 7; the degraded call
//      contributes 0), exits 0, and LeakSanitizer counts nothing.

#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "codegen/LlvmBackend.hpp"
#include "lexer/Lexer.hpp"
#include "parser/Parser.hpp"
#include "sema/ExprTypecheck.hpp"
#include "sema/SemaContext.hpp"
#include "sema/SymbolCollection.hpp"
#include "sema/TypeResolution.hpp"
#include "support/Diagnostic.hpp"
#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

#include "llvm/IR/LLVMContext.h"
#include "llvm/IR/Module.h"

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// The exact #2491 needle. Matched as a SUBSTRING of the diagnostic message,
// so the row pins the diagnostic's identity, not its position.
const char* k2491 = "internal: return-value expression failed to lower "
                    "to a value";

// The result of an in-process front-end + codegen run, with the diagnostics
// the test can actually SEE (the driver's own engine is a local).
struct Compiled {
    bool rejected = false;        // the front end or codegen reported an Error
    std::vector<std::string> messages;
};

Compiled compileInProcess(const std::string& src) {
    Compiled out;
    bezel::DiagnosticEngine diags;
    bezel::Lexer lexer(src, diags);
    bezel::Parser parser(lexer, diags);
    auto unit = parser.parseCompilationUnit();
    if (!unit) {
        out.rejected = true;
    } else {
        bezel::sema::SemaContext ctx(diags);
        bezel::sema::collectSymbols(*unit, ctx);
        bezel::sema::resolveTypes(*unit, ctx);
        bezel::sema::typecheckExpressions(*unit, ctx);
        if (!diags.hasErrors()) {
            auto llvmCtx = std::make_unique<llvm::LLVMContext>();
            (void)bezel::codegen::emitModule(*unit, ctx, *llvmCtx,
                                             bezel::codegen::CodegenOptions{});
        }
    }
    out.rejected = diags.hasErrors();
    for (const auto& d : diags.diagnostics())
        out.messages.push_back(d.message);
    return out;
}

int count2491(const Compiled& c) {
    int n = 0;
    for (const auto& m : c.messages)
        if (m.find(k2491) != std::string::npos) ++n;
    return n;
}

// Every diagnostic whose message opens with the `internal:` prefix — the
// convention the ratchet scripts/check_internal_residual.py counts.
int countInternal(const Compiled& c) {
    int n = 0;
    for (const auto& m : c.messages)
        if (m.rfind("internal:", 0) == 0) ++n;
    return n;
}

void dump(const Compiled& c) {
    std::fprintf(stderr, "  rejected=%d diagnostics (%zu):\n", (int)c.rejected,
                 c.messages.size());
    for (const auto& m : c.messages)
        std::fprintf(stderr, "    [%s]\n", m.c_str());
}

// The text the AOT harness embeds in the diagnostic message when ASan / LSan
// fires.
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocs
                  << " allocation(s) / " << leakedBytes
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_TRUE(sawSummary == false);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

// ── the programs ───────────────────────────────────────────────────────────

// (1) THE ISSUE'S LITERAL REPRO, inferred type argument, instance call.
// `Main` returns the call's result, so the program's EXIT CODE is the value
// the call produced — the zero/null fallback after the degrade (0 fits in the
// AOT path's 8-bit exit status).
const char* kInferredInstanceProgram =
    "module M;\n"
    "class C\n"
    "  public method Get<T>(x: T): int => x[0];\n"
    "  public static method Main(): int\n"
    "    using var c := new C();\n"
    "    return c.Get(1);\n"
    "  end Main;\n"
    "end C;\n";

// (2) The EXPLICIT type argument of the same call. §14.5: an explicit list
// binds the declared type parameters in declaration order and names the SAME
// instantiation the inference names, so the two spellings must agree — same
// diagnostic, same result.
const char* kExplicitInstanceProgram =
    "module M;\n"
    "class C\n"
    "  public method Get<T>(x: T): int => x[0];\n"
    "  public static method Main(): int\n"
    "    using var c := new C();\n"
    "    return c.Get<int>(1);\n"
    "  end Main;\n"
    "end C;\n";

// (3) The STATIC arm, inferred type argument: `C.Get(1)` — the receiver is
// the TYPE, not an instance.
const char* kInferredStaticProgram =
    "module M;\n"
    "class C\n"
    "  public static method Get<T>(x: T): int => x[0];\n"
    "  public static method Main(): int\n"
    "    return C.Get(1);\n"
    "  end Main;\n"
    "end C;\n";

// (4) The STATIC arm, explicit type argument.
const char* kExplicitStaticProgram =
    "module M;\n"
    "class C\n"
    "  public static method Get<T>(x: T): int => x[0];\n"
    "  public static method Main(): int\n"
    "    return C.Get<int>(1);\n"
    "  end Main;\n"
    "end C;\n";

// (5) TWO DIFFERENT INFERRED TYPES in one program: `c.Get(1)` (T = int) and
// `c.Get("s")` (T = string). Two instantiations ⇒ two clones ⇒ two notes.
//
// MEASURED on the base (r30-c1): this program did not compile at all — the
// `string` argument reached the erased template's `i32` parameter and the IR
// verifier rejected the module ("Call parameter type does not match function
// signature!").
const char* kTwoInferredTypesProgram =
    "module M;\n"
    "class C\n"
    "  public method Get<T>(x: T): int => x[0];\n"
    "  public static method Main(): int\n"
    "    using var c := new C();\n"
    "    Console.WriteLine(c.Get(1) + c.Get(\"s\"));\n"
    "    return 0;\n"
    "  end Main;\n"
    "end C;\n";

// (6) THE LEAK LEG — the issue's repro looped 200×. `Seven()` is a WORKING
// method of the same class, so the printed total (200 × 7 = 1400) proves the
// program's ordinary path still runs and that the degraded call contributes
// exactly 0 to it; the leak oracle then has the per-instantiation clone in
// view for the whole run, not for a single call.
const char* kLoopProgram =
    "module M;\n"
    "class C\n"
    "  public method Get<T>(x: T): int => x[0];\n"
    "  public method Seven(): int => 7;\n"
    "  public static method Main(): int\n"
    "    using var c := new C();\n"
    "    var total := 0;\n"
    "    for var i in 0..<200 do\n"
    "      total := total + c.Get(i) + c.Seven();\n"
    "    end;\n"
    "    Console.WriteLine(total);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end C;\n";

}  // namespace

// ===========================================================================
// ROW 1 — THE ISSUE'S LITERAL REPRO (inferred type argument, instance call).
//
// On the base: NO `internal:` diagnostic at all and the program exits 0 —
// the degraded value, silently. With the fix: exactly ONE #2491 note (the
// LIVE clone's own degrade) and the same exit code — the value is still the
// zero/null fallback (#2491's other half), but it is no longer silent.
//
// RED on the base (zero `internal:` lines), GREEN with the fix.
// ===========================================================================
BEZEL_TEST(codegen_method_level_generic_erased_template_10617,
           inferred_type_argument_binds_the_instantiation) {
    Compiled c = compileInProcess(kInferredInstanceProgram);
    if (c.rejected) dump(c);
    BEZEL_EXPECT_FALSE(c.rejected);
    // ONE note: the LIVE per-instantiation clone's own degrade. The ERASED
    // template's copy is silent (#10591's gate) — and the template is dead
    // now, because the call binds the clone.
    BEZEL_EXPECT_EQ(count2491(c), 1);
    BEZEL_EXPECT_EQ(countInternal(c), 1);

    JitResult r = runAot(kInferredInstanceProgram);
    if (!r.ran) {
        dump(c);
        std::fprintf(stderr, "  AOT: %s\n", diagnosticText(r).c_str());
    }
    BEZEL_EXPECT_TRUE(r.ran);
    // The program's result IS the degraded value: the zero/null fallback.
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string(""));
    assertNoLeak(r);
}

// ===========================================================================
// ROW 2 — THE EXPLICIT TYPE ARGUMENT of the same call. §14.5: the explicit
// list and the inference name the SAME instantiation, so the two spellings
// must agree — the same ONE #2491 note and the same result.
//
// RED on the base (zero `internal:` lines), GREEN with the fix.
// ===========================================================================
BEZEL_TEST(codegen_method_level_generic_erased_template_10617,
           explicit_type_argument_agrees_with_the_inferred_one) {
    Compiled c = compileInProcess(kExplicitInstanceProgram);
    if (c.rejected) dump(c);
    BEZEL_EXPECT_FALSE(c.rejected);
    BEZEL_EXPECT_EQ(count2491(c), 1);
    BEZEL_EXPECT_EQ(countInternal(c), 1);

    JitResult r = runAot(kExplicitInstanceProgram);
    if (!r.ran) {
        dump(c);
        std::fprintf(stderr, "  AOT: %s\n", diagnosticText(r).c_str());
    }
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string(""));
    assertNoLeak(r);
}

// ===========================================================================
// ROW 3 — THE STATIC ARM, inferred type argument (`C.Get(1)` — the receiver
// is the TYPE). The static call must bind a clone exactly as the instance
// call does.
//
// RED on the base (zero `internal:` lines), GREEN with the fix.
// ===========================================================================
BEZEL_TEST(codegen_method_level_generic_erased_template_10617,
           static_inferred_type_argument_binds_the_instantiation) {
    Compiled c = compileInProcess(kInferredStaticProgram);
    if (c.rejected) dump(c);
    BEZEL_EXPECT_FALSE(c.rejected);
    BEZEL_EXPECT_EQ(count2491(c), 1);
    BEZEL_EXPECT_EQ(countInternal(c), 1);

    JitResult r = runAot(kInferredStaticProgram);
    if (!r.ran) {
        dump(c);
        std::fprintf(stderr, "  AOT: %s\n", diagnosticText(r).c_str());
    }
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string(""));
    assertNoLeak(r);
}

// ===========================================================================
// ROW 4 — THE STATIC ARM, explicit type argument (`C.Get<int>(1)`). The same
// ONE note as row 3: the inferred and the explicit type argument agree.
//
// RED on the base (zero `internal:` lines), GREEN with the fix.
// ===========================================================================
BEZEL_TEST(codegen_method_level_generic_erased_template_10617,
           static_explicit_type_argument_agrees_with_the_inferred_one) {
    Compiled c = compileInProcess(kExplicitStaticProgram);
    if (c.rejected) dump(c);
    BEZEL_EXPECT_FALSE(c.rejected);
    BEZEL_EXPECT_EQ(count2491(c), 1);
    BEZEL_EXPECT_EQ(countInternal(c), 1);

    JitResult r = runAot(kExplicitStaticProgram);
    if (!r.ran) {
        dump(c);
        std::fprintf(stderr, "  AOT: %s\n", diagnosticText(r).c_str());
    }
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string(""));
    assertNoLeak(r);
}

// ===========================================================================
// ROW 5 — TWO DIFFERENT INFERRED TYPES IN ONE PROGRAM: `c.Get(1)` (T = int)
// and `c.Get("s")` (T = string). Two instantiations ⇒ two clones ⇒ TWO
// #2491 notes.
//
// The AOT leg is the sharper half of this row: on the base the `string`
// argument reached the ERASED TEMPLATE's `i32` parameter and the IR verifier
// REJECTED the module, so the program did not run at all. With the fix each
// call binds its own clone (`C$Get$spec` at i32 and `C$Get$spec.2` at ptr)
// and the program compiles, runs, and prints the two degraded values' sum.
//
// RED on the base (zero `internal:` lines AND the AOT leg did not run),
// GREEN with the fix.
// ===========================================================================
BEZEL_TEST(codegen_method_level_generic_erased_template_10617,
           two_different_inferred_types_bind_two_instantiations) {
    Compiled c = compileInProcess(kTwoInferredTypesProgram);
    if (c.rejected) dump(c);
    BEZEL_EXPECT_FALSE(c.rejected);
    // ONE note per clone: the two inferred types are two instantiations.
    BEZEL_EXPECT_EQ(count2491(c), 2);
    BEZEL_EXPECT_EQ(countInternal(c), 2);

    JitResult r = runAot(kTwoInferredTypesProgram);
    if (!r.ran) {
        dump(c);
        std::fprintf(stderr, "  AOT: %s\n", diagnosticText(r).c_str());
    }
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    // Both calls degraded to the zero/null fallback, so the sum is 0.
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("0\n"));
    assertNoLeak(r);
}

// ===========================================================================
// ROW 6 — THE LEAK LEG: the issue's repro looped 200×. The per-instantiation
// clone is exercised 200 times, so LeakSanitizer has the live clone in view
// for the whole run.
//
// The printed total (200 × 7 = 1400) pins the VALUE channel: the degraded
// call contributes exactly 0 and the class's ordinary method still computes
// its own value.
//
// RED on the base (zero `internal:` lines), GREEN with the fix.
// ===========================================================================
BEZEL_TEST(codegen_method_level_generic_erased_template_10617,
           looped_repro_binds_the_instantiation_and_leaks_nothing) {
    Compiled c = compileInProcess(kLoopProgram);
    if (c.rejected) dump(c);
    BEZEL_EXPECT_FALSE(c.rejected);
    BEZEL_EXPECT_EQ(count2491(c), 1);
    BEZEL_EXPECT_EQ(countInternal(c), 1);

    JitResult r = runAot(kLoopProgram);
    if (!r.ran) {
        dump(c);
        std::fprintf(stderr, "  AOT: %s\n", diagnosticText(r).c_str());
    }
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("1400\n"));
    assertNoLeak(r);
}
