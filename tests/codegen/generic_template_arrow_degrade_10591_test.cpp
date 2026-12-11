// Spec-derived regression test for issue #10591 — the UNSPECIALIZED generic
// TEMPLATE's ARROW-BODY and EXPRESSION-GETTER degrades must be SILENT, and
// the `internal:` #2491 diagnostic is for LIVE lowerings.
//
// This is the #10577 sibling. #10577 gated the RETURN-STATEMENT face of the
// dead template's degrade (`return expr;` — src/codegen/LlvmBackend_Stmts.cpp)
// on `!emittingGenericTemplateBody_`. #10591 names the TWO remaining faces of
// the same statement, and both were still ungated:
//
//   * the ARROW-BODY face — `public method Read(): int => this.V[0];`
//     (src/codegen/LlvmBackend_Setup.cpp, `emitFunctionBody`'s arrow arm);
//   * the EXPRESSION-GETTER face — `get => this.V[0];`
//     (src/codegen/LlvmBackend_Assign.cpp, `ensurePropertyAccessorFn`'s
//     expression-getter arm).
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
// WHAT THE DEFECT WAS. #2491's note exists to expose a lowering failure that
// CAN MATTER: the degrade itself is SILENT (a zero/null fallback), so the
// diagnostic is the only signal that a live lowering failed.
//
// In the UNSPECIALIZED TEMPLATE body it cannot matter. A generic body's
// template is written against the ABSTRACT type parameter: `this.V[0]` on a
// bare `T` has no indexer to lower to (the erased receiver is the
// placeholder, not an object pointer), so the template's value ALWAYS
// degrades — while the SPECIALIZATION (what the live call actually binds)
// lowers the same expression correctly. The issue's repro prints `10` and
// exits 0; the warning it emitted was about code that never runs.
//
// ⚠ THE TWO FACES NEED TWO DIFFERENT PREDICATES, and that was measured, not
// assumed:
//
//   * the ARROW-BODY face is a METHOD body, so `emitFunctionBody` raises
//     `emittingGenericTemplateBody_` for it — #10577's own gate applies
//     verbatim.
//   * the EXPRESSION-GETTER face is an ACCESSOR body and that flag is NOT
//     raised on that path (measured: FALSE at the report site), so the getter
//     face asks its OWN question — "is this the SHARED/ERASED accessor of a
//     GENERIC class?" — with the shape the block-getter twin and #2944's
//     narrow coercion already use: the memo key's specialization tag is 0
//     (the SHARED/ERASED accessor) AND the owner class is generic.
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
// for the sibling gates. `DiagnosticEngine::report` records EVERY severity
// (src/support/Diagnostic.cpp), so the codegen's Warning lands in the test's
// engine and the row can assert its presence AND its absence. The AOT
// `runAot` oracle is used for the VALUE channel only (and for the sanitizer
// leg).
//
// ROWS (each is pinned here; each is RED on the base):
//
//   1. positive  ARROW   the template's arrow body ⇒ NO `internal:`
//                      diagnostic at all, and the program still prints `2000`
//                      (200 iterations of the live specialization's read) and
//                      exits 0
//   2. positive  GETTER  the template's expression getter ⇒ NO `internal:`
//                      diagnostic at all, and the program still prints `2000`
//                      and exits 0
//   3. scope ctrl ARROW   the LIVE per-instantiation CLONE's own degrade ⇒
//                      still exactly ONE #2491 diagnostic (the dead copy is
//                      gone, the live copy is not), and the degraded value is
//                      still the zero/null fallback (that program prints `0`)
//   4. scope ctrl GETTER  the LIVE per-instantiation ACCESSOR's own degrade ⇒
//                      still exactly ONE #2491 diagnostic, and the degraded
//                      value is still the zero/null fallback (`0`)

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

// (1) THE ISSUE'S LITERAL REPRO, arrow face: a generic class whose type
// parameter is bounded by an interface with an INDEXER, and a method whose
// ARROW BODY returns an index read through it. The instantiation at `Holder`
// is what runs, and it lowers correctly (the program prints `2000` over 200
// iterations); only the DEAD template's copy degrades.
//
// The 200-iteration loop is the LEAK leg: it exercises the LIVE
// specialization 200 times, so LeakSanitizer has the per-instantiation path
// in view for the whole run, not for a single call.
const char* kArrowTemplateProgram =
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
    "  public method Read(): int => this.V[0];\n"
    "end Box;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var b := new Box<Holder>(new Holder());\n"
    "    var total := 0;\n"
    "    for var i in 0..<200 do\n"
    "      total := total + b.Read();\n"
    "    end;\n"
    "    Console.WriteLine(total);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// (2) THE ISSUE'S LITERAL REPRO, getter face: the same generic class, with
