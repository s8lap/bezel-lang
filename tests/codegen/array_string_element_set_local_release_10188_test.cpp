// Codegen — fix #10188 (§28.9 / §28.11 / §15.4, v0.361): an `Array<string>`
// ELEMENT-SET (`a[0] := s`) of a `string` LOCAL strands the source's reference
// — the take half retains and the escape half suppresses the source's release
// at the same time.
//
// THE DEFECT. The element slot's ownership is decided in TWO places, and for a
// BORROWED source they disagreed:
//
//   * the TAKE half (`lowerCollectionIndexerSet`'s `isStrElemArr` arm,
//     `src/codegen/LlvmBackend_Assign.cpp`) RETAINS the assigned value into the
//     slot before the store — `bz_string_retain(val)` then
//     `bz_array_set_disposing(..., bz$strElemRelease)` — so the COLLECTION
//     takes a reference of its OWN;
//   * the ESCAPE half (`StringEscapeWalker`, `src/codegen/LlvmBackend_Setup.cpp`)
//     read the store as a conservative ESCAPE, so the source local's
//     scope-end release was never armed and its own +1 was STRANDED beside the
//     slot's.
//
// ⇒ the string carried TWO +1 and the collection's release drained ONE: one
// string leaked per assignment.
//
// MEASURED on the base (`r30-c1`), `bezelc --sanitize=address`, 200
// iterations: "SUMMARY: AddressSanitizer: 13000 byte(s) leaked in 400
// allocation(s)" — the issue's own numbers.
//
// THE FIX (`src/codegen/LlvmBackend_Setup.cpp`). §28.11's element-slot policy
// puts a runtime-managed reference in a borrowing collection's slot in the
// SHARED-reference row: the collection co-owns a reference of its own and the
// source holder keeps its own +1 — the store TAKES a reference of its own and
// the source keeps its own, releasing it at its scope end. So the store is a
// CALL-BOUNDED BORROW of the source's reference, not an escape of it, and the
// source's scope-end release must fire. This is #8278's fact for a
// `Dictionary<K, string>`'s indexer-set; the new arm is the ARRAY element-set
// twin of that one (the `IList<string>` receiver included — #2598 put it on the
// same `bz_array_set_disposing` path).
//
// The arm only ARMS: it turns the conservative ESCAPE (the leak) into the
// call-bounded borrow; it never turns a borrow into an escape and never
// disarms another arm's answer, so every other escaping use of the local still
// taints it.
//
// THE ORACLE. `runAotChecked` — the AOT + generated-code ASan/LSan oracle,
// never the deprecated in-process JIT harness (this is ownership work). The
// harness arms LeakSanitizer BY CONSTRUCTION (`runAotCheckedImpl` takes
// `detectLeaks` as a hardcoded `true`), so a leak is a hard failure: the
// sanitizer report makes `r.exitCode` 99 (not 0) and adds an Error diagnostic.
// The rows therefore assert BOTH the exit code AND the absence of a sanitizer
// diagnostic — the latter is the load-bearing half (the report itself is
// written to the program's stderr, so a check on the captured STDOUT alone
// would be vacuous).
//
// LOOPED, NOT ONE-SHOT. Every row runs 200 iterations: a one-shot leak can
// hide under the sanitizer's noise (tests/README.md).
//
// THE ROWS.
//   * the issue's own repro (`Array<string>`);
//   * the `IList<string>` element-set twin (the interface receiver lowers
//     through the same `bz_array_set_disposing` path since #2598);
//   * the source local READ AFTER the store — the must-not-dangle shape: the
//     source keeps its own reference (the slot has one of its own), so the
//     read is of a live string;
//   * the SAME source stored into TWO slots — the source's single +1 is
//     released once and each slot keeps its own.
//
// The base-green shapes (a PARAMETER source, a FIELD source) are NOT rows —
// they are green on the base and pin nothing; they live in the lane's
// `probes/corpus-candidates/` directory with the spec sentence that decides
// them.
//
// RESIDUAL (reported, not fixed here): the copy a collection hands OUT takes
// no reference of its own (#9203 for the dictionary, #8484 for a record
// holding a string read out of a collection), so a copy read out of a slot
// that outlives the slot is that defect's, not this issue's.

#include <cstdlib>
#include <string>

#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "support/aot_support.hpp"          // runAotChecked
#include "support/codegen_support.hpp"      // JitResult
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;
using bezel::test::aot_detail::hasSanitizerReport;

