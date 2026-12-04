// Codegen — fix #10177 (§28.9 / §28.11, v0.361): a `Dictionary<K, V>` whose V
// is a RECORD with a `string` field leaks one string per stored value when
// the record is handed to the dictionary as a LOCAL.
//
// THE DEFECT. The value slot's ownership is decided in TWO places, and for a
// BORROWED aggregate V they disagreed:
//
//   * the TAKE half (`boxValueNeedsStringRetain`,
//     `src/codegen/LlvmBackend_Disposal.cpp`; called from the two Dictionary
//     value-store arms — `LlvmBackend_Calls.cpp`'s `encodeValue` for
//     `Add` / `TryAdd` and `LlvmBackend_Assign.cpp`'s `encodeValue` for the
//     indexer-set) sees a value expression that is not a +1 producer (an
//     identifier — a local), so it RETAINS the record's string field: the
//     string carries the local's own +1 AND the box's +1;
//   * the ESCAPE half (`StringEscapeWalker`, `LlvmBackend_Setup.cpp`) read the
//     store as a conservative ESCAPE — a call argument is one — so the
//     source's scope-end release was never armed: the source's +1 was
//     STRANDED beside the box's.
//
// ⇒ the string carried two +1 and the box's give-back (`bz$recValBoxFree$P`,
// the per-V freer) drained one: one +1 per stored value was never given back.
//
// MEASURED (the issue's own numbers, `bezelc --sanitize=address`, 200
// iterations): "SUMMARY: AddressSanitizer: 7290 byte(s) leaked in 400
// allocation(s)". The inline twin (`d.Add(k, new P(k, $"x{k}"))`) is clean on
// the base: there the take half sees a +1 producer and does not retain, so
// the transfer is exact.
//
// THE FIX (`LlvmBackend_Setup.cpp`, the walker's two new arms). §28.11's
// element slot policy puts a runtime-managed reference in a borrowing
// collection's slot in the SHARED-reference row: its store "stores the
// reference", so the collection co-owns a reference of its own and the source
// holder keeps its own +1 — the store TAKES a reference of its own and the
// source keeps its own. So the store is a
// CALL-BOUNDED BORROW of the source's reference, not an escape of it, and the
// source's scope-end release must fire. This is #8278's fact for a `string`
// value slot's indexer-set; these arms are the RECORD-value twin (the call
// form `Add` / `TryAdd`, and the indexer-set form `d[k] := a`).
//
// THE GATE ON THE READ SIDE (the other half of the same argument). The COPY
// the dictionary hands OUT takes NO reference of its own (#9203): it borrows
// the slot's reference. So a copy that outlives the slot dangles the moment
// the slot gives its reference back — and it is the SOURCE's scope-end
// release (the fix) that makes the string die with the slot. The arms
// therefore arm the source's release only where the slot's contents cannot
// be read out (`dictValueSlotStoreBorrowSafe`): the dictionary must neither
// escape its scope nor have its value slot read out. Where it can, the
// conservative escape stands (the leak), which is the direction that never
// dangles — the last row below pins that.
//
// The arms ONLY ARM: they turn the conservative ESCAPE (a leak) into the
// call-bounded borrow. They never turn a borrow into an escape and never
// disarm another arm's answer, so every other escaping use of the local still
// taints it and a shape that is clean on the base stays clean.
//
// GATES (each one is a shape that must keep its conservative verdict):
//   * a built-in BORROWING dictionary only — `OwningDictionary` TRANSFERS the
//     value (it nulls the source slot), so the source's +1 must NOT be
//     released again; a user class named `Dictionary` is not the built-in;
//   * a NON-NULLABLE RECORD value — a nullable V's box releases without a
//     matching retain (#9233), so the source's release stays suppressed there;
//     a CHOICE V is #9276's twin;
//   * the record walk only (`recordFieldReleaseMode`), and not inside a lambda
//     body (a store there outlives the producing scope).
//
// THE ROWS. Each loops 200x (a one-shot leak can hide under the sanitizer's
// noise) and asserts the exact stdout and the exit code. The four leak rows
// are RED on the base (the leak) and green with the fix; the fifth row pins
// the NO-CRASH invariant of the read-out interaction and is green on both.
//
// RESIDUAL (not this issue's scope, and NOT a regression of it): the copy the
// dictionary hands out takes no reference of its own (#9203), so a copy read
// out of the dictionary and used after the dictionary's death is #9203's
// defect — for the INLINE source it is already a SEGV on the base. The fix
// does not change that shape's verdict (the gate above keeps the
// conservative escape there), and this file pins the no-crash half of it.

