// Regression tests for issue #10574 — the `?.` (null-conditional) spelling of
// a `Dictionary<K, V>` / `OwningDictionary<K, V>` `.Keys` / `.Values` view in
// a FOR-IN SOURCE position minted a compiler-materialized snapshot that
// NOTHING released.
//
// WHAT THE DOCUMENTS REQUIRE.
//
//   * stdlib §4.8 *Dictionary<K, V>* declares the two views as BORROWING:
//     "public readonly property Keys: IReadOnlyCollection<K>;" /
//     "public readonly property Values: IReadOnlyCollection<V>;" — and the
//     borrowed view has no runtime object of its own, so the COMPILER
//     materializes the read as a fresh `Array<K>` snapshot.
//   * spec §7.5 (v0.361): the `?.` spelling "performs the access" — a null
//     receiver short-circuits ("The receiver is evaluated first; if it is
//     null the access does not occur and nothing to its right in the chain is
//     evaluated"), otherwise the access happens exactly as the `.` spelling
//     performs it.
//   * spec §26.5 rule 2 (v0.361): the two spellings of ONE member may not
//     disagree — "the outcome is the same for every member access on a
//     value, not only a call".
//
// THE DEFECT. The FOR-IN SOURCE path (`Emitter::lowerDictKeysFor` /
// `Emitter::lowerDictValuesFor`, LlvmBackend_Stmts.cpp) recognized only the
// `.` spelling (a `MemberAccessExpr`), so the `?.` spelling (a
// `NullCondMemberExpr`) fell through to the generic enumerable path, which
// read the view as a VALUE: the compiler-materialized snapshot
// (`emitDictKeysSnapshot` — `bz_dict_keys_gen` → `bz_array_alloc` /
// `bz_array_add`). Nothing released it — an ORPHAN, leaked on every path.
//
// MEASURED (lane r45-m107, `bezelc --sanitize=address`, 200 evaluations of
// the issue's own repro): "SUMMARY: AddressSanitizer: 24800 byte(s) leaked in
// 400 allocation(s)". The byte-identical `.` spelling (`for var k in d.Keys`)
// leaks NOTHING — the two spellings of ONE member disagreed about the leak.
//
// THE FIX. The FOR-IN SOURCE path takes the table's OWN view in BOTH
// spellings — the `.` spelling never read the view at all (it reads the
// table's keys straight from the table, through `bz_dict_keys_gen`), so the
// `?.` spelling now does the same and mints NO snapshot at all. §7.5's
// short-circuit decides the null case: the `?.` spelling's receiver may be
// null at run time, and "if it is null the access does not occur" — so the
// loop (and every runtime call it makes ON the table) is emitted in the
// non-null arm only, and a null receiver skips the loop entirely.
//
// WHY THE ORACLE IS `runAotChecked`. The subject is a LEAK, so the generated
// code must be compiled with AddressSanitizer: `runAotChecked` differs from
// `runAot` by exactly that one bit (`opts.sanitizeAddress`), and
// LeakSanitizer's SUMMARY line is what the rows read. A `runAot` row would be
// blind to the leak unless the whole-suite `BEZEL_AOT_FORCE_SANITIZE=address`
// sweep were on, and a row that cannot fail pins nothing.
//
// WHY EVERY ROW LOOPS 200 TIMES. A one-shot leak repro can hide under the
// sanitizer's noise (CLAUDE.md, *Test and oracle rules*: "one-shot leak
// repros (loop 50-500x)"); the leak rows loop the evaluation 200x so the leak
// is 200 x 124 B and unmistakable.
//
// WHY THE ROWS ASSERT STDOUT AND THE EXIT CODE. The rows print what the
// program printed, so a row also pins that the `?.` spelling still yields the
// SAME value the `.` spelling yields — the leak fix must not change the
// answer, and must not make the null path allocate.
//
// THE CONTROLS. The `.`-spelling twin and the NULL-RECEIVER row are green on
// the BASE as well as on the tip: the first pins that the fix did not change
// the `.` spelling, the second that §7.5's short-circuit still skips the loop
// (and mints no snapshot at all).
//
// NOT IN SCOPE. The `Values` view's snapshot under a MATERIALIZER terminal
// (`d.Values.ToArray()`) leaks in BOTH spellings — that is #10575. The
// `?.` spelling of a view HELD IN A LOCAL leaks in both spellings too — that
// is #9295.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

// The issue's own repro, VERBATIM from #10574's body: 200 evaluations of the
// `?.` spelling of the `Keys` view of a `Dictionary<int, int>` as a FOR-IN
// source.
const char* kQmarkKeysForIn =
    "module M10574QmarkKeys;\n"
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
    "      for var k in q?.Keys do\n"
    "        Console.WriteLine(k);\n"
    "      end;\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    Console.WriteLine(\"done\");\n"
    "  end Main;\n"
    "end Program;\n";

