// Regression tests for #10557: a `Queue<T>` / `Stack<T>` COLLECTION LITERAL
// local was NEVER disposed at scope end — the `bz_array_t` the literal built
// leaked. The `Array<T>` / `Set<T>` / `Dictionary<K,V>` literal twins were
// already reclaimed; the borrowing STACK and QUEUE heads were not.
//
// THE DEFECT. `src/codegen/LlvmBackend_Setup.cpp`'s
// `isBorrowingArrayLiteralLocal` — the recognizer that admits a plain-`var`
// borrowing-Array LITERAL local into `borrowingArrayFreeEligible_`, the set
// whose scope-end `bz_array_free` reclaims the literal's backing — tested the
// collection's name-head for EXACTLY "Array". A `Stack<T>` / `Queue<T>` literal
// local therefore never entered that set, and `lowerLocalDecl`'s
// heap-collection-literal path (which EARLY-RETURNS, bypassing the general
// local-disposal registration) registered no scope-end reclaim for it.
//
// MEASURED on the base `r30-c1` (b5f331eff), one shot, under
// `bezelc --sanitize=address`:
//
//   var q: Queue<int> := [1, 2];    → 184 byte(s) leaked in 2 allocation(s)
//   var s: Stack<int> := [1, 2];    → 184 byte(s) leaked in 2 allocation(s)
//   var q: Queue<string> := [...];  → 248 byte(s) leaked in 2 allocation(s)
//   var a: Array<int> := [1, 2];    → clean     (the twin that WAS reclaimed)
//   var oq: OwningQueue<int> := …   → rejected at compile time (stdlib §4.11:
//                                     an owning collection needs a class element)
//   var q: Queue<int> := new Queue<int>();  → clean  (the `new` twin)
//   using var q: Queue<int> := [1, 2];      → clean  (the `using` twin)
//
// so the gap is the PLAIN-`var` LITERAL local of the two borrowing heads, and
// nothing else — the `new` spelling and the `using var` spelling of the SAME
// type are clean, exactly as #10557 measures.
//
// THE ORACLE. `runAotChecked` compiles the program with the generated-code
// AddressSanitizer/LSan leg ON (`opts.sanitizeAddress = true`), so a leak
// fails the row before the value assertion is even read; the rows also parse
// LSan's own "SUMMARY: AddressSanitizer: <bytes> byte(s) leaked in <n>
// allocation(s)." line and assert 0 / 0, so the failing row's log carries the
// NUMBER the leak oracle measured. Every row loops 200 times: a one-shot leak
// repro can hide under the sanitizer's noise floor.
//
// THE FIX. `isBorrowingArrayLiteralLocal` now admits the two missing
// borrowing heads — `Stack<T>` / `Queue<T>` (stdlib §4.11) — beside `Array<T>`.
// All three are `bz_array_t`-backed and BORROWING, so their scope-end reclaim
// is the SAME `bz_array_free(backing, elemDisposer)` the `Array` arm already
// emits, and the per-element disposer derivation in `lowerLocalDecl` reads the
// element type off the collection's own `genericArgs[0]` — head-independent.
// The OWNING family (`OwningStack` / `OwningQueue`) stays OUT: its literal
// local is discharged by the ownership pass's auto-drop, so admitting it here
// would give the slot TWO scope-end frees.
//
// SPEC: §28.9 (runtime-managed types — a trivial-dispose collection's backing
// is reclaimed with the instance), §28.11 (element-slot policy — the per-element
// disposer), §15.4 (collection literals), stdlib §4.11 (`Stack<T>`,
// `OwningStack<T>`, `Queue<T>`, `OwningQueue<T>`) — v0.361.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "support/aot_support.hpp"          // runAotChecked — ASan/LSan AOT harness
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

