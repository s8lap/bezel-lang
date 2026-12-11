// Regression tests for issue #10582 — the `?.` (null-conditional) CALL on the
// `?.` (null-conditional) spelling of a `Dictionary<K, V>` `.Keys` / `.Values`
// view minted a compiler-materialized snapshot that NOTHING released, where the
// `.` spelling of the very same view releases nothing.
//
// WHAT THE DOCUMENTS REQUIRE.
//
//   * stdlib §4.8 *Dictionary<K, V>* declares the two views as BORROWING:
//     "public readonly property Keys: IReadOnlyCollection<K>;" /
//     "public readonly property Values: IReadOnlyCollection<V>;" — and the
//     borrowed view has no runtime object of its own, so the COMPILER
//     materializes the read as a fresh `Array<K>` / `Array<V>` snapshot.
//   * stdlib §4.9: the view is "owned by the collection and handed out as a
//     receiver-sourced borrow … they stay valid while the collection lives" —
//     and the same paragraph extends that identity to `Dictionary<K, V>.Keys`
//     / `Values` (§4.8) — so the `.` spelling's TERMINAL takes the TABLE'S
//     OWN view (#9376) for `Keys`, and OWNS the snapshot for `Values`
//     (#10575), and mints no orphan.
//   * spec §7.5 (v0.361): the `?.` spelling "performs the access" — "The
//     receiver is evaluated first; if it is null the access does not occur and
//     nothing to its right in the chain is evaluated" — so the chain's segment
//     is read ONCE, on the path where the chain runs.
//   * spec §26.5 rule 2 (v0.361): the two spellings of ONE member may not
//     disagree — "the outcome is the same for every member access on a
//     value, not only a call".
//
// THE DEFECT. The `?.` CALL lowering (`lowerNullCondBuiltinCall` —
// LlvmBackend_Calls2.cpp) read its RECEIVER EAGERLY: it lowered the receiver
// `q?.Keys` (the `?.` twin of the `.` spelling's read, #9162) and handed the
// resulting value to the `.` twin through a placeholder.
//
// For a DICTIONARY-VIEW receiver that eager read IS the snapshot
// (`emitDictKeysSnapshot` — `bz_dict_keys_gen` → `bz_array_alloc` /
// `bz_array_add`), and the `.` spelling's TERMINAL — the one the twin lowers —
// then took the TABLE'S OWN view for the §5 source (#9376,
// `lowerDictOwnedKeysView` — the `bz_dict_keys_view_acquire` +
// `bz_lazy_own_source` pair). The snapshot was therefore minted, never used
// and never released: an ORPHAN, leaked on every path.
//
// MEASURED (lane r45-m127, `bezelc --sanitize=address`, 200 evaluations of
// the issue's own repro): "SUMMARY: AddressSanitizer: 24800 byte(s) leaked
// in 400 allocation(s)". The byte-identical `.` spelling
// (`d.Keys.ToArray()`) leaked NOTHING — the two spellings of ONE member
// disagreed about the leak.
//
// THE FIX. The SEGMENT is not read by the `?.` call lowering; the
// CONTINUATION (the `.` twin) reads it, exactly as the `.` spelling's
// continuation reads its own receiver. The twin's receiver is therefore the
// segment's `.` TWIN — a `Keys` / `Values` MemberAccessExpr over a placeholder
// carrying the TABLE — so the `.` spelling's own terminal reads the view
// exactly as it reads the `.` spelling's own receiver, and there is no orphan
// snapshot: the `Keys` view is the table's OWN view (#9376, no snapshot at
// all) and the `Values` view's snapshot is OWNED by the lazy source that
// reads it (#10575, reclaimed exactly once at its dispose).
//
// §7.5's Evaluation still holds: the TABLE is evaluated once and null-checked
// once, and the view read happens on the path where the chain runs. The view
// is null exactly when the table is (stdlib §4.9), so the two null tests are
// the same test.
//
// WHY THE ORACLE IS `runAotChecked`. The subject is a LEAK, so the generated
// code must be compiled with AddressSanitizer: `runAotChecked` differs from
// `runAot` by exactly that one bit (`opts.sanitizeAddress`), and
// LeakSanitizer's SUMMARY line is what the rows read. A `runAot` row would be
// blind to the leak (tests/README.md: "if your row's subject is a leak, it
// must be on `runAotChecked`"), and a row that cannot fail pins nothing.
//
// WHY EVERY ROW LOOPS 200 TIMES. A one-shot leak repro can hide under the
// sanitizer's noise (CLAUDE.md, *Test and oracle rules*: "one-shot leak repros
// (loop 50-500x)"); the rows loop the evaluation 200x so the leak is
// 200 x 124 B and unmistakable.
//
// WHY THE ROWS ASSERT STDOUT AND THE EXIT CODE. The rows print what the
// program printed, so a row also pins that the `?.` spelling still yields the
// SAME value the `.` spelling yields — the leak fix must not change the
// answer, and must not make the null path allocate.
//
// THE CONTROLS. The `.`-spelling twin and the NULL-RECEIVER row are green on
// the BASE as well as on the tip: the first pins that the fix did not change
// the `.` spelling, the second that the short-circuit path still short-
// circuits (and stays leak-free). Both are also left in the lane's
// `corpus-candidates/` directory for the harvest lane.
//
// NOT IN SCOPE. The `Values` view's snapshot read as a VALUE and never
// consumed (`var v := d.Values;`, `d.Values.Count`) still leaks in BOTH
// spellings — that is #9295 ("every read of a Dictionary `.Keys` / `.Values`
// view leaks a rebuilt snapshot").

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

