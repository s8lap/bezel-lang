// Spec-derived regression tests for #9461 — an `owned` COLLECTION parameter
// ADOPTED by a `using var` inside the callee is disposed TWICE on the throw
// edge (ASan double-free in `bz_array_free`).
//
// ── THE RULE ───────────────────────────────────────────────────────────────
// Bezel_Language_Spec.md §28.3.10 "Owned-local discharge requirement"
// (v0.360), verbatim:
//
//   "An owned local is disposed exactly once on every control-flow path."
//
// and §28.3.10 "Exception-path discharge" (v0.360), verbatim:
//
//   "Owned locals and owned parameters that are live when an exception
//    propagates out of their enclosing block are disposed implicitly during
//    stack unwinding: the compiler treats every owned local and owned
//    parameter as if it were wrapped in an implicit `try`/`finally` whose
//    `finally` disposes the value if it is still owned (not already
//    moved-from and not already explicitly disposed)."
//
// §28.8.1 "The `move` expression" (v0.360), on the identifier-operand form:
//
//   "The identifier-operand form `move x` — `x` a named local binding, an
//    `owned` parameter … — is the same verb at a named operand: [K3.4]'s
//    marked transfer."
//
// and §28.10 "`using var`" (v0.360):
//
//   "`using var` declares a local that is disposed when the enclosing block
//    ends."
//
// Read together, the four clauses decide the whole shape: after
// `using var hold := move x;` the parameter is MOVED-FROM — it is "not
// already moved-from" no longer, so the §28.3.10 implicit `try`/`finally`
// must NOT dispose it — and the obligation belongs to `hold`, whose §28.10
// scope-end disposal fires on the normal exit AND on the unwinding edge.
// Exactly ONE disposal may fire on the throw edge: `hold`'s.
//
// §28.11 "Collection element ownership" (v0.360) adds the owning family's
// cascade: the container's disposal cascades into its elements, so a second
// disposal of the container re-disposes the already-disposed elements.
//
// ── THE DEFECT ─────────────────────────────────────────────────────────────
// `Emitter::registerUnwindOwnedParam` (src/codegen/LlvmBackend_Setup.cpp)
// registers the §28.3.10 exception-path cover for an `owned` COLLECTION
// parameter as a `releaseOnUnwindOnly` entry (the collection arm of
// `emitDisposals` skips it on the normal exit, so it is the unwind-edge
// disposal and nothing else). The CLASS / INTERFACE arm of the same function
// registers the identical cover as `unwindOnly` — but only after asking
// `unwindIneligible_`, the `UnwindIneligibleWalker`'s verdict that the
// parameter's slot was CONSUMED. The collection arm never asked: a parameter
// whose value was moved into a `using var` (or into a plain `var`) kept its
// unwind-edge entry, so on the throw edge BOTH the `using var`'s scope-end
// disposal and the parameter's entry freed the same container.
//
// The move does not hide it: the local-declaration initializer path never
// nulls the source slot (`nullTransferredOwnedLocalSlot` is reached only from
// the CALL-argument and ASSIGNMENT paths), so the parameter's slot still held
// the container when the unwind edge reached it.
//
// MEASURED on the base (r30-c1), `bezelc --sanitize=address`, 200
// iterations:
//   * the collection-LITERAL spelling (`var arr: Array<IRank> := [b.f!];`)
//     — "attempting double-free" in `bz_array_free`
//     (src/runtime/bezel_runtime_collections.cpp:1110);
//   * the `new Array` twin — the identical report;
//   * the plain-`var` sibling (`var y := move x;`) — the identical report;
//   * the OWNING family (`owned OwningArray<Cell>`) — the same double
//     dispose, surfacing as a SEGV in the element cascade
//     (`bz$elemDispose`), because the second cascade re-disposes the
//     already-disposed elements.
//
// The `owned` CLASS parameter twin (`owned Cell` + `using var hold := move
// x;` + throw) is CLEAN on the base — the class arm's `unwindIneligible_`
// gate is what saves it. That is the differential control that pins the
// defect on the COLLECTION arm.
//
// ── WHY THE COVER STAYS, AND WHERE THE NULL IS WRITTEN ─────────────────────
// The obvious "fix" — dropping the cover whenever the walker says the slot
// was consumed — is what the first attempt at this fix did (commit
// a131957ec), and the non-author review REJECTED it: `UnwindIneligibleWalker`
// is FLOW-INSENSITIVE, so a throw BEFORE the adoption (or on a path that
// never reaches it) found no cover at all and the container LEAKED. The
// cover is the §28.3.10 discharge and must exist for the whole body.
//
// The right place to answer "is it still owned?" is the TRANSFER: the
// binding-position transfer `using var hold := move x;` / `var y := move x;`
// now NULLS the source slot, so the parameter's cover reads null on the
// throwing edge AFTER the transfer and skips, while a throw BEFORE the
// transfer still finds the parameter live and disposes it. Both edges are
// exactly-once.
//
// The transfer is ONE verb spelled TWO ways — the #1962 `owned` binding
// marker (`var y := owned x;`) and its §28.3.7 `move` spelling
// (`var y := move x;`) — and only the marker nulled the source. THAT
// asymmetry was the defect.
//
// ── ORACLE ─────────────────────────────────────────────────────────────────
// Every accept case uses `runAotChecked` (per-program ASan/LSan, per
// tests/README.md): a double free / double dispose is an ASan abort and a
// missing disposal is an LSan direct leak, and either flips `r.ran` to
// false. The exit code additionally pins that the program computed the right
// answer, so a vacuous "it exited 0" cannot certify the path.
//
// The rows that CANNOT be expressed by the conformance corpus are the
// runtime-memory controls: a corpus case decides a COMPILE verdict, not an
// ASan outcome, so the non-throwing path, the class twin and the five
// review probes stay here as this suite's boundary controls. Each is red
// under the plausible wrong fix the commit body names.