// The VALUES twin of the same shape: the other borrowed view, in the same
// FOR-IN SOURCE position.
const char* kQmarkValuesForIn =
    "module M10574QmarkValues;\n"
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
    "      for var v in q?.Values do\n"
    "        Console.WriteLine(v);\n"
    "      end;\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    Console.WriteLine(\"done\");\n"
    "  end Main;\n"
    "end Program;\n";

// The VALUE row: the `?.` spelling of BOTH views, evaluated once, printed.
// The `?.` spelling must yield exactly what the `.` spelling yields — the key
// column and the value column, in take order.
const char* kQmarkViewsValue =
    "module M10574Value;\n"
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
    "    for var k in q?.Keys do\n"
    "      Console.WriteLine(k);\n"
    "    end;\n"
    "    for var v in q?.Values do\n"
    "      Console.WriteLine(v);\n"
    "    end;\n"
    "    Console.WriteLine(\"done\");\n"
    "  end Main;\n"
    "end Program;\n";

// The NULL-RECEIVER row: the same source over a NULL receiver. §7.5: the
// access does not occur, so no view is taken and the loop body never runs —
// the row pins that the short-circuit path still short-circuits (and stays
// leak-free).
const char* kQmarkKeysForInNull =
    "module M10574Null;\n"
    "\n"
    "import System;\n"
    "import System.Collections.Generic;\n"
    "\n"
    "public class Program\n"
    "  public static method Main()\n"
    "    using var d := new Dictionary<int, int>();\n"
    "    d[1] := 7;\n"
    "    var q: Dictionary<int, int>? := null;\n"
    "    var i := 0;\n"
    "    while i < 200 do\n"
    "      for var k in q?.Keys do\n"
    "        Console.WriteLine(k);\n"
    "      end;\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    Console.WriteLine(\"done\");\n"
    "  end Main;\n"
    "end Program;\n";

// The CONTROL: the byte-identical `.` spelling — the same view, the same
// FOR-IN SOURCE position, the same 200 evaluations. The `.` spelling leaked
// NOTHING on the base (it never reads the view at all), and it must keep
// leaking nothing after the fix.
const char* kDotKeysForIn =
    "module M10574Dot;\n"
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
    "      for var k in d.Keys do\n"
    "        Console.WriteLine(k);\n"
    "      end;\n"
    "      i := i + 1;\n"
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

// The expected stdout of a 200-evaluation leak row: the loop body prints the
// one key (or the one value) on every evaluation, then the program prints
// "done".
std::string repeated(const char* line, int times) {
    std::string out;
    for (int i = 0; i < times; ++i) {
        out += line;
        out += '\n';
    }
    return out;
}

}  // namespace

// ── THE ISSUE'S OWN REPRO ────────────────────────────────────────────────────
// stdlib §4.8 + spec §7.5 / §26.5 rule 2 (v0.361): the `?.` spelling of the
// `Keys` view as a FOR-IN SOURCE must not leave a snapshot behind — the `.`
// spelling of the very same view leaves none.
BEZEL_TEST(nullcond_dict_view_forin_snapshot_10574,
           qmark_keys_forin_leaves_no_snapshot_behind) {
    const JitResult r = runAotChecked(kQmarkKeysForIn);
    expectClean(r, 0, repeated("1", 200) + "done\n");
}

// The VALUES twin: the other borrowed view, in the same FOR-IN SOURCE
// position, over the same 200 evaluations.
BEZEL_TEST(nullcond_dict_view_forin_snapshot_10574,
           qmark_values_forin_leaves_no_snapshot_behind) {
    const JitResult r = runAotChecked(kQmarkValuesForIn);
    expectClean(r, 0, repeated("7", 200) + "done\n");
}

// The VALUE row: the `?.` spelling yields the key column and the value
// column, in take order, and the fix must not change it.
BEZEL_TEST(nullcond_dict_view_forin_snapshot_10574,
           qmark_views_forin_yield_the_table_columns) {
    const JitResult r = runAotChecked(kQmarkViewsValue);
    expectClean(r, 0, "1\n2\n7\n9\ndone\n");
}

// ── THE CONTROLS ─────────────────────────────────────────────────────────────
// The NULL-RECEIVER row: §7.5's short-circuit — the access does not occur, so
// no view is taken and the loop body never runs. GREEN on the BASE as well as
// on the tip.
BEZEL_TEST(nullcond_dict_view_forin_snapshot_10574,
           qmark_keys_forin_over_a_null_receiver_skips_the_loop) {
    const JitResult r = runAotChecked(kQmarkKeysForInNull);
    expectClean(r, 0, "done\n");
}

// The `.`-spelling twin of the first row: the same view, the same FOR-IN
// SOURCE position, the same 200 evaluations. GREEN on the BASE as well as on
// the tip; RED under a fix that freed the receiver without distinguishing the
// table's own view from an owned array.
BEZEL_TEST(nullcond_dict_view_forin_snapshot_10574,
           dot_keys_forin_control) {
    const JitResult r = runAotChecked(kDotKeysForIn);
    expectClean(r, 0, repeated("1", 200) + "done\n");
}