// The issue's own repro, VERBATIM from #10582's body: 200 evaluations of the
// explicit `?.` CALL on the `?.` spelling of the `Keys` view of a
// `Dictionary<int, int>`. It prints the key count on every evaluation.
const char* kQmarkKeysQmarkToArray =
    "module M10582Qmark;\n"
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
    "      using var a := q?.Keys?.ToArray();\n"
    "      Console.WriteLine(a?.Count ?? 0);\n"
    "      i := i + 1;\n"
    "    end;\n"
    "  end Main;\n"
    "end Program;\n";

// The issue's repro's stdout: the key count, once per evaluation.
std::string qmarkKeysQmarkToArrayOut() {
    std::string out;
    for (int i = 0; i < 200; ++i) {
        out += "1\n";
    }
    return out;
}

// The `Values` twin of the same shape: the same explicit `?.` CALL on the `?.`
// spelling of the `Values` view. #10575 made the `.` spelling's `Values`
// materializer own its snapshot, so the `?.` spelling's must be owned by the
// lazy source that reads it too — the two spellings may not disagree.
const char* kQmarkValuesQmarkToArray =
    "module M10582Values;\n"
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
    "      using var a := q?.Values?.ToArray();\n"
    "      Console.WriteLine(a?.Count ?? 0);\n"
    "      i := i + 1;\n"
    "    end;\n"
    "  end Main;\n"
    "end Program;\n";

// The VALUE row: the `?.` spelling of the view, materialized once, printed.
// The `?.` spelling must yield exactly what the `.` spelling yields — the
// key column, in take order — and the fix must not change it.
const char* kQmarkKeysQmarkValue =
    "module M10582Value;\n"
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
    "    using var a := q?.Keys?.ToArray();\n"
    "    if a = null then\n"
    "      Console.WriteLine(\"null\");\n"
    "    else\n"
    "      Console.WriteLine(a.Count);\n"
    "      Console.WriteLine(a[0]);\n"
    "      Console.WriteLine(a[1]);\n"
    "    end;\n"
    "    Console.WriteLine(\"done\");\n"
    "  end Main;\n"
    "end Program;\n";

