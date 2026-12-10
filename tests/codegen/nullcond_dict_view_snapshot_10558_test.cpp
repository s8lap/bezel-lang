// Regression tests for issue #10558 — the `?.` (null-conditional) spelling of
// a `Dictionary<K, V>` / `OwningDictionary<K, V>` `.Keys` / `.Values` view
// minted a compiler-materialized snapshot that NOTHING released.
//
// WHAT THE DOCUMENTS REQUIRE.
//
//   * stdlib §4.8 *Dictionary<K, V>* declares the two views as BORROWING:
//     "public readonly property Keys: IReadOnlyCollection<K>;" /
//     "public readonly property Values: IReadOnlyCollection<V>;" — and the
//     borrowed view has no runtime object of its own, so the COMPILER
//     materializes the read as a fresh `Array<K>` snapshot.
//   * spec §7.5 (v0.359): the `?.` spelling "performs the access" — a null
//     receiver short-circuits, otherwise the access happens exactly as the
//     `.` spelling performs it; "The receiver is evaluated first; if it is
//     null the access does not occur and nothing to its right in the chain is
//     evaluated", so the chain's segment is read ONCE, on the path where the
//     chain runs.
//   * spec §26.5 rule 2 (v0.359): the two spellings of ONE member may not
//     disagree — "the outcome is the same for every member access on a
//     value, not only a call".
//
// THE DEFECT. The `?.` CHAIN lowering (LlvmBackend_Exprs.cpp's
// `lowerNullCondChain`) read its SEGMENT EAGERLY, before the continuation
// ran: it lowered the segment's `.` twin (`Keys` over a pinned placeholder)
// and handed the resulting value to the continuation through a pin.
//
// For a DICTIONARY-VIEW segment that eager read is the compiler-materialized
// snapshot (`emitDictKeysSnapshot` — `bz_dict_keys_gen` → `bz_array_alloc` /
// `bz_array_add`), and the continuation then re-derived the table's OWN view
// for the §5 source (#9376, `lowerDictOwnedKeysView` — `bz_dict_keys_view_
// acquire` + `bz_lazy_own_source`). So the snapshot was minted, never used
// and never released: an ORPHAN, leaked on every path.
//
// MEASURED (lane r45-m95, `bezelc --sanitize=address`, 200 evaluations of
// the issue's own repro): "SUMMARY: AddressSanitizer: 24800 byte(s) leaked
// in 400 allocation(s)". The byte-identical `.` spelling (`d.Keys.ToArray()`)
// leaked NOTHING — the two spellings of ONE member disagreed about the leak.
//
// THE FIX. The chain does not read the segment itself: the CONTINUATION
// lowers it, exactly as the `.` spelling's continuation lowers its own
// receiver. The segment therefore takes the lowering the `.` spelling's
// receiver takes in the same position — the §5 source path takes the table's
// OWN view (no snapshot at all, so nothing to release) — and the `?.`
// spelling's leak is gone.
//
// WHY THE ORACLE IS `runAotChecked`. The subject is a LEAK, so the
// generated code must be compiled with AddressSanitizer: `runAotChecked`
// differs from `runAot` by exactly that one bit (`opts.sanitizeAddress`),
// and LeakSanitizer's SUMMARY line is what the rows read. A `runAot` row
// would be blind to the leak unless the whole-suite
// `BEZEL_AOT_FORCE_SANITIZE=address` sweep were on, and a row that cannot
// fail pins nothing.
//
// WHY EVERY ROW LOOPS 200 TIMES. A one-shot leak repro can hide under the
// sanitizer's noise (CLAUDE.md, *Test and oracle rules*: "one-shot leak
// repros (loop 50-500x)"); the rows loop the evaluation 200x so the leak is
// 200 x 124 B and unmistakable.
//
// WHY THE ROWS ASSERT STDOUT AND THE EXIT CODE. The rows print what the
// program printed, so a row also pins that the `?.` spelling still yields
// the SAME value the `.` spelling yields — the leak fix must not change the
// answer, and must not make the null path allocate.
//
// THE CONTROLS. The `.`-spelling twin and the NULL-RECEIVER row are green on
// the BASE as well as on the tip: the first pins that the fix did not change
// the `.` spelling, the second that the short-circuit path (which must mint
// no snapshot at all) still short-circuits.
//
// NOT IN SCOPE. The `Values` view has no table-owned-view path (#9376
// covers `Keys` only), so `q?.Values.ToArray()` and `d.Values.ToArray()`
// both leak the same snapshot — the two spellings AGREE, and the shared leak
// is a separate defect (filed alongside this fix). The `?.` spelling of a
// view HELD IN A LOCAL leaks in both spellings too — that is #9295.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

// The issue's own repro, VERBATIM from #10558's body: 200 evaluations of the
// `?.` spelling of the `Keys` view of a `Dictionary<int, int>`.
const char* kQmarkKeysToArray =
    "module M10558Qmark;\n"
    "\n"
    "import System;\n"
    "import System.Collections.Generic;\n"
    "\n"
    "public class Program\n"
    "  public static method Main()\n"
    "    using var d := new Dictionary<int, int>();\n"
    "    d[1] := 7;\n"
    "    var q: Dictionary<int, int>? := d;\n"
    "    var i := 0;\n"
    "    while i < 200 do\n"
    "      using var arr := q?.Keys.ToArray();\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    Console.WriteLine(\"done\");\n"
    "  end Main;\n"
    "end Program;\n";

