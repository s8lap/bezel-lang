// Regression tests for issue #9490 — the DICTIONARY-VIEW SNAPSHOT
// (`dict.Values` / `dict.Keys`) that this compiler materializes for stdlib
// §4.8's borrowed views leaked on every path.
//
// WHAT THE DOCUMENTS REQUIRE.
//
//   * stdlib §4.8 *Dictionary<K, V>* declares the two views as BORROWING:
//     "public readonly property Keys: IReadOnlyCollection<K>;" /
//     "public readonly property Values: IReadOnlyCollection<V>;" and states
//     "The `Keys` and `Values` properties return read-only borrowing views;
//     their type is `IReadOnlyCollection<K>` and `IReadOnlyCollection<V>` (the
//     unmodified types, since reading produces borrows). The view objects are
//     owned by the collection and handed out as receiver-sourced borrows (a
//     property getter may not mint — spec §28.6)".
//   * spec §28.3 *Unbound owned temporaries* (v0.360) is the obligation the
//     COMPILER-MATERIALIZED snapshot falls under: the borrowed view has no
//     runtime object of its own, so the compiler builds a fresh `Array<K>` /
//     `Array<V>` snapshot for the read — and that snapshot is a
//     compiler-produced temporary that no local, field or parameter owns.
//     §28.3.11 (v0.359): such a temporary "is disposed at the **end of the
//     full expression** in which it is produced, after every use of it within
//     that expression has completed"; and §28.3's *Exception-path discharge*:
//     "every already-produced, not-yet-consumed unbound owned temporary is
//     disposed during unwinding by the same implicit `try`/`finally` mechanism
//     as named locals".
//
// THE DEFECT. The `Dictionary.Values` / `Dictionary.Keys` expression lowering
// (LlvmBackend_Exprs.cpp) materializes the snapshot with `bz_array_alloc` and
// returns it; NOTHING released it. So the snapshot leaked on EVERY path —
// 20800 B in 400 allocations over 200 evaluations of `d.Values.Sum()` (104 B
// per evaluation: the array header plus its element buffer) — the
// checked-overflow path AND the ordinary one alike. The issue's own reading
// ("the leak is on the exception path") does not hold: the ordinary path
// leaks exactly the same.
//
// The fix registers the snapshot at the receiver's PRODUCTION for release on
// BOTH edges: the K8 full-expression flush (the normal edge) and the scope's
// unwind walk (the exception edge) — the two-edge discipline §28.3 names.
//
// WHY THE ORACLE IS `runAotChecked`. The subject is a LEAK, so the
// generated code must be compiled with AddressSanitizer: `runAotChecked`
// differs from `runAot` by exactly that one bit (`opts.sanitizeAddress`), and
// LeakSanitizer's SUMMARY line is what the rows read. A `runAot` row would be
// blind to the leak unless the whole-suite `BEZEL_AOT_FORCE_SANITIZE=address`
// sweep were on, and a row that cannot fail pins nothing.
//
// WHY EVERY ROW LOOPS 200 TIMES. A one-shot leak repro can hide under the
// sanitizer's noise (CLAUDE.md, *Test and oracle rules*: "one-shot leak
// repros (loop 50–500×)"); the rows loop the evaluation 200× so the leak is
// 200 × 104 B and unmistakable.
//
// WHY THE ROWS ASSERT STDOUT AND THE EXIT CODE. The rows print what the
// program printed (`o` per caught overflow, `or` per caught-and-rethrown
// overflow), so a row also pins that the checked sum still raises
// `OverflowException` and that the handler still runs — the leak fix must not
// silence the exception.
//
// THE ONE CONTROL. The last row is the BOUND-ARRAY twin: the same checked sum
// over a `using var` `Array<int>`, whose backing is released by its own owner.
// It is green on the BASE as well as on the tip, and it goes RED under a
// plausible wrong fix — one that freed the receiver unconditionally, i.e. that
// did not distinguish a compiler-materialized snapshot from an array some
// owner still holds.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

// The issue's own repro, VERBATIM from #9490's body: a `Dictionary<string,int>`
// whose values overflow a checked sum, read through the §4.8 `Values` view,
// 200 times, each overflow caught.
const char* kValuesOverflow =
    "module Conf;\n"
    "public class Program\n"
    "  public static method Main()\n"
    "    using var d := new Dictionary<string, int>();\n"
    "    d.Add(\"a\", 2147483647);\n"
    "    d.Add(\"b\", 1);\n"
    "    var i := 0;\n"
    "    while i < 200 do\n"
    "      try\n"
    "        Console.WriteLine(d.Values.Sum());\n"
    "      catch\n"
    "        OverflowException => Console.WriteLine(\"o\"),\n"
    "      end try;\n"
    "      i := i + 1;\n"
    "    end;\n"
    "  end Main;\n"
    "end Program;\n";

// The `Keys` TWIN of the same shape: the §4.8 `Keys` view of a
// `Dictionary<int,int>` whose KEYS overflow the same checked sum. The key
// column is the one the `Keys` view reads (genericArgs[0]), so the sum
// overflows exactly as the value column does.
const char* kKeysOverflow =
    "module Conf;\n"
    "public class Program\n"
    "  public static method Main()\n"
    "    using var d := new Dictionary<int, int>();\n"
    "    d.Add(2147483647, 1);\n"
    "    d.Add(1, 2);\n"
    "    var i := 0;\n"
    "    while i < 200 do\n"
    "      try\n"
    "        Console.WriteLine(d.Keys.Sum());\n"
    "      catch\n"
    "        OverflowException => Console.WriteLine(\"o\"),\n"
    "      end try;\n"
    "      i := i + 1;\n"
    "    end;\n"
    "  end Main;\n"
    "end Program;\n";

