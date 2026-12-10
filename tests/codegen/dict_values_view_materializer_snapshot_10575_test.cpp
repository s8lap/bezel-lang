// Regression tests for issue #10575 — the `Dictionary<K, V>` /
// `OwningDictionary<K, V>` `.Values` view's compiler-materialized snapshot
// leaked under a MATERIALIZER terminal (`d.Values.ToArray()`), in BOTH
// spellings, while the `.Keys` view does not leak there.
//
// WHAT THE DOCUMENTS REQUIRE.
//
//   * stdlib §4.8 *Dictionary<K, V>* declares the two views as BORROWING:
//     "public readonly property Keys: IReadOnlyCollection<K>;" /
//     "public readonly property Values: IReadOnlyCollection<V>;" — and the
//     borrowed view has no runtime object of its own, so the COMPILER
//     materializes the read as a fresh `Array<V>` snapshot.
//   * stdlib §4.9 *Keys and Values*: the views are "owned by the collection
//     and handed out as receiver-sourced borrows" — so a materialized read is
//     a COMPILER-PRODUCED temporary, and §28.3.11 disposes an unbound owned
//     temporary "at the end of the full expression in which it is produced".
//   * spec §28.3.11 (v0.361) *Unbound owned temporaries* / §28.9 (v0.361):
//     every produced, not-yet-consumed unbound owned temporary is disposed
//     exactly once.
//
// THE DEFECT. The `.Values` view has no table-owned view (#9376 gives the
// `Keys` view one — `lowerDictOwnedKeysView`, the `bz_dict_keys_view_acquire`
// + `bz_lazy_own_source` pair — so the `Keys` view mints NO snapshot), so a
// `Values` source is a plain snapshot (`bz_dict_values_gen` ->
// `bz_array_alloc` / `bz_array_add`). The §5 MATERIALIZER path
// (`tryLowerLazyLinqCall`'s `ToArray` arm -> `lowerToLazyEnumerator`) BORROWED
// that snapshot (`bz_lazy_from_array`) and nothing gave it back: the
// materializer passes `outRecvArr = nullptr`, so no caller reclaims it, and
// the `#9490` release registration (`registerDictViewSnapshotTempK8`) fires
// only in `tryLowerCollectionInstanceCall`'s EAGER-terminal branch. Hence the
// asymmetry: an EAGER terminal over the `Values` view (`d.Values.Sum()`) is
// released, and a MATERIALIZER over it (`d.Values.ToArray()`) is not.
//
// MEASURED (lane r45-m107, `bezelc --sanitize=address`, 200 evaluations of
// the issue's own repro): "SUMMARY: AddressSanitizer: 25600 byte(s) leaked
// in 400 allocation(s)" — the snapshot (128 B per evaluation: the array
// header plus its element buffer) on EVERY path, in BOTH spellings
// (`d.Values.ToArray()` and `q?.Values.ToArray()` leak the same). The
// byte-identical `d.Keys.ToArray()` leaks NOTHING.
//
// WHY THE ORACLE IS `runAotChecked`. The subject is a LEAK, so the generated
// code must be compiled with AddressSanitizer: `runAotChecked` differs from
// `runAot` by exactly that one bit (`opts.sanitizeAddress`), and
// LeakSanitizer's SUMMARY line is what the rows read.
//
// WHY EVERY ROW LOOPS 200 TIMES. A one-shot leak repro can hide under the
// sanitizer's noise (CLAUDE.md, *Test and oracle rules*: "one-shot leak
// repros (loop 50-500x)"); the leak rows loop the evaluation 200x so the
// leak is 200 x 128 B and unmistakable.
//
// THE CONTROLS. The `.Keys`-view twin and the EAGER-terminal row are green on
// the BASE as well as on the tip: the first pins that the `Keys` view's
// table-owned view (#9376) still owns its own array — the fix must not make
// the lazy own it as well (two owners, one free: a double free) — and the
// second pins that the EAGER terminal's own `#9490` discharge still fires.
//
// NOT IN SCOPE. The `Values` view's snapshot read as a VALUE and never
// consumed (`var v := d.Values;`, `d.Values.Count`) still leaks — that is
// #9295 ("every read of a Dictionary `.Keys` / `.Values` view leaks a rebuilt
// snapshot").

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

// The issue's own repro, VERBATIM from #10575's body: 200 evaluations of the
// `.` spelling of the `Values` view of a `Dictionary<int, int>` under a
// MATERIALIZER terminal.
const char* kValuesToArray =
    "module M10575Values;\n"
    "\n"
    "import System;\n"
    "import System.Collections.Generic;\n"
    "\n"
    "public class Program\n"
    "  public static method Main()\n"
    "    using var d := new Dictionary<int, int>();\n"
    "    d[1] := 7;\n"
    "    d[2] := 9;\n"
    "    var i := 0;\n"
    "    while i < 200 do\n"
    "      using var a := d.Values.ToArray();\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    Console.WriteLine(\"done\");\n"
    "  end Main;\n"
    "end Program;\n";

// The `?.` spelling of the same shape: the two spellings AGREE about the
// leak (both leak it), and the fix must make both clean.
const char* kQmarkValuesToArray =
    "module M10575Qmark;\n"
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
    "    var i := 0;\n"
    "    while i < 200 do\n"
    "      using var a := q?.Values.ToArray();\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    Console.WriteLine(\"done\");\n"
    "  end Main;\n"
    "end Program;\n";