// The NULL-RECEIVER row: the same chain over a NULL receiver. §7.5: the
// access does not occur, so no snapshot is minted at all — the row pins that
// the short-circuit path still short-circuits (and stays leak-free).
const char* kQmarkKeysQmarkNull =
    "module M10582Null;\n"
    "\n"
    "import System;\n"
    "import System.Collections.Generic;\n"
    "\n"
    "public class Program\n"
    "  public static method Main()\n"
    "    using var d := new Dictionary<int, int>();\n"
    "    d[1] := 7;\n"
    "    var q: Dictionary<int, int>? := null;\n"
    "    using var a := q?.Keys?.ToArray();\n"
    "    if a = null then\n"
    "      Console.WriteLine(\"null\");\n"
    "    else\n"
    "      Console.WriteLine(a.Count);\n"
    "    end;\n"
    "    Console.WriteLine(\"done\");\n"
    "  end Main;\n"
    "end Program;\n";

// The CONTROL: the byte-identical `.` spelling — the same view, the same
// terminal, the same 200 evaluations. The `.` spelling leaked NOTHING on the
// base (its terminal takes the table's OWN view, #9376), and it must keep
// leaking nothing after the fix.
const char* kDotKeysDotToArray =
    "module M10582Dot;\n"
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
    "      using var a := d.Keys.ToArray();\n"
    "      Console.WriteLine(a?.Count ?? 0);\n"
    "      i := i + 1;\n"
    "    end;\n"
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
// stdlib §4.8 / §4.9 + spec §7.5 / §26.5 rule 2 (v0.361): the `?.` spelling
// of the `Keys` view, materialized by an explicit `?.` call, must not leave a
// snapshot behind — the `.` spelling of the very same view leaves none.
BEZEL_TEST(nullcond_dict_view_call_snapshot_10582,
           qmark_keys_qmark_toarray_leaves_no_snapshot_behind) {
    const JitResult r = runAotChecked(kQmarkKeysQmarkToArray);
    expectClean(r, 0, qmarkKeysQmarkToArrayOut());
}

// The `Values` twin of the same shape: the `?.` spelling's `Values` snapshot
// must be owned by the lazy source that reads it, exactly as the `.`
// spelling's is (#10575) — the two spellings may not disagree.
BEZEL_TEST(nullcond_dict_view_call_snapshot_10582,
           qmark_values_qmark_toarray_leaves_no_snapshot_behind) {
    const JitResult r = runAotChecked(kQmarkValuesQmarkToArray);
    expectClean(r, 0, qmarkKeysQmarkToArrayOut());
}

// The VALUE row: the `?.` spelling yields the key column, in take order, and
// the fix must not change it.
BEZEL_TEST(nullcond_dict_view_call_snapshot_10582,
           qmark_keys_qmark_toarray_yields_the_key_column) {
    const JitResult r = runAotChecked(kQmarkKeysQmarkValue);
    expectClean(r, 0, "2\n1\n2\ndone\n");
}

// ── THE CONTROLS ─────────────────────────────────────────────────────────────
// The NULL-RECEIVER row: §7.5's short-circuit — the access does not occur,
// so no snapshot is minted at all.
BEZEL_TEST(nullcond_dict_view_call_snapshot_10582,
           qmark_keys_qmark_toarray_over_a_null_receiver_short_circuits) {
    const JitResult r = runAotChecked(kQmarkKeysQmarkNull);
    expectClean(r, 0, "null\ndone\n");
}

// The `.`-spelling twin of the first row: the same view, the same terminal,
// the same 200 evaluations. Green on the BASE as well as on the tip; RED
// under a fix that freed the receiver without distinguishing the table's own
// view from an owned array.
BEZEL_TEST(nullcond_dict_view_call_snapshot_10582,
           dot_keys_toarray_control) {
    const JitResult r = runAotChecked(kDotKeysDotToArray);
    expectClean(r, 0, qmarkKeysQmarkToArrayOut());
}
