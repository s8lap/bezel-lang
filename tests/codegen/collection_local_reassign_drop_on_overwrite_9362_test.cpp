// Codegen/disposal — a plain `var` collection local that is REASSIGNED disposes
// the collection it held (§28.7 drop-on-overwrite, §28.9 / §28.11), and the
// value that ends up in the slot is reclaimed exactly once
// (issue #9362, spec §28.7 / §28.9 / §28.11, v0.359).
//
// THE DEFECT (two halves, both measured on the lane base `r30-c1` @ 6ddec30b2
// under ASan/LSan).
//
//  1. The DISPLACED value was orphaned. `lowerStmt`'s AssignmentStmt arm has a
//     dedicated branch for a heap-collection LITERAL right-hand side
//     (`src/codegen/LlvmBackend_Stmts.cpp`, the `materializeHeapCollectionLiteral`
//     site): it materializes the literal, stores it and RETURNS — bypassing the
//     shared `:=` store sequence, which is where §28.7's drop-on-overwrite runs
//     (`disposeDisplacedCollectionLocal`, `src/codegen/LlvmBackend_Disposal.cpp`,
//     fix #5421). So `var st: Array<int> := new Array<int>(); st := [1, 2];`
//     orphaned the `new` array: its backing AND every reference its slots
//     co-owned (§28.11) leaked, once per reassignment. The `new` → `new` twin is
//     CLEAN on the base — the LITERAL right-hand side is the trigger, not the
//     reassignment.
//
//  2. The value that ended up in the slot was not reclaimed either, when the
//     local's own scope-end reclaim is the eligibility walk's. The escape walk
//     (`StringEscapeWalker`, `src/codegen/LlvmBackend_Setup.cpp`) treats a plain
//     `:=` reassignment of the tracked local as a conservative ESCAPE — correct
//     for an ALIASING right-hand side (`st := other` would make two scope-end
//     frees target one backing), but wrong for a FRESH producer: a collection
//     literal introduces no alias, it DISPLACES the tracked value. The walk
//     therefore kept the local out of the reclaim set and the final value leaked
//     too.
//
// THE FIX.
//  * The literal branch now runs the §28.7 drop-on-overwrite for the displaced
//    collection, exactly as the non-literal right-hand sides do — RHS first,
//    then the displaced value is disposed, then the new value is stored.
//  * The escape walk gains an OPT-IN "fresh collection producer" relaxation (a
//    collection literal), set only for the borrowing-`Array` eligibility loop:
//    a plain `:=` whose right-hand side is fresh is a displacement, not an
//    alias, so the local stays reclaim-eligible and its final value is freed
//    exactly once at scope end. The string / record / choice walks are
//    untouched (the predicate is null there) and stay bit-identical.
//
// SAFETY. Two guards keep the release exactly-once:
//  * the ALIAS guard: the release runs the collection's per-element disposer, so
//    it is skipped when the new literal NAMES the target local (`st := [st[0]]`
//    borrows the displaced array's element, and disposing the displaced array
//    would dispose a value the new array still references). The skip keeps the
//    pre-fix behaviour for that shape — a leak, never a double dispose.
//  * the CLASS-ELEMENT narrowing in the relaxation: the scope-end free of a
//    collection of class elements disposes elements, so the relaxation fires
//    for such a local only when the reassigning literal is itself all-fresh.
//
// ROWS (all RED on the base, GREEN with the fix). Each row runs 100 iterations
// and prints the accumulator on stdout (the exit code stays 0 — the program's
// exit code is 8-bit, so the value channel is stdout), and asserts the
// program's own output AND that LeakSanitizer found nothing.
//   Row 1 — the ISSUE'S OWN REPRO: a `new Array<int>()` local reassigned a
//           collection LITERAL. RED on the base (the displaced array's backing
//           leaked: 32000 byte(s) in 400 allocation(s) over the 200-iteration
//           probe).
//   Row 2 — the LITERAL → LITERAL twin: the first backing is displaced, the
//           second is the local's final value. RED on the base.
//   Row 3 — the CLOSURE-ELEMENT twin: `Array<() -> int>` — the local's own
//           scope-end reclaim is the eligibility walk's, so this row covers the
//           SECOND half of the defect (the FINAL value was not reclaimed).
//           RED on the base (117600 byte(s) in 1600 allocation(s) over the
//           200-iteration probe).
//   Row 4 — the CO-OWNED-REFERENCES half of the issue: an `Array<string>`
//           literal co-owns a +1 per string element (§28.11's element slot
//           policy), so the displaced collection must release its co-owned
//           references with its backing. RED on the base.
//   Row 5 — the sibling FAMILY: a `Set<int>` local (dict-backed, so the free
//           is `bz_dict_free`, not `bz_array_free`). RED on the base.
//
// per §28.7, §28.9, §28.11 (issue #9362)

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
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

// The program ran to completion: it compiled, the sanitizer leg really ran
// (a toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the exact expected output,
// and neither AddressSanitizer nor LeakSanitizer fired. `runAotChecked`
// reports an abort and any sanitizer report as `ran == false`.
void expectClean(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    assertNoLeak(r);
}

