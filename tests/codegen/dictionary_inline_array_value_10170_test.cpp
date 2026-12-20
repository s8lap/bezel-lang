// Regression tests for issue #10170 — the indexer GET (`d[k]`) of a
// `Dictionary<K, [N]T>` whose VALUE is an INLINE ARRAY.
//
// WHAT THE DOCUMENTS REQUIRE.
//
//   * spec §15.1 *Inline arrays* (v0.361): "The type `[N]T` is an inline array
//     of N elements of type T." — and spec §3.2 *Reference vs. value types*
//     (v0.361) lists inline arrays among the value types ("Records, enums,
//     choices, primitives, inline arrays (`[N]T`, …), and the unit type are
//     value types"), so an inline array is COPIED, never aliased.
//   * stdlib §4.8 `Dictionary<K, V>` (v0.361) declares
//         public method Add(key: K, value: V);
//     with no restriction on V, and the indexer `this[key]` reads a stored V
//     back. A V that can be STORED must also be READ back.
//   * spec §28.11 *Collection element ownership* (v0.361): the value slot's
//     ownership policy — the slot's box holds the +1 on the elements it
//     copied in, and the box's release drains it.
//
// THE DEFECT. The dictionary's value slot is a pointer-sized `void*`. An
// aggregate V (a record, a nullable value type, a choice, an inline array) is
// stored BOXED — one heap block per value, holding the value's own bytes —
// and every site that stores or loads the slot must agree on that ONE
// decision. The encode side already reads the SHARED predicate
// `dictValueIsBoxedStruct` (`src/codegen/LlvmBackend_impl.hpp`, widened by
// #10092 from `isStructTy()` to `isAggregateType()`), and so does
// `decodeDictValueAt` (LlvmBackend_Stmts.cpp), which serves `TryGetValue` /
// `GetOrNull`.
//
// The indexer GET did not: `lowerCollectionIndexerGet`
// (src/codegen/LlvmBackend_Assign.cpp) kept its OWN copy of the decision, and
// that copy was still `valLlvm->isStructTy()`. An INLINE ARRAY lowers to the
// LLVM ARRAY type `[2 x ptr]`, not to a struct, so the copy sent it down the
// SCALAR arm and the decoder emitted `trunc i64 → [2 x ptr]`, which the IR
// verifier rejects:
//
//     Trunc only produces integer
//       %203 = trunc i64 %202 to [2 x ptr]
//     bezelc: codegen error: IR verification failed (malformed IR emitted)
//
// ⇒ `d[k]` on a `Dictionary<int, [2]string>` did not compile at all, although
// `d.Add(k, a)` (the store side, #10092) did.
//
// MEASURED on the base (this lane's parent tip, `r44-m96-10092` / 67d502e77):
// the program's own repro below does not compile.
//
// THE FIX. One line: the arm reads the SHARED predicate
// `dictValueIsBoxedStruct(valLlvm)` instead of its own `isStructTy()` copy, so
// the ONE decision has ONE spelling. The widening ADDS the inline-array V and
// narrows nothing: the predicate was `isStructTy()` and is now
// `isAggregateType()` (a struct OR an array), so every V the arm used to load
// out of the box it still loads out of the box, byte for byte.
//
// THE OWNERSHIP HALF. The reader gets a BORROW of the box's bytes, exactly as
// it does for a record V:
//
//   * `var v := d[k];` is NOT scope-end-release-eligible — the eligibility
//     gate (`collectInlineArrayStringCallResultReleaseEligible`, #4296)
//     registers only a local whose initializer is a CALL or a COLLECTION
//     LITERAL, and an index expression is neither. So `v`'s elements are never
//     released by the reader.
//   * §28.11's value-slot policy is unchanged by the fix: the box holds the
//     +1 on the elements and the box's release drains it; the reader borrows.
//
// ⇒ widening the decode arm to the shared predicate does NOT need a matching
// retain: the box keeps the ownership, and the reader's local is not
// release-eligible.
//
// THE ORACLE. The subject is the VALUE SLOT's decode, so the program PRINTS
// what it read back: the pre-fix compiler never produces the program, and a
// fix that decoded the aggregate wrongly would print a different sum.
//
// WHY THE ROWS MODIFY THE COPY. §3.2 makes an inline array a VALUE type, so
// `var v := d[k];` is a COPY of the stored array — the reader must not hand
// back an alias of the box. The program therefore mutates its copy
// (`v[0] := v[1];`) and RE-READS the slot: the second read must still see the
// STORED value. The two elements have DIFFERENT lengths (`"x{k}"` vs
// `"yy{k}"`) on purpose — if the reader aliased the box, the mutation would
// land in the slot and the re-read would print the mutated value, so the sum
// would differ. A same-length pair would not distinguish the two.
//
// The 200-iteration loop is what makes the leak census meaningful: one
// iteration's leak cannot hide under the sanitizer's noise.
//
// WHY `runAotChecked` AND NOT `runAot`. The generated code is compiled with
// AddressSanitizer, so the value slot's ownership (the +1 the box holds and
// the release the box's free drains) is checked by the sanitizer and not
// merely observed through the printed sum.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

