// fix #9975 — a `DictionaryEntry<K, V>` record is implicitly converted to a
// PRIMITIVE at an ordinary assignment (`var n: int := e`), SILENTLY: the
// `int` slot holds the entry record's ADDRESS.
//
// §5.1 (v0.361): the implicit-conversion table is CLOSED — it lists the
// numeric widening/narrowing rows, the nullable rows, the reference
// conversions and the boxing row, and NO record→primitive row. The element
// of a `Dictionary<K, V>` / `SortedDictionary<K, V>` is the RECORD
// `DictionaryEntry<K, V>` — stdlib §4.8 (v0.355) declares
// `public record DictionaryEntry<K, V>(Key: K, Value: V);` — so
// `var n: int := e` over an entry has no row to satisfy and must be refused.
//
// MEASURED on the base (r30-c1 @ 7dfe30c70), before the fix:
//   * `var n: int := e` compiled, ran, and printed the entry's ADDRESS
//     (924713024 in one run — the issue's own run printed 870417968; the
//     same defect, a different address);
//   * at a `string` / `char` / `bool` target the same read emitted MALFORMED
//     IR ("Call parameter type does not match function signature!", "Trunc
//     only operates on integer") and the LLVM verifier ABORTED the compile;
//   * `e in d` (the §17.5 key-membership form) and `Take(e)` at a user
//     `method Take(s: string)` did the same.
//
// THE CAUSE. `DictionaryEntry<K, V>` has no user TypeSymbol under EITHER
// carrier of the name (`declaration == nullptr`), and every record arm of
// `checkAssignable` keys on `from->declaration`, so the entry fell through
// all of them to the catch-all accept. `headName()` is the one spelling that
// recognises both carriers — the synthetic `importedName="DictionaryEntry"`
// tag (the `for`-handler element type) and the WRITTEN annotation's astNode
// head (§29.2's wrap face) — so the rule below covers both.
//
// THE ONE EXEMPTION, and it is NOT in this file. `Dictionary<K, V>`'s
// entry-shaped members — `Add(entry)`, `Contains(entry)`, `Remove(entry)`,
// the `ICollection<DictionaryEntry<K, V>>` forms of stdlib §4.8 (and stdlib
// §1's elision rule) — take an ENTRY, so the entry is admitted there. The
// exemption is stated at the one call site that knows the position is
// entry-shaped (`checkBuiltinCollectionCallArgs`), and the twins that pin it
// are the producer's corpus-candidates, not gtest rows: a base-green control
// is a conformance case (lane contract §7), and `tests/sema/
// dictionary_add_entry_8169_test.cpp` plus the rule-corpus case
// `l4_8_0903` already pin the entry-shaped surface.
//
// RED WITHOUT THE FIX: on the base the first program COMPILES (silently) and
// the second COMPILES into malformed IR, so neither draws the §5.1
// diagnostic these rows assert. Both rows assert the SPECIFIC diagnostic —
// `failedAtCompileTimeWithRealLocation` alone returns TRUE on a crash's own
// backstop diagnostic, and the base's second program is exactly such a case.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::diagnosticMessageContains;

namespace {

// The §5.1 diagnostic this fix adds: the closed table has no record→primitive
// row, and the source is the entry record.
const char* kNoRecordToPrimitive = "\xC2\xA7""5.1";

// The name of the record the source is.
const char* kEntryName = "DictionaryEntry";

void expectEntryToPrimitiveRefused(const JitResult& r) {
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kNoRecordToPrimitive));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kEntryName));
    // The base's second program reached the back end and the LLVM verifier
    // aborted the compile; the fixed compiler must not report that.
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "IR verification failed"));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "compiler CRASHED"));
}

}  // namespace

// The issue's literal repro, first line: the entry read into an `int`.
//
// §5.1 (v0.361) + stdlib §4.8 (v0.355): the `for` source's element type is
// the record `DictionaryEntry<K, V>`, and §5.1 has no implicit conversion
// from a record to a primitive type. On the base this compiled and printed
// the record's ADDRESS.
BEZEL_TEST(sema_dictionary_entry_assign_9975,
           dictionary_entry_to_int_is_refused_spec_5_1) {
    auto r = runAot(R"(
module P9975;
public class Program
  public static method Main(): int
    var d := new Dictionary<string, int>();
    d["a"] := 1;
    for var e in d do
      var n: int := e;
      Console.WriteLine(n);
    end for;
    return 0;
  end Main;
end Program;
)");
    expectEntryToPrimitiveRefused(r);
}

// The issue's literal repro, second line: the same entry read into a
// `string`.
//
// On the base this reached the back end and emitted MALFORMED IR ("Call
// parameter type does not match function signature!"), so the base's
// behaviour here is an ICE, not a silent wrong value — which is why the row
// asserts the SPECIFIC diagnostic.
BEZEL_TEST(sema_dictionary_entry_assign_9975,
           dictionary_entry_to_string_is_refused_spec_5_1) {
    auto r = runAot(R"(
module P9975;
public class Program
  public static method Main(): int
    var d := new Dictionary<string, int>();
    d["a"] := 1;
    for var e in d do
      var s: string := e;
      Console.WriteLine(s);
    end for;
    return 0;
  end Main;
end Program;
)");
    expectEntryToPrimitiveRefused(r);
}

// The WRITTEN carrier of the entry — `new DictionaryEntry<string, int>(…)` —
// is the SAME record, so the same §5.1 rule refuses it at the same target.
// The rule is not carrier-specific: `headName()` reads the synthetic
// `importedName` tag and the written annotation's astNode head alike, the
// same pair the §9.4 `DictionaryEntry` guard reads.
//
// On the base this compiled silently too (the `int` slot took the entry's
// address), so the row is RED without the fix.
BEZEL_TEST(sema_dictionary_entry_assign_9975,
           written_entry_to_int_is_refused_spec_5_1) {
    auto r = runAot(R"(
module P9975;
public class Program
  public static method Main(): int
    var e := new DictionaryEntry<string, int>("a", 1);
    var n: int := e;
    Console.WriteLine(n);
    return 0;
  end Main;
end Program;
)");
    expectEntryToPrimitiveRefused(r);
}