// an EXPRESSION-BODIED property getter whose body is the same index read.
// The getter's `=> expr` body bypasses `emitReturn` and calls `CreateRet`
// directly, so it carries its OWN copy of the #2491 note — a separate emit
// site, which is why #10577's gate could not reach it.
const char* kGetterTemplateProgram =
    "module P2; import System;\n"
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
    "  public property First: int\n"
    "    get => this.V[0];\n"
    "  end First;\n"
    "end Box;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var b := new Box<Holder>(new Holder());\n"
    "    var total := 0;\n"
    "    for var i in 0..<200 do\n"
    "      total := total + b.First;\n"
    "    end;\n"
    "    Console.WriteLine(total);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// (3) THE SCOPE CONTROL — ARROW face. The SAME generic class, but the method
// is VIRTUAL and the class implements an interface, so the live call binds
// the PER-INSTANTIATION CLONE (`buildSpecializedMethodFn`) — which is LIVE
// code and whose own degrade must keep its warning. The clone is reached
// through the interface, at an instantiation (`int`) whose type has no
// indexer, so the clone's own `this.V[0]` degrades too.
//
// MEASURED on the base (r30-c1): this program emitted TWO #2491 lines (the
// dead TEMPLATE's copy and the live CLONE's copy); after the fix it emits
// exactly ONE — the live one.
const char* kArrowLiveCloneProgram =
    "module P3; import System;\n"
    "public interface IReader\n"
    "  method Read(): int;\n"
    "end IReader;\n"
    "public class Box<T>: IReader\n"
    "  public V: T;\n"
    "  public constructor(v: T) this.V := v; end constructor;\n"
    "  public virtual method Read(): int => this.V[0];\n"
    "end Box;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var b := new Box<int>(7);\n"
    "    var r: IReader := b;\n"
    "    Console.WriteLine(r.Read());\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// (4) THE SCOPE CONTROL — GETTER face. The SAME generic class, but the
// property is VIRTUAL and the class implements an interface, so the live
// call binds the PER-INSTANTIATION ACCESSOR (`buildSpecializedAccessorFn`,
// which mints the specialization tag the memo key carries) — LIVE code whose
// own degrade must keep its warning.
//
// MEASURED on the base (r30-c1): this program emitted TWO #2491 lines (the
// dead TEMPLATE's copy under the SHARED tag 0, and the live ACCESSOR's copy
// under its own non-zero tag); after the fix it emits exactly ONE — the live
// one.
const char* kGetterLiveAccessorProgram =
    "module P4; import System;\n"
    "public interface IFirst\n"
    "  property First: int;\n"
    "end IFirst;\n"
    "public class Box<T>: IFirst\n"
    "  public V: T;\n"
    "  public constructor(v: T) this.V := v; end constructor;\n"
    "  public virtual property First: int\n"
    "    get => this.V[0];\n"
    "    set => do value := 0; end;\n"
    "  end First;\n"
    "end Box;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var b := new Box<int>(7);\n"
    "    var i: IFirst := b;\n"
    "    Console.WriteLine(i.First);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

}  // namespace

// ===========================================================================
// ROW 1 — POSITIVE (ARROW-BODY): the generic TEMPLATE's arrow body must NOT
// emit the `internal:` diagnostic. Before the fix this program emitted
// exactly ONE `internal:` line (the template's #2491 warning); after the fix
// it emits NONE. The program is CORRECT on both arms — it prints `2000` —
// which is precisely why the diagnostic was the wrong thing to emit.
//
// RED on the base (one `internal:` line), GREEN with the fix.
// ===========================================================================
BEZEL_TEST(codegen_generic_template_arrow_degrade_10591,
           template_body_arrow_degrade_emits_no_internal_diagnostic) {
    Compiled c = compileInProcess(kArrowTemplateProgram);
    if (c.rejected) dump(c);
    BEZEL_EXPECT_FALSE(c.rejected);
    // The exact needle: no #2491 report for the template's dead arrow body.
    BEZEL_EXPECT_EQ(count2491(c), 0);
    // The stronger form: no `internal:` diagnostic AT ALL for this program.
    BEZEL_EXPECT_EQ(countInternal(c), 0);

    // The VALUE channel, through the real AOT path: the SPECIALIZATION is
    // what runs, so the element read is still `10` on every iteration and the
    // program exits 0. (The value is the same before and after the fix — the
    // fix silences a diagnostic about dead code, it does not change what the
    // live code computes.)
    JitResult r = runAot(kArrowTemplateProgram);
    if (!r.ran) {
        dump(c);
        std::fprintf(stderr, "  AOT: %s\n", diagnosticText(r).c_str());
    }
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("2000\n"));
    assertNoLeak(r);
}

