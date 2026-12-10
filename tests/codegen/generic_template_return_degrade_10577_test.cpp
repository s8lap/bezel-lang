// Spec-derived regression test for issue #10577 — the UNSPECIALIZED generic
// TEMPLATE body's dead RETURN degrade must be SILENT, and the `internal:`
// #2491 diagnostic is for LIVE lowerings.
//
// spec §14.1 "Generic declarations" (v0.361) — *Instantiation and its site*:
// an instantiation is "the constructed type or constructed member obtained by
// substituting type arguments for its type parameters", and its site is "the
// program point at which the program forms one".
// spec §3.6 rule 2 "Per-instantiation evaluation for generics" (v0.361): "A
// generic body type-checks under the weakest assumption its constraints
// establish; an instantiation that violates a property-dependent requirement
// is rejected at the instantiation site."
//
// WHAT THE DEFECT WAS. `Emitter::emitReturn`'s ReturnStmt face
// (src/codegen/LlvmBackend_Stmts.cpp) has three outcomes for a return
// statement's value expression that produced no lowered value: (a) a
// UNIT-typed value (legitimate — `()` lowers to LLVM `void`), (b) a member
// call on a BUILT-IN receiver that neither sema nor codegen could make sense
// of (#2935, a located Error), (c) EVERYTHING ELSE — the §3/#605 permissive
// surface, which #2491 made a `Severity::Warning` whose text is
//
//     internal: return-value expression failed to lower to a value (degraded
//     to a zero/null return value) — #2491
//
// #2491's own purpose: the degrade itself is SILENT (a zero/null fallback),
// so the diagnostic is the only signal that a live lowering failed. It
// exists to expose a failure that CAN MATTER.
//
// In the UNSPECIALIZED TEMPLATE body it cannot matter. A generic body's
// template is written against the ABSTRACT type parameter: `this.V[0]` on a
// bare `T` has no indexer to lower to (the erased receiver is the
// placeholder, not an object pointer), so the template's return value ALWAYS
// degrades — while the SPECIALIZATION (what the live call actually binds)
// lowers the same expression correctly. The issue's repro prints `10` and
// exits 0; the warning it emitted was about code that never runs.
//
// THE FIX. The #2491 report in arm (c) is now gated on
// `!emittingGenericTemplateBody_` — the SAME gate #7257's ruling already
// established for the dead template's dead VALUE on the LOCAL-DECL path
// (src/codegen/LlvmBackend_Setup.cpp, "lowerLocalDecl's initializer
// expression failed to lower to a value … — #2434"), and the same flag
// #6757's ruling gates the dead template's lowered value on
// src/codegen/LlvmBackend_Exprs.cpp. The zero/null degrade is NOT touched:
// the fallback is outside the branch, so the template's return still yields
// the zero/null its dead body needs to verify.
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
// tests/codegen/generic_template_local_degrade_7257_test.cpp already uses
// for the sibling gate. `DiagnosticEngine::report` records EVERY severity
// (src/support/Diagnostic.cpp), so the codegen's Warning lands in the test's
// engine and the row can assert its presence AND its absence. The AOT
// `runAot` oracle is used for the VALUE channel only (and for the
// sanitizer leg).
//
// ROWS (both are pinned here; each is RED on the base):
//
//   1. positive        the template's dead return ⇒ NO `internal:` diagnostic,
//                      and the program still prints `10` and exits 0
//   2. scope ctrl      the LIVE SPECIALIZATION's own degrade ⇒ still exactly
//                      ONE #2491 diagnostic (the template's copy is gone, the
//                      live copy is not), and the degraded return is still the
//                      zero/null fallback (the program prints `0`)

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

// (1) THE ISSUE'S LITERAL REPRO, verbatim: a generic class whose type
// parameter is bounded by an interface with an INDEXER, and a method that
// RETURNS an index read through it. The instantiation at `Holder` is what
// runs, and it lowers correctly (the program prints `10`); only the DEAD
// template's copy degrades.
const char* kTemplateProgram =
    "module P; import System;\n"
    "public interface IBox\n"
    "  property [i: int]: int;\n"
    "end IBox;\n"
    "public class Holder: IBox\n"
    "  private _v: int := 10;\n"
    "  public constructor() end constructor;\n"
    "  public property [i: int]: int\n"
    "    get => _v + i;\n"
    "    set => do _v := value; end;\n"
    "  end;\n"
    "end Holder;\n"
    "public class Box<T> where T: IBox\n"
    "  public V: T;\n"
    "  public constructor(v: T) this.V := v; end constructor;\n"
    "  public method Read(): int\n"
    "    return this.V[0];\n"
    "  end Read;\n"
    "end Box;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var b := new Box<Holder>(new Holder());\n"
    "    Console.WriteLine(b.Read());\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// (2) THE SCOPE CONTROL — the SAME generic class, instantiated at a type