// The CAUGHT-AND-RETHROWN row: the inner handler prints and re-raises, the
// outer handler prints the re-raised exception. The snapshot must be released
// on the UNWIND edge that the re-raise takes, not only on the edge that
// returns normally.
const char* kCaughtAndRethrown =
    "module Conf;\n"
    "public class Program\n"
    "  public static method Main()\n"
    "    using var d := new Dictionary<string, int>();\n"
    "    d.Add(\"a\", 2147483647);\n"
    "    d.Add(\"b\", 1);\n"
    "    var i := 0;\n"
    "    while i < 200 do\n"
    "      try\n"
    "        try\n"
    "          Console.WriteLine(d.Values.Sum());\n"
    "        catch\n"
    "          OverflowException => do\n"
    "            Console.WriteLine(\"o\");\n"
    "            throw;\n"
    "          end;\n"
    "        end try;\n"
    "      catch\n"
    "        OverflowException => Console.WriteLine(\"r\"),\n"
    "      end try;\n"
    "      i := i + 1;\n"
    "    end;\n"
    "  end Main;\n"
    "end Program;\n";

// The ORDINARY (non-overflow) row: the same view read on the path that does
// NOT throw. §28.3.11 disposes the snapshot "at the end of the full
// expression" — the NORMAL edge — so this row pins that edge too. (It leaked
// the same 104 B per evaluation on the base: the defect was never specific to
// the throwing path.)
const char* kValuesOrdinary =
    "module Conf;\n"
    "public class Program\n"
    "  public static method Main()\n"
    "    using var d := new Dictionary<string, int>();\n"
    "    d.Add(\"a\", 2);\n"
    "    d.Add(\"b\", 3);\n"
    "    var i := 0;\n"
    "    while i < 200 do\n"
    "      Console.WriteLine(d.Values.Sum());\n"
    "      i := i + 1;\n"
    "    end;\n"
    "  end Main;\n"
    "end Program;\n";

// The CONTROL: the same checked sum over a BOUND `Array<int>` — an array some
// owner holds, not a compiler-materialized snapshot.
const char* kBoundArrayOverflow =
    "module Conf;\n"
    "public class Program\n"
    "  public static method Main()\n"
    "    using var a := new Array<int>();\n"
    "    a.Add(2147483647);\n"
    "    a.Add(1);\n"
    "    var i := 0;\n"
    "    while i < 200 do\n"
    "      try\n"
    "        Console.WriteLine(a.Sum());\n"
    "      catch\n"
    "        OverflowException => Console.WriteLine(\"o\"),\n"
    "      end try;\n"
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

// 200 lines of `out`.
std::string repeated(const std::string& line, int times) {
    std::string s;
    for (int i = 0; i < times; ++i) s += line;
    return s;
}

}  // namespace

// ── THE ISSUE'S OWN REPRO ────────────────────────────────────────────────────
// stdlib §4.8 + spec §28.3/§28.3.11 (v0.360): the `Values` view's snapshot
// is a compiler-produced temporary; the checked sum over it still raises
// `OverflowException`, and the snapshot must not survive the throw.
BEZEL_TEST(dict_values_sum_snapshot_9490,
           values_sum_checked_sum_overflow_releases_snapshot) {
    const JitResult r = runAotChecked(kValuesOverflow);
    expectClean(r, 0, repeated("o\n", 200));
}

// The `Keys` TWIN: the sibling §4.8 view, read through the key column, with
// the same checked overflow on the same edge.
BEZEL_TEST(dict_values_sum_snapshot_9490,
           keys_sum_checked_sum_overflow_releases_snapshot) {
    const JitResult r = runAotChecked(kKeysOverflow);
    expectClean(r, 0, repeated("o\n", 200));
}

// The CAUGHT-AND-RETHROWN row: the re-raise takes the UNWIND edge, so this
// pins that edge specifically (the handler prints `o`, the re-raised
// exception reaches the outer handler, which prints `r` — one line each).
BEZEL_TEST(dict_values_sum_snapshot_9490,
           values_sum_checked_sum_overflow_caught_and_rethrown_releases_snapshot) {
    const JitResult r = runAotChecked(kCaughtAndRethrown);
    expectClean(r, 0, repeated("o\nr\n", 200));
}

// The ORDINARY row: the NORMAL edge — the snapshot is released at the end of
// the full expression, with no exception anywhere.
BEZEL_TEST(dict_values_sum_snapshot_9490,
           values_sum_ordinary_releases_snapshot) {
    const JitResult r = runAotChecked(kValuesOrdinary);
    expectClean(r, 0, repeated("5\n", 200));
}

// ── THE CONTROL ──────────────────────────────────────────────────────────────
// The BOUND-ARRAY twin of the first row: the same checked sum over an array
// some owner holds. Green on the BASE as well as on the tip; RED under a fix
// that freed the receiver without distinguishing a compiler-materialized
// snapshot from an owned array.
BEZEL_TEST(dict_values_sum_snapshot_9490,
           bound_array_sum_checked_sum_overflow_control) {
    const JitResult r = runAotChecked(kBoundArrayOverflow);
    expectClean(r, 0, repeated("o\n", 200));
}