// ===========================================================================
// ROW 2 — POSITIVE (EXPRESSION-GETTER): the generic TEMPLATE's expression
// getter must NOT emit the `internal:` diagnostic either. This face is a
// SEPARATE emit site from row 1's — the getter's `=> expr` body bypasses
// `emitReturn` — so it needed its own predicate and its own row.
//
// RED on the base (one `internal:` line), GREEN with the fix.
// ===========================================================================
BEZEL_TEST(codegen_generic_template_arrow_degrade_10591,
           template_body_expression_getter_emits_no_internal_diagnostic) {
    Compiled c = compileInProcess(kGetterTemplateProgram);
    if (c.rejected) dump(c);
    BEZEL_EXPECT_FALSE(c.rejected);
    BEZEL_EXPECT_EQ(count2491(c), 0);
    BEZEL_EXPECT_EQ(countInternal(c), 0);

    JitResult r = runAot(kGetterTemplateProgram);
    if (!r.ran) {
        dump(c);
        std::fprintf(stderr, "  AOT: %s\n", diagnosticText(r).c_str());
    }
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("2000\n"));
    assertNoLeak(r);
}

// ===========================================================================
// ROW 3 — SCOPE CONTROL (ARROW-BODY): the LIVE per-instantiation CLONE's own
// degrade keeps its warning. Before the fix this program emitted TWO #2491
// lines (the dead TEMPLATE's copy and the live CLONE's copy); after the fix it
// emits exactly ONE — the live one. This row is what proves the fix did not
// silence the diagnostic wholesale: it silenced the DEAD copy and left the
// LIVE copy alone.
//
// It also pins the OTHER half of #2491: the degraded value is STILL the
// zero/null fallback (the program prints `0`), so the fix did not trade the
// warning for a different value.
//
// RED on the base (two `internal:` lines), GREEN with the fix.
// ===========================================================================
BEZEL_TEST(codegen_generic_template_arrow_degrade_10591,
           live_clone_arrow_degrade_still_emits_one_diagnostic) {
    Compiled c = compileInProcess(kArrowLiveCloneProgram);
    if (c.rejected) dump(c);
    BEZEL_EXPECT_FALSE(c.rejected);
    BEZEL_EXPECT_EQ(count2491(c), 1);
    // And it is the ONLY `internal:` diagnostic: the clone's `this.V[0]` on an
    // `int` has no indexer to dispatch to, and it produces no other internal
    // note.
    BEZEL_EXPECT_EQ(countInternal(c), 1);

    // The zero/null fallback survives the fix (#2491's other half).
    JitResult r = runAot(kArrowLiveCloneProgram);
    if (!r.ran) {
        dump(c);
        std::fprintf(stderr, "  AOT: %s\n", diagnosticText(r).c_str());
    }
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("0\n"));
    assertNoLeak(r);
}

// ===========================================================================
// ROW 4 — SCOPE CONTROL (EXPRESSION-GETTER): the LIVE per-instantiation
// ACCESSOR's own degrade keeps its warning. Before the fix this program
// emitted TWO #2491 lines (the dead TEMPLATE's copy under the SHARED tag 0
// and the live ACCESSOR's copy under its own non-zero tag); after the fix it
// emits exactly ONE — the live one.
//
// This row is the one that pins the getter face's NARROW predicate: the
// shared/erased accessor of a generic class is silent, but the
// per-instantiation accessor of the SAME class keeps its warning.
//
// RED on the base (two `internal:` lines), GREEN with the fix.
// ===========================================================================
BEZEL_TEST(codegen_generic_template_arrow_degrade_10591,
           live_accessor_getter_degrade_still_emits_one_diagnostic) {
    Compiled c = compileInProcess(kGetterLiveAccessorProgram);
    if (c.rejected) dump(c);
    BEZEL_EXPECT_FALSE(c.rejected);
    BEZEL_EXPECT_EQ(count2491(c), 1);
    BEZEL_EXPECT_EQ(countInternal(c), 1);

    JitResult r = runAot(kGetterLiveAccessorProgram);
    if (!r.ran) {
        dump(c);
        std::fprintf(stderr, "  AOT: %s\n", diagnosticText(r).c_str());
    }
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("0\n"));
    assertNoLeak(r);
}