namespace {

bool has(const std::string& hay, const char* needle) {
    return hay.find(needle) != std::string::npos;
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0. The
// harness embeds the sanitizer report in the diagnostic text when it fires;
// `r.ran` is false then too, so a leak fails the row on two independent legs.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    std::string text;
    for (const auto& d : r.diagnostics.diagnostics()) {
        text += d.message;
        text += '\n';
    }
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    BEZEL_EXPECT_TRUE(sawSummary == false);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

}  // namespace

// ---------------------------------------------------------------------------
// The issue's own repro: an `Array<string>` element-set of a string LOCAL.
// FAIL-WITHOUT: 13000 B / 400 allocations over 200 iterations (the issue's own
// measurement). PASS-WITH: LSan-clean, and the loop prints the accumulated
// count (7090 = 200 x 32 (the stored string's length) + the sum of the 200
// "y{k}" lengths: 10 two-character, 90 three-character and 100 four-character
// names = 20 + 270 + 400 = 690).
// ---------------------------------------------------------------------------

BEZEL_TEST(array_string_element_set_local_release_10188,
           array_string_element_set_local_no_leak_28_9) {
    const std::string src =
        "module M; "
        "import System; "
        "public class Program "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var k in 0..<200 do "
        "      var s := $\"SSSSSSSSSSSSSSSSSSSSSSSSSSSSSSSS\"; "
        "      var a: Array<string> := [$\"x{k}\", $\"y{k}\"]; "
        "      a[0] := s; "
        "      t := t + a[0].Length + a[1].Length; "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program; ";
    JitResult r = runAotChecked(src);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    assertNoLeak(r);   // ASan/LSan-clean
    BEZEL_EXPECT_FALSE(hasSanitizerReport(r.stdoutText));
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_TRUE(has(r.stdoutText, "7090"));
}

// ---------------------------------------------------------------------------
// The `IList<string>` ELEMENT-SET twin — the interface receiver lowers through
// the SAME `bz_array_set_disposing` path (issue #401 / #2598: `IList<T>` is
// array-backed), so the escape half must read it the same way. FAIL-WITHOUT:
// the same leak (13000 B / 400 allocations); PASS-WITH: LSan-clean.
// ---------------------------------------------------------------------------

BEZEL_TEST(array_string_element_set_local_release_10188,
           ilist_string_element_set_local_no_leak_28_11) {
    const std::string src =
        "module M; "
        "import System; "
        "import System.Collections; "
        "public class Program "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var k in 0..<200 do "
        "      var s := $\"SSSSSSSSSSSSSSSSSSSSSSSSSSSSSSSS\"; "
        "      var a: IList<string> := new Array<string>(); "
        "      a.Add($\"x{k}\"); "
        "      a.Add($\"y{k}\"); "
        "      a[0] := s; "
        "      t := t + a[0].Length + a[1].Length; "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program; ";
    JitResult r = runAotChecked(src);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    assertNoLeak(r);   // ASan/LSan-clean
    BEZEL_EXPECT_FALSE(hasSanitizerReport(r.stdoutText));
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_TRUE(has(r.stdoutText, "7090"));
}

// ---------------------------------------------------------------------------
// The source local is READ AFTER the store — the must-not-dangle shape. The
// source keeps its own reference (the slot has one of its own), so the read is
// of a live string; the source's release at ITS scope end is what gives that
// reference back. FAIL-WITHOUT: 13000 B / 400 allocations; PASS-WITH:
// LSan-clean, and the loop prints 13490 (7090 plus the 200 x 32 of the
// source's own length).
// ---------------------------------------------------------------------------

BEZEL_TEST(array_string_element_set_local_release_10188,
           array_string_element_set_local_read_after_no_leak_28_9) {
    const std::string src =
        "module M; "
        "import System; "
        "public class Program "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var k in 0..<200 do "
        "      var s := $\"SSSSSSSSSSSSSSSSSSSSSSSSSSSSSSSS\"; "
        "      var a: Array<string> := [$\"x{k}\", $\"y{k}\"]; "
        "      a[0] := s; "
        "      t := t + a[0].Length + a[1].Length + s.Length; "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program; ";
    JitResult r = runAotChecked(src);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    assertNoLeak(r);   // ASan/LSan-clean
    BEZEL_EXPECT_FALSE(hasSanitizerReport(r.stdoutText));
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_TRUE(has(r.stdoutText, "13490"));
}

// ---------------------------------------------------------------------------
// The SAME source stored into TWO slots — the source's single +1 is released
// ONCE (at the source's scope end) and each slot keeps a reference of its own,
// so the two slots are discharged by the two collections' releases and the
// string dies exactly once. FAIL-WITHOUT: the source's +1 is stranded beside
// the two slots' (26000 B / 800 allocations over 200 iterations); PASS-WITH:
// LSan-clean, and the loop prints 12800 (200 x 64: the stored string's length
// read back out of each of the two slots).
// ---------------------------------------------------------------------------

BEZEL_TEST(array_string_element_set_local_release_10188,
           array_string_element_set_two_slots_no_leak_28_11) {
    const std::string src =
        "module M; "
        "import System; "
        "public class Program "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var k in 0..<200 do "
        "      var s := $\"SSSSSSSSSSSSSSSSSSSSSSSSSSSSSSSS\"; "
        "      var a: Array<string> := [$\"x{k}\", $\"y{k}\"]; "
        "      var b: Array<string> := [$\"p{k}\", $\"q{k}\"]; "
        "      a[0] := s; "
        "      b[0] := s; "
        "      t := t + a[0].Length + b[0].Length; "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program; ";
    JitResult r = runAotChecked(src);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    assertNoLeak(r);   // ASan/LSan-clean
    BEZEL_EXPECT_FALSE(hasSanitizerReport(r.stdoutText));
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_TRUE(has(r.stdoutText, "12800"));
}