// The DEFERRED-pipeline row: the same source under a LAZY operator whose
// pipeline outlives the expression that produced it
// (`using var q := d.Values.Where(...)`). The snapshot must stay alive until
// the pipeline is consumed and disposed — a discharge at the end of the
// producing expression would free it while the pipeline still reads it (a
// use-after-free).
const char* kValuesWhereToArray =
    "module M10575Where;\n"
    "\n"
    "import System;\n"
    "import System.Collections.Generic;\n"
    "\n"
    "public class Program\n"
    "  public static method Main()\n"
    "    using var d := new Dictionary<int, int>();\n"
    "    d[1] := 7;\n"
    "    d[2] := 9;\n"
    "    var i := 0;\n"
    "    while i < 200 do\n"
    "      using var q := d.Values.Where(lambda(x) => x > 0);\n"
    "      using var a := q.ToArray();\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    Console.WriteLine(\"done\");\n"
    "  end Main;\n"
    "end Program;\n";

// The VALUE row: the materialized result holds the values, in take order, and
// the fix must not change it.
const char* kValuesToArrayValue =
    "module M10575Value;\n"
    "\n"
    "import System;\n"
    "import System.Collections.Generic;\n"
    "\n"
    "public class Program\n"
    "  public static method Main()\n"
    "    using var d := new Dictionary<int, int>();\n"
    "    d[1] := 7;\n"
    "    d[2] := 9;\n"
    "    using var a := d.Values.ToArray();\n"
    "    Console.WriteLine(a.Count);\n"
    "    Console.WriteLine(a[0]);\n"
    "    Console.WriteLine(a[1]);\n"
    "    Console.WriteLine(\"done\");\n"
    "  end Main;\n"
    "end Program;\n";

// The CONTROL: the `.Keys`-view twin of the same shape — the same terminal,
// the same 200 evaluations. The `Keys` view has the table's OWN view (#9376),
// so it mints no snapshot and leaks NOTHING on the base; it must keep leaking
// nothing after the fix (the lazy must NOT own the table's view as well).
const char* kKeysToArray =
    "module M10575Keys;\n"
    "\n"
    "import System;\n"
    "import System.Collections.Generic;\n"
    "\n"
    "public class Program\n"
    "  public static method Main()\n"
    "    using var d := new Dictionary<int, int>();\n"
    "    d[1] := 7;\n"
    "    d[2] := 9;\n"
    "    var i := 0;\n"
    "    while i < 200 do\n"
    "      using var a := d.Keys.ToArray();\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    Console.WriteLine(\"done\");\n"
    "  end Main;\n"
    "end Program;\n";

// The CONTROL: the EAGER terminal over the same `Values` view — the
// `#9490` release registration discharges that snapshot at the K8 boundary.
// GREEN on the BASE as well as on the tip; the fix must not discharge it
// twice.
const char* kValuesSum =
    "module M10575Sum;\n"
    "\n"
    "import System;\n"
    "import System.Collections.Generic;\n"
    "\n"
    "public class Program\n"
    "  public static method Main()\n"
    "    using var d := new Dictionary<int, int>();\n"
    "    d[1] := 7;\n"
    "    d[2] := 9;\n"
    "    var total := 0;\n"
    "    var i := 0;\n"
    "    while i < 200 do\n"
    "      total := total + d.Values.Sum();\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    Console.WriteLine(total);\n"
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
// stdlib §4.8 / §4.9 + spec §28.3.11 / §28.9 (v0.361): the `Values` view's
// materialized snapshot must not survive the MATERIALIZER terminal that
// consumed it — the `Keys` view of the very same table leaves none.
BEZEL_TEST(dict_values_view_materializer_snapshot_10575,
           values_toarray_leaves_no_snapshot_behind) {
    const JitResult r = runAotChecked(kValuesToArray);
    expectClean(r, 0, "done\n");
}

// The `?.` spelling of the same shape: the two spellings AGREE about the leak
// (both leak it), and the fix must make both clean.
BEZEL_TEST(dict_values_view_materializer_snapshot_10575,
           qmark_values_toarray_leaves_no_snapshot_behind) {
    const JitResult r = runAotChecked(kQmarkValuesToArray);
    expectClean(r, 0, "done\n");
}

// The DEFERRED-pipeline row: the snapshot must stay alive while the pipeline
// that reads it is still live, and be reclaimed when that pipeline is
// disposed.
BEZEL_TEST(dict_values_view_materializer_snapshot_10575,
           values_where_toarray_leaves_no_snapshot_behind) {
    const JitResult r = runAotChecked(kValuesWhereToArray);
    expectClean(r, 0, "done\n");
}

// The VALUE row: the materialized result holds the values, in take order, and
// the fix must not change it.
BEZEL_TEST(dict_values_view_materializer_snapshot_10575,
           values_toarray_yields_the_values) {
    const JitResult r = runAotChecked(kValuesToArrayValue);
    expectClean(r, 0, "2\n7\n9\ndone\n");
}

// ── THE CONTROLS ─────────────────────────────────────────────────────────────
// The `.Keys`-view twin of the first row: the same terminal, the same 200
// evaluations. GREEN on the BASE as well as on the tip; RED under a fix that
// made the lazy own the table's own view as well (two owners, one free).
BEZEL_TEST(dict_values_view_materializer_snapshot_10575,
           keys_toarray_control) {
    const JitResult r = runAotChecked(kKeysToArray);
    expectClean(r, 0, "done\n");
}

// The EAGER terminal over the same `Values` view: the `#9490` release
// registration discharges that snapshot at the K8 boundary. GREEN on the BASE
// as well as on the tip; RED under a fix that discharged it twice.
BEZEL_TEST(dict_values_view_materializer_snapshot_10575,
           values_sum_control) {
    const JitResult r = runAotChecked(kValuesSum);
    expectClean(r, 0, "3200\ndone\n");
}