// The issue's own repro, VERBATIM (issue #10170's "Repro" block), extended
// with the copy-mutation and the re-read that the defect's own semantics
// demand: a `Dictionary<int, [2]string>` whose VALUE is an inline array,
// stored 200 times, read back through the indexer, mutated through the reader's
// own copy, and read back again.
//
// The two elements have different lengths on purpose (see the header): the
// re-read's sum is 3160 = 2 × Σₖ (len("x{k}") + len("yy{k}")) — the same as
// the first read's sum. If the reader handed back an ALIAS of the box, the
// mutation would land in the slot and the second sum would be 3360.
//
//   len("x{k}")  = 1 + digits(k)     len("yy{k}") = 2 + digits(k)
//   Σₖ digits(k) = 10·1 + 90·2 + 100·3 = 490
//   Σₖ (len("x{k}") + len("yy{k}")) = 200·3 + 2·490 = 1580   → 2 × 1580 = 3160
//
// (An aliasing reader would print 1580 + 1780 = 3360.)
const char* kRepro =
    "module P;\n"
    "import System;\n"
    "import System.Collections;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var t := 0;\n"
    "    for var k in 0..<200 do\n"
    "      var d := new Dictionary<int, [2]string>();\n"
    "      var a: [2]string := [$\"x{k}\", $\"yy{k}\"];\n"
    "      d.Add(k, a);\n"
    "      var v := d[k];\n"
    "      t := t + v[0].Length + v[1].Length;\n"
    "      v[0] := v[1];\n"
    "      var w := d[k];\n"
    "      t := t + w[0].Length + w[1].Length;\n"
    "    end for;\n"
    "    Console.WriteLine(t);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The sum the program prints (the first read's sum plus the re-read's sum).
const char* kSum = "3160\n";

// The issue's own repro, VERBATIM (issue #10170's "Repro" block, no
// mutation and no re-read): the sum of the lengths of "x0".."x199" and
// "y0".."y199" — Σₖ (len("x{k}") + len("y{k}")) = 200·2 + 2·Σₖ digits(k) =
// 400 + 2·490 = 1380.
const char* kIssueRepro =
    "module P;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var t := 0;\n"
    "    for var k in 0..<200 do\n"
    "      var d := new Dictionary<int, [2]string>();\n"
    "      var a: [2]string := [$\"x{k}\", $\"y{k}\"];\n"
    "      d.Add(k, a);\n"
    "      var v := d[k];\n"
    "      t := t + v[0].Length + v[1].Length;\n"
    "    end for;\n"
    "    Console.WriteLine(t);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The sum the issue's verbatim repro prints.
const char* kIssueSum = "1380\n";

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
//
// The row ALSO requires that the program RAN: a program that never ran (a
// compile failure — the pre-fix state) produces no sanitizer report at all,
// and "no report" must not pass this row as "no leak" — the leak census is
// only meaningful over a run that really happened.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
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

}  // namespace

// ── THE ISSUE'S OWN REPRO ────────────────────────────────────────────────────
// spec §15.1 / §3.2 (an inline array is a value type) + stdlib §4.8
// (`Dictionary<K, V>` admits any V) + §28.11 (the value slot copies the
// value in): the program compiles, the indexer GET round-trips the aggregate,
// the reader's own copy is independent of the stored value, and the sum it
// read back is 3160.
BEZEL_TEST(dictionary_inline_array_value_10170,
           indexer_get_reads_back_the_inline_array_value) {
    const JitResult r = runAotChecked(kRepro);
    didNotCrash(r, 0, std::string(kSum));
}

// The same 200-iteration repro, asserting the OWNERSHIP half: the value
// slot's copy of the array SHARES the `string` elements (§28.11's "shared
// references" slot row), so the box holds ONE +1 on each element — the one
// the source array's scope end hands over — and the box's release drains it.
// A fix that decoded the aggregate but left the box's release a plain
// `free(box)` leaks one string per stored value; a fix that took an EXTRA +1
// at the store site leaks one string per stored value too. Only a loop under
// the sanitizer sees either.
//
// The reader's own local must NOT release what it borrowed: a fix that made
// the reader's local release-eligible would double-release the box's strings
// (the runtime's §28.9 over-release check aborts) — this row sees that too.
BEZEL_TEST(dictionary_inline_array_value_10170,
           indexer_get_leaks_nothing_over_200_iterations) {
    const JitResult r = runAotChecked(kRepro);
    assertNoLeak(r);
}

// The issue's OWN repro, VERBATIM (its "Repro" block, the two elements
// "x{k}" / "y{k}" and no mutation): the program compiles, the indexer GET
// reads the stored inline array back, and the sum it printed is 1380. On the
// pre-fix compiler this program does not compile at all (the IR verifier
// rejects the `trunc i64 -> [2 x ptr]` the decode arm emitted), so the row is
// RED without the fix.
BEZEL_TEST(dictionary_inline_array_value_10170,
           indexer_get_runs_the_issues_verbatim_repro) {
    const JitResult r = runAotChecked(kIssueRepro);
    didNotCrash(r, 0, std::string(kIssueSum));
}