// The CONTROL: the byte-identical `.` spelling — the same view, the same
// terminal, the same 200 evaluations. The `.` spelling leaked NOTHING on the
// base (the `#9490` release registration fires at its terminal call site),
// and it must keep leaking nothing after the fix.
const char* kDotKeysToArray =
    "module M10558Dot;\n"
    "\n"
    "import System;\n"
    "import System.Collections.Generic;\n"
    "\n"
    "public class Program\n"
    "  public static method Main()\n"
    "    using var d := new Dictionary<int, int>();\n"
    "    d[1] := 7;\n"
    "    var i := 0;\n"
    "    while i < 200 do\n"
    "      using var arr := d.Keys.ToArray();\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    Console.WriteLine(\"done\");\n"
    "  end Main;\n"
    "end Program;\n";

// The VALUE row: the `?.` spelling of the view, materialized once, printed.
// The `?.` spelling must yield exactly what the `.` spelling yields — the
// key column, in take order — and the short-circuit must yield `null`.
const char* kQmarkKeysValue =
    "module M10558Value;\n"
    "\n"
    "import System;\n"
    "import System.Collections.Generic;\n"
    "\n"
    "public class Program\n"
    "  public static method Main()\n"
    "    using var d := new Dictionary<int, int>();\n"
    "    d[1] := 7;\n"
    "    d[2] := 9;\n"
    "    var q: Dictionary<int, int>? := d;\n"
    "    using var arr := q?.Keys.ToArray();\n"
    "    if arr = null then\n"
    "      Console.WriteLine(\"null\");\n"
    "    else\n"
    "      Console.WriteLine(arr.Count);\n"
    "      Console.WriteLine(arr[0]);\n"
    "      Console.WriteLine(arr[1]);\n"
    "    end;\n"
    "    Console.WriteLine(\"done\");\n"
    "  end Main;\n"
    "end Program;\n";

// The NULL-RECEIVER row: the same chain over a NULL receiver. §7.5: the
// access does not occur, so no snapshot is minted at all — the row pins that
// the short-circuit path still short-circuits (and stays leak-free).
const char* kQmarkKeysNull =
    "module M10558Null;\n"
    "\n"
    "import System;\n"
    "import System.Collections.Generic;\n"
    "\n"
    "public class Program\n"
    "  public static method Main()\n"
    "    using var d := new Dictionary<int, int>();\n"
    "    d[1] := 7;\n"
    "    var q: Dictionary<int, int>? := null;\n"
    "    using var arr := q?.Keys.ToArray();\n"
    "    if arr = null then\n"
    "      Console.WriteLine(\"null\");\n"
    "    else\n"
    "      Console.WriteLine(arr.Count);\n"
    "    end;\n"
    "    Console.WriteLine(\"done\");\n"
    "  end Main;\n"
    "end Program;\n";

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

// The program ran to completion: it compiled, the sanitizer leg really ran
// (a toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the exact expected output,
// and neither AddressSanitizer nor the runtime's §28.9 over-release check
// fired.
void didNotCrash(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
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
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes,
                                                   leakedAllocs);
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

}  // namespace

// ── THE ISSUE'S OWN REPRO ────────────────────────────────────────────────────
// stdlib §4.8 + spec §7.5 / §22.5 / §26.5 rule 2 (v0.361): the `?.`
// spelling of the `Keys` view, materialized by a terminal call, must not
// leave a snapshot behind — the `.` spelling of the very same view leaves
// none.
BEZEL_TEST(nullcond_dict_view_snapshot_10558,
           qmark_keys_toarray_leaves_no_snapshot_behind) {
    const JitResult r = runAotChecked(kQmarkKeysToArray);
    expectClean(r, 0, "done\n");
}

// The VALUE row: the `?.` spelling yields the key column, in take order, and
// the fix must not change it.
BEZEL_TEST(nullcond_dict_view_snapshot_10558,
           qmark_keys_toarray_yields_the_key_column) {
    const JitResult r = runAotChecked(kQmarkKeysValue);
    expectClean(r, 0, "2\n1\n2\ndone\n");
}

// The NULL-RECEIVER row: §7.5's short-circuit — the access does not occur,
// so no snapshot is minted at all.
BEZEL_TEST(nullcond_dict_view_snapshot_10558,
           qmark_keys_toarray_over_a_null_receiver_short_circuits) {
    const JitResult r = runAotChecked(kQmarkKeysNull);
    expectClean(r, 0, "null\ndone\n");
}

// ── THE CONTROL ──────────────────────────────────────────────────────────────
// The `.`-spelling twin of the first row: the same view, the same terminal,
// the same 200 evaluations. Green on the BASE as well as on the tip; RED
// under a fix that freed the receiver without distinguishing the table's own
// view from an owned array.
BEZEL_TEST(nullcond_dict_view_snapshot_10558,
           dot_keys_toarray_control) {
    const JitResult r = runAotChecked(kDotKeysToArray);
    expectClean(r, 0, "done\n");
}