// ── Row 1 (§28.7): the ISSUE'S OWN REPRO. A `new Array<int>()` local is
// REASSIGNED a collection LITERAL. The literal branch of the assignment
// short-circuited past the shared `:=` store sequence, so the displaced
// `new` array was never disposed: its backing (and every reference its slots
// co-owned) leaked, once per reassignment. The final value must still be
// reclaimed at scope end — exactly once.
BEZEL_TEST(codegen_collection_local_reassign_drop_on_overwrite_9362,
           new_array_local_reassigned_to_literal_reclaims_displaced_spec_28_7) {
    std::string src =
        "module M; "
        "import System; "
        "import System.Collections; "
        "class C public static method Main(): int "
        "  var acc: int := 0; "
        "  for var i in 0..<100 do "
        "    var st: Array<int> := new Array<int>(); "
        "    st := [1, 2]; "
        "    acc := acc + st.Count; "
        "  end; "
        "  Console.WriteLine(acc); "
        "  return 0; "
        "end Main; end C;";
    auto r = runAotChecked(src);
    expectClean(r, 0, "200\n");
}

// ── Row 2 (§28.7 / §28.9): the LITERAL → LITERAL twin. Both collections are
// fresh heap backings: the first is displaced at the assignment, the second is
// the local's final value and is reclaimed at scope end.
BEZEL_TEST(codegen_collection_local_reassign_drop_on_overwrite_9362,
           literal_array_local_reassigned_to_literal_reclaims_displaced_spec_28_9) {
    std::string src =
        "module M; "
        "import System; "
        "import System.Collections; "
        "class C public static method Main(): int "
        "  var acc: int := 0; "
        "  for var i in 0..<100 do "
        "    var st: Array<int> := [1, 2]; "
        "    st := [3, 4]; "
        "    acc := acc + st.Count; "
        "  end; "
        "  Console.WriteLine(acc); "
        "  return 0; "
        "end Main; end C;";
    auto r = runAotChecked(src);
    expectClean(r, 0, "200\n");
}

// ── Row 3 (§28.9 / §28.11): the CLOSURE-ELEMENT twin. `Array<() -> int>` is a
// borrowing collection of runtime-managed elements; the local's own scope-end
// reclaim is the eligibility walk's, so this row covers the SECOND half of the
// defect: the escape walk read the reassignment as an ALIAS, kept the local
// out of the reclaim set, and the FINAL value leaked as well.
BEZEL_TEST(codegen_collection_local_reassign_drop_on_overwrite_9362,
           closure_element_array_local_reassigned_reclaims_final_value_spec_28_9) {
    std::string src =
        "module M; "
        "import System; "
        "import System.Collections; "
        "class C public static method Main(): int "
        "  var acc: int := 0; "
        "  for var i in 0..<100 do "
        "    var k: int := i; "
        "    var f: () -> int := lambda() => 1; "
        "    var g: () -> int := lambda() => k; "
        "    var st: Array<() -> int> := [f, g]; "
        "    st := [f, g]; "
        "    acc := acc + st[0]() + st[1](); "
        "  end; "
        "  Console.WriteLine(acc); "
        "  return 0; "
        "end Main; end C;";
    auto r = runAotChecked(src);
    expectClean(r, 0, "5050\n");
}

// ── Row 4 (§28.11): the CO-OWNED-REFERENCES half of the issue. An
// `Array<string>` literal co-owns a +1 per string element (§28.11's element
// slot policy), so the displaced collection must release its co-owned
// references together with its backing — not just the backing.
BEZEL_TEST(codegen_collection_local_reassign_drop_on_overwrite_9362,
           string_element_array_local_reassigned_releases_coowned_spec_28_11) {
    std::string src =
        "module M; "
        "import System; "
        "import System.Collections; "
        "class C public static method Main(): int "
        "  var acc: int := 0; "
        "  for var i in 0..<100 do "
        "    var st: Array<string> := [\"a\", \"b\"]; "
        "    st := [\"c\", \"d\"]; "
        "    acc := acc + st.Count; "
        "  end; "
        "  Console.WriteLine(acc); "
        "  return 0; "
        "end Main; end C;";
    auto r = runAotChecked(src);
    expectClean(r, 0, "200\n");
}

// ── Row 5 (§28.7 / §28.9): the sibling FAMILY — a `Set<int>` local, which is
// dict-backed (the free is `bz_dict_free`, not `bz_array_free`).
BEZEL_TEST(codegen_collection_local_reassign_drop_on_overwrite_9362,
           set_local_reassigned_to_literal_reclaims_displaced_spec_28_7) {
    std::string src =
        "module M; "
        "import System; "
        "import System.Collections; "
        "class C public static method Main(): int "
        "  var acc: int := 0; "
        "  for var i in 0..<100 do "
        "    var st: Set<int> := [1, 2]; "
        "    st := [3, 4]; "
        "    acc := acc + st.Count; "
        "  end; "
        "  Console.WriteLine(acc); "
        "  return 0; "
        "end Main; end C;";
    auto r = runAotChecked(src);
    expectClean(r, 0, "200\n");
}

}  // namespace