#include <string>

#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;
using bezel::test::aot_detail::hasSanitizerReport;

namespace {

bool has(const std::string& hay, const char* needle) {
    return hay.find(needle) != std::string::npos;
}

}  // namespace

// The FAIL-WITHOUT oracle: an ASan / LSan report headline in the program's
// output. The harness's own helper (tests/support/aot_support.hpp:
// `aot_detail::hasSanitizerReport`) — the same one the neighbouring leak rows
// use (e.g. tests/codegen/environment_get_leak_7950_test.cpp).
//
// WHY THE ROWS NEED IT. The harness runs the generated-code ASan binary with
// `ASAN_OPTIONS=detect_leaks=1:exitcode=0:abort_on_error=0` under the
// opt-in leak oracle (`BEZEL_AOT_DETECT_LEAKS=strict`, #4638): a leak does NOT
// change the program's exit code by itself, so the exit-code pin alone cannot
// see the leak this issue is about — the REPORT is the oracle (the harness's
// own comment: "the presence of a report — not the bare exit code — is the
// reliable oracle"), and in strict mode the harness turns it into
// `exitCode = -1` plus an Error diagnostic.

// ---------------------------------------------------------------------------
// The issue's own repro: a record V with a `string` field, the record built
// as a LOCAL and handed to `Add`. FAIL-WITHOUT: 7290 B / 400 allocations over
// 200 iterations (the issue's own measurement). PASS-WITH: LSan-clean, and
// the loop prints the accumulated count.
// ---------------------------------------------------------------------------

BEZEL_TEST(dict_record_value_local_release_10177,
           record_value_local_add_no_leak_4_8) {
    const std::string src =
        "module M; "
        "import System; "
        "import System.Collections; "
        "public record P(X: int, S: string); "
        "public class Program "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var k in 0..<200 do "
        "      var d := new Dictionary<int, P>(); "
        "      var a := new P(k, $\"x{k}\"); "
        "      d.Add(k, a); "
        "      t := t + d.Count; "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program; ";
    JitResult r = runAotChecked(src);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_FALSE(hasSanitizerReport(r.stdoutText));  // ASan/LSan-clean
    BEZEL_EXPECT_TRUE(has(r.stdoutText, "200"));
}

// ---------------------------------------------------------------------------
// The INDEXER-SET twin (`d[k] := a`) — the same two halves, the other store
// site (`LlvmBackend_Assign.cpp`'s `lowerCollectionIndexerSet`). FAIL-WITHOUT:
// 7290 B / 400 allocations; PASS-WITH: LSan-clean.
// ---------------------------------------------------------------------------

BEZEL_TEST(dict_record_value_local_release_10177,
           record_value_local_indexer_set_no_leak_4_8) {
    const std::string src =
        "module M; "
        "import System; "
        "import System.Collections; "
        "public record P(X: int, S: string); "
        "public class Program "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var k in 0..<200 do "
        "      var d := new Dictionary<int, P>(); "
        "      var a := new P(k, $\"x{k}\"); "
        "      d[k] := a; "
        "      t := t + d.Count; "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program; ";
    JitResult r = runAotChecked(src);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_FALSE(hasSanitizerReport(r.stdoutText));  // ASan/LSan-clean
    BEZEL_EXPECT_TRUE(has(r.stdoutText, "200"));
}

// ---------------------------------------------------------------------------
// A record with TWO string fields — the take half retains EVERY reachable
// string field of the value (`emitRecordStringFieldRetains_impl`), so the
// source local must release BOTH of them at its scope end. FAIL-WITHOUT:
// 14580 B / 800 allocations over 200 iterations (two strings per stored
// value); PASS-WITH: LSan-clean.
// ---------------------------------------------------------------------------