// that has NO indexer. Now the LIVE code is the SPECIALIZATION (the clone at
// `T = int`), and `this.V[0]` on an `int` has no indexer either, so the
// SPECIALIZATION's own return degrades too. That degrade is LIVE code and
// must keep its warning — the fix must silence the TEMPLATE's copy only.
//
// MEASURED on the base (r30-c1): this program emitted TWO #2491 lines (the
// dead TEMPLATE's copy and the live SPECIALIZATION's copy); after the fix it
// emits exactly ONE — the live one.
const char* kSpecializationProgram =
    "module P2; import System;\n"
    "public class Box<T>\n"
    "  public V: T;\n"
    "  public constructor(v: T) this.V := v; end constructor;\n"
    "  public method Read(): int\n"
    "    return this.V[0];\n"
    "  end Read;\n"
    "end Box;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var b := new Box<int>(7);\n"
    "    Console.WriteLine(b.Read());\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

}  // namespace

// ===========================================================================
// ROW 1 — POSITIVE: the generic TEMPLATE body's dead return must NOT emit the
// `internal:` diagnostic. Before the fix this program emitted exactly ONE
// `internal:` line (the template's #2491 warning); after the fix it emits
// NONE. The program is CORRECT on both arms — it prints `10` — which is
// precisely why the diagnostic was the wrong thing to emit.
//
// RED on the base (one `internal:` line), GREEN with the fix.
// ===========================================================================
BEZEL_TEST(codegen_generic_template_return_degrade_10577,
           template_body_return_degrade_emits_no_internal_diagnostic) {
    Compiled c = compileInProcess(kTemplateProgram);
    if (c.rejected) dump(c);
    BEZEL_EXPECT_FALSE(c.rejected);
    // The exact needle: no #2491 report for the template's dead return.
    BEZEL_EXPECT_EQ(count2491(c), 0);
    // The stronger form: no `internal:` diagnostic AT ALL for this program.
    BEZEL_EXPECT_EQ(countInternal(c), 0);

    // The VALUE channel, through the real AOT path: the SPECIALIZATION is
    // what runs, so the element read is still `10` and the program exits 0.
    // (The value is the same before and after the fix — the fix silences a
    // diagnostic about dead code, it does not change what the live code
    // computes.)
    JitResult r = runAot(kTemplateProgram);
    if (!r.ran) {
        dump(c);
        std::fprintf(stderr, "  AOT: %s\n", diagnosticText(r).c_str());
    }
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("10\n"));
    assertNoLeak(r);
}

// ===========================================================================
// ROW 2 — SCOPE CONTROL: the LIVE SPECIALIZATION's own degrade keeps its
// warning. Before the fix this program emitted TWO #2491 lines (the dead
// TEMPLATE's copy and the live SPECIALIZATION's copy); after the fix it
// emits exactly ONE — the live one. This row is what proves the fix did not
// silence the diagnostic wholesale: it silenced the DEAD copy and left the
// LIVE copy alone.
//
// It also pins the OTHER half of #2491: the degraded return is STILL the
// zero/null fallback (the program prints `0`), so the fix did not trade the
// warning for a different value.
//
// RED on the base (two `internal:` lines), GREEN with the fix.
// ===========================================================================
BEZEL_TEST(codegen_generic_template_return_degrade_10577,
           live_specialization_return_degrade_still_emits_one_diagnostic) {
    Compiled c = compileInProcess(kSpecializationProgram);
    if (c.rejected) dump(c);
    BEZEL_EXPECT_FALSE(c.rejected);
    BEZEL_EXPECT_EQ(count2491(c), 1);
    // And it is the ONLY `internal:` diagnostic: the specialization's
    // `this.V[0]` on an `int` has no indexer to dispatch to, and it produces
    // no other internal note.
    BEZEL_EXPECT_EQ(countInternal(c), 1);

    // The zero/null fallback survives the fix (#2491's other half).
    JitResult r = runAot(kSpecializationProgram);
    if (!r.ran) {
        dump(c);
        std::fprintf(stderr, "  AOT: %s\n", diagnosticText(r).c_str());
    }
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("0\n"));
    assertNoLeak(r);
}