// Every diagnostic the harness produced, concatenated — the sanitizer report
// the AOT harness embeds in the diagnostic message when LSan fires.
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// THE PROGRAM RAN: it compiled, the sanitizer leg really ran (a toolchain
// SKIP fails the row instead of passing it silently), it exited normally with
// the program's own exit code and the exact expected output, and neither
// AddressSanitizer nor the runtime's §28.9 over-release check fired. A double
// free (which ASan reports as "attempting double-free") fails the row too.
void didNotCrash(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary = bezel::test::aot_detail::parseLeakSummary(
        text, leakedBytes, leakedAllocs);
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

// THE ISSUE'S REPRO, looped 200×: a plain `var` local bound to a `Queue<int>`
// collection LITERAL. The literal's `bz_array_t` must be reclaimed at the
// local's scope end, exactly like the `Array<int>` twin.
//
// RED on the base: 200 × 184 B = 36800 B in 400 allocations leaked.
// GREEN with the fix: prints 400, exits 0, leaks nothing.
// per §28.9, §28.11, §15.4, stdlib §4.11 (issue #10557)
BEZEL_TEST(queue_stack_collection_literal_disposal_leak_10557,
           queue_literal_local_reclaimed_200x_spec_28_9_15_4) {
    expectClean(
        runAotChecked(R"BZL(
module M; import System; import System.Collections.Generic;
class C
  public static method Main(): int
    var i := 0;
    var t := 0;
    while i < 200 do
      var q: Queue<int> := [1, 2];
      t := t + q.Count;
      i := i + 1;
    end;
    Console.WriteLine(t);
    return 0;
  end Main;
end C;
)BZL"),
        0, "400\n");
}

// THE OTHER HEAD: `Stack<T>` (stdlib §4.11) — the same shape, one row
// because each head's literal materialization is its own lowering.
//
// RED on the base: 200 × 184 B = 36800 B in 400 allocations leaked.
// per §28.9, §28.11, §15.4, stdlib §4.11 (issue #10557)
BEZEL_TEST(queue_stack_collection_literal_disposal_leak_10557,
           stack_literal_local_reclaimed_200x_spec_28_9_15_4) {
    expectClean(
        runAotChecked(R"BZL(
module M; import System; import System.Collections.Generic;
class C
  public static method Main(): int
    var i := 0;
    var t := 0;
    while i < 200 do
      var s: Stack<int> := [1, 2];
      t := t + s.Count;
      i := i + 1;
    end;
    Console.WriteLine(t);
    return 0;
  end Main;
end C;
)BZL"),
        0, "400\n");
}

// THE STRING-ELEMENT arm: a `Queue<string>` literal co-owns a +1 per string
// element (§28.11's *runtime-managed reference* row) — the literal's insert
// takes one (`litIsStrArr` → `emitStringRetain`) and the scope-end free must
// give it back (`stringElementReleaseThunk`). The elements here are COMPUTED
// strings (`i.ToString()`), so an unpaired take OR an unpaired release shows
// up as a leak.
//
// RED on the base: the backing leaks (248 B / iteration) and so do the
// strings it holds.
// per §28.9, §28.11, §15.4, stdlib §4.11 (issue #10557)
BEZEL_TEST(queue_stack_collection_literal_disposal_leak_10557,
           queue_string_element_literal_local_reclaimed_200x_spec_28_11) {
    expectClean(
        runAotChecked(R"BZL(
module M; import System; import System.Collections.Generic;
class C
  public static method Main(): int
    var i := 0;
    var t := 0;
    while i < 200 do
      var q: Queue<string> := [i.ToString(), (i + 1).ToString()];
      t := t + q.Count;
      i := i + 1;
    end;
    Console.WriteLine(t);
    return 0;
  end Main;
end C;
)BZL"),
        0, "400\n");
}

// ── BOUNDARY CONTROL 1 (green on the base by design; red under a plausible
// WRONG fix). THE RETURNED / MOVED-OUT Queue LITERAL MUST NOT BE DISPOSED
// TWICE.
//
// The scope-end reclaim this fix registers is gated on the escape walk's
// non-escape proof, so a literal that LEAVES its scope — returned directly
// (`return [1, 2];`) or returned through its local (`return q;`) — is NOT
// reclaimed by the callee: the CALLER owns it and disposes it there
// (§28.3's sourceless-return rule). A fix that registered the reclaim
// WITHOUT the escape-walk gate would free the same backing in both frames —
// a double free, which ASan reports and this row fails.
//
// Two spellings in one program, because they are two different lowering
// paths: the `return [1, 2];` face goes through `lowerReturnCollectionLiteral`
// (never a local, so never a local's scope-end reclaim) and the `return q;`
// face goes through the local-decl path (whose reclaim the escape walk
// excludes).
//
// GREEN on the base (0 leaked allocations) and GREEN with the fix — the row
// that would go RED if the fix over-freed.
// per §28.3, §28.9, §28.11, stdlib §4.11 (issue #10557)
BEZEL_TEST(queue_stack_collection_literal_disposal_leak_10557,
           returned_queue_literal_not_double_disposed_200x_spec_28_3) {
    expectClean(
        runAotChecked(R"BZL(
module M; import System; import System.Collections.Generic;
class C
  public static method MakeDirect(): owned Queue<int>
    return [1, 2];
  end MakeDirect;
  public static method MakeLocal(): owned Queue<int>
    var q: Queue<int> := [1, 2];
    return q;
  end MakeLocal;
  public static method Main(): int
    var i := 0;
    var t := 0;
    while i < 200 do
      var a: Queue<int> := MakeDirect();
      var b: Queue<int> := MakeLocal();
      t := t + a.Count + b.Count;
      i := i + 1;
    end;
    Console.WriteLine(t);
    return 0;
  end Main;
end C;
)BZL"),
        0, "800\n");
}

// ── BOUNDARY CONTROL 2 (green on the base by design; red under a plausible
// WRONG fix). A CLASS-ELEMENT Queue literal still disposes each element
// EXACTLY ONCE.
//
// A borrowing `Queue<Rec>` literal owns its class elements (§28.11's
// class-element row) and the scope-end free runs the class disposer over its
// slots. This row pins that the widened reclaim keeps that behaviour: the
// element counter `Rec.n` (net live instances) must be 0 at the end, and the
// program must not leak. A fix that widened the recognizer but lost the
// per-element disposer would leave `Rec.n` at 200 (the elements leak) and the
// row goes RED; a fix that disposed them twice would drive `Rec.n` negative
// (a double free) and the row goes RED too.
//
// GREEN on the base (the #5414 fallback already reclaimed this shape) and
// GREEN with the fix.
// per §28.9, §28.11, §15.4, stdlib §4.11 (issue #10557)
BEZEL_TEST(queue_stack_collection_literal_disposal_leak_10557,
           queue_class_element_literal_disposed_exactly_once_200x_spec_28_11) {
    expectClean(
        runAotChecked(R"BZL(
module M; import System; import System.Collections.Generic;
class Rec
  public static n: int := 0;
  public constructor() Rec.n := Rec.n + 1; end constructor;
  destructor Rec.n := Rec.n - 1; end destructor;
end Rec;
class C
  public static method Main(): int
    var i := 0;
    while i < 200 do
      const q: Queue<Rec> := [new Rec()];
      i := i + 1;
    end;
    Console.WriteLine(Rec.n);
    return Rec.n;
  end Main;
end C;
)BZL"),
        0, "0\n");
}

}  // namespace