BEZEL_TEST(dict_record_value_local_release_10177,
           record_value_two_string_fields_local_add_no_leak_4_8) {
    const std::string src =
        "module M; "
        "import System; "
        "import System.Collections; "
        "public record P(X: int, S: string, T: string); "
        "public class Program "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var k in 0..<200 do "
        "      var d := new Dictionary<int, P>(); "
        "      var a := new P(k, $\"x{k}\", $\"y{k}\"); "
        "      d.Add(k, a); "
        "      t := t + d.Count; "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program; ";
    JitResult r = runAotChecked(src);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_FALSE(hasSanitizerReport(r.stdoutText));  // ASan/LSan-clean
    BEZEL_EXPECT_TRUE(has(r.stdoutText, "200"));
}

// ---------------------------------------------------------------------------
// The record local is READ AFTER the store — the must-not-dangle shape: the
// source local keeps its own reference (the slot has one of its own), so the
// read is of a live string, and the source's release at ITS scope end is what
// gives that reference back. The read is inside the loop's body, i.e. before
// the local's scope end and before the dictionary's death. The accumulated
// value is the count (200) plus the sum of the 200 string lengths (690: ten
// two-character names "x0".."x9", ninety three-character names "x10".."x99"
// and a hundred four-character names "x100".."x199" — 20 + 270 + 400).
// FAIL-WITHOUT: 7290 B / 400 allocations; PASS-WITH: LSan-clean, prints 890.
// ---------------------------------------------------------------------------

BEZEL_TEST(dict_record_value_local_release_10177,
           record_value_local_read_after_add_no_leak_4_8) {
    const std::string src =
        "module M; "
        "import System; "
        "import System.Collections; "
        "public record P(X: int, S: string); "
        "public class Program "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var k in 0..<200 do "
        "      var d := new Dictionary<int, P>(); "
        "      var a := new P(k, $\"x{k}\"); "
        "      d.Add(k, a); "
        "      t := t + a.S.Length; "
        "      t := t + d.Count; "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program; ";
    JitResult r = runAotChecked(src);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_FALSE(hasSanitizerReport(r.stdoutText));  // ASan/LSan-clean
    BEZEL_EXPECT_TRUE(has(r.stdoutText, "890"));
}

// ---------------------------------------------------------------------------
// The READ-OUT interaction — the shape the fix's READ-SIDE gate governs.
//
// A copy read OUT of a dictionary's value slot takes NO reference of its own
// (#9203): it borrows the slot's reference. Here the copy is read out by a
// CALLEE (`Get(d, "a")`) and returned, so it outlives the dictionary — and
// the dictionary is PASSED TO A CALL, which is exactly what the fix's gate
// (`dictValueSlotStoreBorrowSafe`) refuses: the dictionary escapes its scope,
// so the store keeps the conservative escape and the source's +1 is NOT
// discharged. The shape therefore keeps the base's verdict — it prints
// "name7" and neither leaks nor crashes.
//
// WITHOUT THE GATE the store would discharge the source's +1, the string
// would die with the dictionary's slot, and the returned copy would read a
// freed string: MEASURED on the gate-less build as an AddressSanitizer SEGV
// in `bz_string_to_utf8z` (`read9203_local.bzl`).
//
// This row is the NO-CRASH pin for that interaction (green on the base and on
// the tip); the leak the conservative escape leaves there is #9203's residual,
// not this issue's.
// ---------------------------------------------------------------------------

BEZEL_TEST(dict_record_value_local_release_10177,
           record_value_read_out_copy_does_not_crash_4_8) {
    const std::string src =
        "module M; "
        "import System; "
        "import System.Collections; "
        "public record Entry(Name: string, N: int); "
        "public class Program "
        "  public static method Get(d: Dictionary<string, Entry>, k: string): Entry => d[k]; "
        "  public static method Make(i: int): Entry "
        "    using var d := new Dictionary<string, Entry>(); "
        "    var e := new Entry(\"name\" + i.ToString(), i); "
        "    d[\"a\"] := e; "
        "    return Get(d, \"a\"); "
        "  end Make; "
        "  public static method Main() "
        "    var e := Make(7); "
        "    Console.WriteLine(e.Name); "
        "  end Main; "
        "end Program; ";
    JitResult r = runAotChecked(src);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_FALSE(hasSanitizerReport(r.stdoutText));  // ASan/LSan-clean
    BEZEL_EXPECT_TRUE(has(r.stdoutText, "name7"));
}