#include <cstddef>
#include <string>

#include "support/aot_support.hpp"  // runAotChecked — AOT + ASan/LSan oracle
#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

// Every diagnostic the harness produced, concatenated — the sanitizer report
// the AOT harness embeds in the diagnostic message when ASan / LSan fires.
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

int countOccurrences(const std::string& hay, const std::string& needle) {
    int n = 0;
    for (std::size_t p = hay.find(needle); p != std::string::npos;
         p = hay.find(needle, p + needle.size()))
        ++n;
    return n;
}

// The program ran to completion: it compiled, the sanitizer leg really ran
// (a toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the expected output, and
// neither AddressSanitizer nor the runtime's §28.9 over-release check fired.
// `runAotChecked` reports an abort and any sanitizer report as `ran == false`.
void didNotCrash(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_TRUE(r.stdoutText.find(out) != std::string::npos);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    const unsigned long long leakedAllocations = sawSummary ? leakedAllocs : 0ull;
    const unsigned long long leakedByteCount = sawSummary ? leakedBytes : 0ull;
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocations
                  << " allocation(s) / " << leakedByteCount
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(leakedAllocations, 0ull);
    BEZEL_EXPECT_EQ(leakedByteCount, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

void expectClean(const JitResult& r, int exitCode, const std::string& out) {
    didNotCrash(r, exitCode, out);
    assertNoLeak(r);
}

// A class with a DESTRUCTOR, so the §28.4 / §28.11 cascade is OBSERVABLE
// (the destructor marker counts the disposals) instead of merely inferred
// from the sanitizer.
const char* kCellDecls =
    "module M; import System; "
    "class Cell "
    "  public V: int; "
    "  public constructor(v: int) V := v; end constructor; "
    "  destructor Console.WriteLine($\"D{V}\"); end destructor; "
    "end Cell; ";

}  // namespace

// ===========================================================================
// (1) THE ISSUE'S OWN REPRO — the COLLECTION-LITERAL spelling. The literal
//     local is Owned (§28.3.4's producers table), so it is moved into the
//     callee, the callee adopts it with `using var`, and the throw edge
//     disposes the container twice.
//
//     WITHOUT the fix: ASan "attempting double-free" in `bz_array_free`
//     (src/runtime/bezel_runtime_collections.cpp:1110) → `r.ran` false.
// ===========================================================================
BEZEL_TEST(codegen_owned_collection_param_adoption_throw_dispose_9461,
           issue_repro_literal_array_param_adopted_by_using_var_spec_28_3) {
    JitResult r = runAotChecked(
        "module M; import System; "
        "interface IRank method Rank(): int; end IRank; "
        "class Pt: IRank "
        "  public v: int; "
        "  public constructor(v: int) this.v := v; end constructor; "
        "  public method Rank(): int return v; end Rank; "
        "end Pt; "
        "class Box "
        "  public owned f: Pt?; "
        "  public constructor() this.f := null; end constructor; "
        "end Box; "
        "public class Program "
        "  public static method Take(x: owned Array<IRank>): int "
        "    using var hold := move x; "
        "    if hold.Count > 0 then throw new ArgumentException(\"x\"); end if; "
        "    return 0; "
        "  end Take; "
        "  public static method Main(): int "
        "    var i := 0; var acc := 0; "
        "    while i < 200 do "
        "      var b := new Box(); b.f := new Pt(3); "
        "      var arr: Array<IRank> := [b.f!]; "
        "      try acc := acc + Take(move arr); "
        "      catch ArgumentException => acc := acc + 1; end try; "
        "      i := i + 1; "
        "    end while; "
        "    Console.WriteLine($\"acc={acc}\"); "
        "    return 0; "
        "  end Main; "
        "end Program; ");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    // The 200 throw edges were all taken and all caught.
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_TRUE(r.stdoutText.find("acc=200") != std::string::npos);
}

// ===========================================================================
// (2) THE `new Array` TWIN of (1) — the same shape with the array built by
//     `new` instead of by a collection literal. This row does NOT depend on
//     the collection-literal admission of #8498, so it pins the defect on
//     its own: the pre-existing `new Array` spelling double-frees on the
//     base too (MEASURED on r30-c1).
// ===========================================================================
BEZEL_TEST(codegen_owned_collection_param_adoption_throw_dispose_9461,
           owned_new_array_twin_adopted_by_using_var_spec_28_3) {
    JitResult r = runAotChecked(
        std::string("module M; import System; ") +
        "interface IRank method Rank(): int; end IRank; "
        "class Pt: IRank "
        "  public v: int; "
        "  public constructor(v: int) this.v := v; end constructor; "
        "  public method Rank(): int return v; end Rank; "
        "end Pt; "
        "class Box "
        "  public owned f: Pt?; "
        "  public constructor() this.f := null; end constructor; "
        "end Box; "
        "public class Program "
        "  public static method Take(x: owned Array<IRank>): int "
        "    using var hold := move x; "
        "    if hold.Count > 0 then throw new ArgumentException(\"x\"); end if; "
        "    return 0; "
        "  end Take; "
        "  public static method Main(): int "
        "    var i := 0; var acc := 0; "
        "    while i < 200 do "
        "      var b := new Box(); b.f := new Pt(3); "
        "      var arr := new Array<IRank>(); arr.Add(b.f!); "
        "      try acc := acc + Take(move arr); "
        "      catch ArgumentException => acc := acc + 1; end try; "
        "      i := i + 1; "
        "    end while; "
        "    Console.WriteLine($\"acc={acc}\"); "
        "    return 0; "
        "  end Main; "
        "end Program; ");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_TRUE(r.stdoutText.find("acc=200") != std::string::npos);
}

// ===========================================================================
// (3) THE OWNING FAMILY — `owned OwningArray<Cell>`. The same double
//     dispose, but the container's `Dispose()` CASCADES into its elements
//     (§28.11), so the second cascade re-disposes the already-disposed
//     element: on the base this is an ASan SEGV in `bz$elemDispose` rather
//     than a clean double-free of the array header.
//
//     The destructor marker counts the §28.11 cascade: exactly one
//     disposal per element per iteration (200), never two.
// ===========================================================================
BEZEL_TEST(codegen_owned_collection_param_adoption_throw_dispose_9461,
           owned_owning_array_param_adopted_by_using_var_cascades_once_spec_28_11) {
    JitResult r = runAotChecked(
        std::string(kCellDecls) +
        "public class Program "
        "  public static method Take(x: owned OwningArray<Cell>): int "
        "    using var hold := move x; "
        "    if hold.Count > 0 then throw new ArgumentException(\"x\"); end if; "
        "    return 0; "
        "  end Take; "
        "  public static method Main(): int "
        "    var i := 0; var acc := 0; "
        "    while i < 200 do "
        "      var arr := new OwningArray<Cell>(); arr.Add(new Cell(3)); "
        "      try acc := acc + Take(move arr); "
        "      catch ArgumentException => acc := acc + 1; end try; "
        "      i := i + 1; "
        "    end while; "
        "    Console.WriteLine($\"acc={acc}\"); "
        "    return 0; "
        "  end Main; "
        "end Program; ");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_TRUE(r.stdoutText.find("acc=200") != std::string::npos);
    // The §28.11 cascade fired exactly once per element (not zero — a leak;
    // not twice — the double dispose).
    BEZEL_EXPECT_EQ(countOccurrences(r.stdoutText, "D3"), 200);
}

// ===========================================================================
// (4) BOUNDARY CONTROL — the NON-THROWING path of (2). GREEN on the base and
//     on the fix: the parameter is adopted and the callee returns normally,
//     so the §28.3 discharge happens on the NORMAL edge only.
//
//     A conformance-corpus case cannot express it (a corpus case decides a
//     COMPILE verdict, not an ASan outcome), so it stays here as a boundary
//     control. It is RED under the plausible wrong fix this commit's body
//     names: dropping the collection arm's `releaseOnUnwindOnly` gate
//     (#3036's) would let the parameter's entry fire on the NORMAL edge as
//     well, and the container would be freed twice on that edge instead.
// ===========================================================================
BEZEL_TEST(codegen_owned_collection_param_adoption_throw_dispose_9461,
           non_throwing_path_adopted_by_using_var_disposes_once_spec_28_3) {
    JitResult r = runAotChecked(
        std::string("module M; import System; ") +
        "interface IRank method Rank(): int; end IRank; "
        "class Pt: IRank "
        "  public v: int; "
        "  public constructor(v: int) this.v := v; end constructor; "
        "  public method Rank(): int return v; end Rank; "
        "end Pt; "
        "class Box "
        "  public owned f: Pt?; "
        "  public constructor() this.f := null; end constructor; "
        "end Box; "
        "public class Program "
        "  public static method Take(x: owned Array<IRank>): int "
        "    using var hold := move x; "
        "    if hold.Count < 0 then throw new ArgumentException(\"x\"); end if; "
        "    return hold.Count; "
        "  end Take; "
        "  public static method Main(): int "
        "    var i := 0; var acc := 0; "
        "    while i < 200 do "
        "      var b := new Box(); b.f := new Pt(3); "
        "      var arr := new Array<IRank>(); arr.Add(b.f!); "
        "      acc := acc + Take(move arr); "
        "      i := i + 1; "
        "    end while; "
        "    Console.WriteLine($\"acc={acc}\"); "
        "    return 0; "
        "  end Main; "
        "end Program; ");
    expectClean(r, 0, "acc=200");
}

// ===========================================================================
// (5) BOUNDARY CONTROL — the OWNED NON-COLLECTION CLASS PARAM twin of (4):
//     an `owned Cell` parameter adopted by a `using var`, on the throw edge.
//     GREEN on the base and on the fix — the class arm of
//     `registerUnwindOwnedParam` already consults `unwindIneligible_`, so
//     the class twin was never affected. This row is the DIFFERENTIAL
//     CONTROL that pins the defect on the COLLECTION arm.
//
//     A conformance-corpus case cannot express it (it is a runtime-memory
//     outcome), so it stays here as a boundary control. It is RED under the
//     plausible wrong fix this commit's body names: REMOVING the class
//     arm's existing `unwindIneligible_` gate (or applying the collection
//     arm's new gate to the class arm) would let the class parameter's
//     unwind entry fire alongside the `using var`'s, and the object would
//     be destroyed twice.
// ===========================================================================
BEZEL_TEST(codegen_owned_collection_param_adoption_throw_dispose_9461,
           owned_class_param_twin_adopted_by_using_var_disposes_once_spec_28_3) {
    JitResult r = runAotChecked(
        std::string(kCellDecls) +
        "public class Program "
        "  public static method Take(x: owned Cell): int "
        "    using var hold := move x; "
        "    if hold.V > 0 then throw new ArgumentException(\"x\"); end if; "
        "    return 0; "
        "  end Take; "
        "  public static method Main(): int "
        "    var i := 0; var acc := 0; "
        "    while i < 200 do "
        "      try acc := acc + Take(move new Cell(3)); "
        "      catch ArgumentException => acc := acc + 1; end try; "
        "      i := i + 1; "
        "    end while; "
        "    Console.WriteLine($\"acc={acc}\"); "
        "    return 0; "
        "  end Main; "
        "end Program; ");
    expectClean(r, 0, "acc=200");
    // The class was destroyed exactly once per iteration (not zero — a leak;
    // not twice — the double dispose).
    BEZEL_EXPECT_EQ(countOccurrences(r.stdoutText, "D3"), 200);
}

// ===========================================================================
// (6)-(10) THE NON-AUTHOR REVIEW'S OWN PROBES (review r43-rev-m184-9461).
//
//     The review REJECTED the first attempt at this fix (commit a131957ec)
//     with this finding: the fix suppressed the §28.3.10 cover of a DISCHARGED
//     `owned` collection parameter whenever `UnwindIneligibleWalker` had
//     marked the slot CONSUMED — a FLOW-INSENSITIVE verdict. A throw BEFORE
//     the adoption (or on a path that never reaches it) then found NO cover
//     at all and the container LEAKED, regressing #3036.
//
//     The five rows below are the reviewer's five leak probes, kept verbatim
//     in shape (`q01` / `q03` / `q08` / `q09` / `q14`):
//
//       (6) q01 — a throw BEFORE the `using var hold := move x;` adoption.
//       (7) q03 — the adoption on one branch, the throw on the other.
//       (8) q08 — the call-argument consume `Sink(move x)` on one branch,
//                  the throw on the other.
//       (9) q09 — the plain-`var` sibling `var y := move x;`, throw BEFORE.
//      (10) q14 — the OWNING family (`owned OwningArray<Cell>`), throw BEFORE.
//
//     Each is GREEN on the base and RED on the rejected commit a131957ec (the
//     container leaks: LSan "detected memory leaks", 200 iterations). They are
//     the regression fence for the review's finding, and each is a §28.3.10
//     "disposes the value if it is still owned" row: the parameter is still
//     OWNED on the throwing edge, so the implicit `try`/`finally` must
//     dispose it — exactly once.
//
//     The oracle is the same pair the rest of this file uses: no ASan report
//     (a double free is an abort) and no LSan summary (a missing disposal is
//     a direct leak).
// ===========================================================================

// (6) q01 — the throw PRECEDES the adoption, so the adoption never runs and
//     the parameter is still owned when the exception propagates.
BEZEL_TEST(codegen_owned_collection_param_adoption_throw_dispose_9461,
           throw_before_the_adoption_disposes_the_parameter_once_spec_28_3) {
    JitResult r = runAotChecked(
        std::string("module M; import System; ") +
        "public class Program "
        "  public static method Take(x: owned Array<int>, c: bool): int "
        "    if c then throw new ArgumentException(\"x\"); end if; "
        "    using var hold := move x; "
        "    return hold.Count; "
        "  end Take; "
        "  public static method Main(): int "
        "    var i := 0; var acc := 0; "
        "    while i < 200 do "
        "      var arr := new Array<int>(); arr.Add(3); "
        "      try acc := acc + Take(move arr, true); "
        "      catch ArgumentException => acc := acc + 1; end try; "
        "      i := i + 1; "
        "    end while; "
        "    Console.WriteLine($\"acc={acc}\"); "
        "    return 0; "
        "  end Main; "
        "end Program; ");
    expectClean(r, 0, "acc=200");
}

// (7) q03 — the adoption is on ONE branch and the throw on the OTHER: the
//     path that throws never reaches the transfer, so the cover must still be
//     there on that path.
BEZEL_TEST(codegen_owned_collection_param_adoption_throw_dispose_9461,
           throw_on_the_branch_that_never_adopts_disposes_once_spec_28_3) {
    JitResult r = runAotChecked(
        std::string("module M; import System; ") +
        "public class Program "
        "  public static method Take(x: owned Array<int>, c: bool): int "
        "    if c then "
        "      using var hold := move x; "
        "      return hold.Count; "
        "    else "
        "      throw new ArgumentException(\"x\"); "
        "    end if; "
        "  end Take; "
        "  public static method Main(): int "
        "    var i := 0; var acc := 0; "
        "    while i < 200 do "
        "      var arr := new Array<int>(); arr.Add(3); "
        "      try acc := acc + Take(move arr, false); "
        "      catch ArgumentException => acc := acc + 1; end try; "
        "      i := i + 1; "
        "    end while; "
        "    Console.WriteLine($\"acc={acc}\"); "
        "    return 0; "
        "  end Main; "
        "end Program; ");
    expectClean(r, 0, "acc=200");
}

// (8) q08 — the CONSUME is the call-argument spelling (`Sink(move x)`), on
//     one branch, with the throw on the other: the callee's own §28.3.10
//     cover is the only disposer on the throwing path.
BEZEL_TEST(codegen_owned_collection_param_adoption_throw_dispose_9461,
           throw_on_the_branch_that_never_consumes_disposes_once_spec_28_3) {
    JitResult r = runAotChecked(
        std::string("module M; import System; ") +
        "public class Program "
        "  public static method Sink(y: owned Array<int>): int "
        "    return y.Count; "
        "  end Sink; "
        "  public static method Take(x: owned Array<int>, c: bool): int "
        "    if c then return Sink(move x); end if; "
        "    throw new ArgumentException(\"x\"); "
        "  end Take; "
        "  public static method Main(): int "
        "    var i := 0; var acc := 0; "
        "    while i < 200 do "
        "      var arr := new Array<int>(); arr.Add(3); "
        "      try acc := acc + Take(move arr, false); "
        "      catch ArgumentException => acc := acc + 1; end try; "
        "      i := i + 1; "
        "    end while; "
        "    Console.WriteLine($\"acc={acc}\"); "
        "    return 0; "
        "  end Main; "
        "end Program; ");
    expectClean(r, 0, "acc=200");
}

// (9) q09 — the plain-`var` sibling of the adoption (`var y := move x;`),
//     with the throw BEFORE it.
BEZEL_TEST(codegen_owned_collection_param_adoption_throw_dispose_9461,
           throw_before_the_plain_var_move_disposes_the_parameter_once_spec_28_3) {
    JitResult r = runAotChecked(
        std::string("module M; import System; ") +
        "public class Program "
        "  public static method Take(x: owned Array<int>, c: bool): int "
        "    if c then throw new ArgumentException(\"x\"); end if; "
        "    var y := move x; "
        "    return y.Count; "
        "  end Take; "
        "  public static method Main(): int "
        "    var i := 0; var acc := 0; "
        "    while i < 200 do "
        "      var arr := new Array<int>(); arr.Add(3); "
        "      try acc := acc + Take(move arr, true); "
        "      catch ArgumentException => acc := acc + 1; end try; "
        "      i := i + 1; "
        "    end while; "
        "    Console.WriteLine($\"acc={acc}\"); "
        "    return 0; "
        "  end Main; "
        "end Program; ");
    expectClean(r, 0, "acc=200");
}

// (10) q14 — the OWNING family (`owned OwningArray<Cell>`) with the throw
//      BEFORE the adoption. The §28.11 cascade is observable through the
//      destructor marker: exactly one cascade per element per iteration
//      (200), never zero (a leak) and never two (the double dispose).
BEZEL_TEST(codegen_owned_collection_param_adoption_throw_dispose_9461,
           throw_before_the_owning_array_adoption_cascades_once_spec_28_11) {
    JitResult r = runAotChecked(
        std::string(kCellDecls) +
        "public class Program "
        "  public static method Take(x: owned OwningArray<Cell>, c: bool): int "
        "    if c then throw new ArgumentException(\"x\"); end if; "
        "    using var hold := move x; "
        "    return hold.Count; "
        "  end Take; "
        "  public static method Main(): int "
        "    var i := 0; var acc := 0; "
        "    while i < 200 do "
        "      var arr := new OwningArray<Cell>(); arr.Add(new Cell(3)); "
        "      try acc := acc + Take(move arr, true); "
        "      catch ArgumentException => acc := acc + 1; end try; "
        "      i := i + 1; "
        "    end while; "
        "    Console.WriteLine($\"acc={acc}\"); "
        "    return 0; "
        "  end Main; "
        "end Program; ");
    expectClean(r, 0, "acc=200");
    BEZEL_EXPECT_EQ(countOccurrences(r.stdoutText, "D3"), 200);
}
