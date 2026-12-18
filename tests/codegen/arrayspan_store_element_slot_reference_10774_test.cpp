// Regression test for issue #10774 — an `ArraySpan` store or `Fill` of a
// HEAP STRING over-released the string's refcount (the runtime's §28.9
// "refcount over-release (string)" abort), and an `ArraySpan` store of a
// FUNCTION value was a heap-use-after-free.
//
// THE DEFECT. §4.15 (v0.361): an `ArraySpan<T>` is a VIEW over an `Array<T>`'s
// slots, so a store through it IS a store into the ARRAY's slot — and §28.11's
// element-slot policy (the runtime-managed-reference row: a `string` or a
// function type) is a PAIR: the store "stores the reference", so the
// COLLECTION takes a reference of its OWN on the element it stores, and the
// collection's free gives that reference back.
//
// The DIRECT indexer-set (`a[i] := v`) applies BOTH halves
// (`lowerCollectionIndexerSet`'s `isStrElemArr` / `isFnElemArr` arms: the take
// is `bz_string_retain` / the function slot take, the give-back is the
// DISPOSING setter with the element's release thunk). The SPAN's store applied
// NEITHER: it wrote the value RAW through `bz_array_set`, and so did the
// span's `Fill`. The array's free-time walk then released a reference the slot
// never took.
//
// MEASURED on the base (r30-c1), the issue's own 200-iteration repro under
// `bezelc --sanitize=address` with leak detection:
//
//   t3_arrayspan_store_str_local_S : exit 134 — "refcount over-release
//                                     (string) — two releases for one
//                                     reference; terminating per §28.9"
//   t3_arrayspan_store_str_temp_S  : exit 134 — the same fatal
//   t3_arrayspan_store_fn_temp_S   : AddressSanitizer: heap-use-after-free
//                                     (a READ of size 8) — the closure the
//                                     slot names is released by its own
//                                     producer while the array still names it
//   t3_arrayspan_store_str_local_F : leak — 7290 byte(s) in 400 allocation(s)
//   t3_arrayspan_store_box_*       : leak — the `Object`-element row, a
//                                     separate defect, untouched here
//
// ONE store is BALANCED by accident (the source's single reference was
// transferred into the slot, so the array's free gave back exactly what the
// source held); TWO consumers of the same value — the store AND the `Fill`, or
// two `Fill`s — release the one reference twice, which is the abort.
//
// THE FIX. The take is a RETAIN AT THE READ SITE, and the give-back is the
// DISPOSING setter — ONE shared spelling (`storeRuntimeManagedElementSlot`)
// for the direct indexer-set, the span's indexer-set and the span's `Fill`, so
// the two store sites cannot drift apart again. A `Fill` writes N slots, so it
// takes N references (one per slot) and never transfers the source's single
// one; the walk's own verdicts follow (#10188's array element-set arm and its
// new span twin, plus the span `Fill`'s argument arm) so the SOURCE keeps its
// own +1 and releases it at its scope end.
//
// ORACLE. `runAotChecked` — the checked AOT path with the AddressSanitizer
// pass over the GENERATED code and LeakSanitizer at exit. Every row asserts
// the program's own output AND its exit code AND that LeakSanitizer counted
// nothing, so a silent zero-fill cannot pass. The rows LOOP (200 iterations
// inside the program), so a per-iteration leak cannot hide under the
// sanitizer's noise.
//
// ROWS (all RED on the base, GREEN with the fix).
//   Row 1 — the ISSUE'S OWN REPRO, the heap-STRING case: a `string` local
//           stored into a span and then filled with it. RED on the base (the
//           §28.9 over-release abort, exit 134).
//   Row 2 — the FUNCTION-VALUE twin: a closure local stored into a span and
//           then filled with it. RED on the base (a heap-use-after-free).
//   Row 3 — the FRESH-PRODUCER case: the store's and the fill's value is a
//           +1 producer (a call result), so no local holds a second
//           reference. RED on the base (the same over-release abort).
//   Row 4 — the OUT-OF-RANGE store (the bounds check throws before the
//           store): the source local's reference must still be released at its
//           scope end. RED on the base (a leak of one string per iteration).
//
// per §28.11, §28.9, §4.15, §4.4 (issue #10774)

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

// ── Row 1 (§28.11 / §28.9 / §4.15): the ISSUE'S OWN REPRO, the heap-STRING
// case. A `string` local is stored into an `ArraySpan<string>` and then FILLED
// with it — two consumers of one reference.
//
// RED on the base: the §28.9 over-release abort (exit 134, "refcount
// over-release (string) — two releases for one reference").
BEZEL_TEST(arrayspan_store_element_slot_reference_10774,
           span_store_and_fill_of_a_heap_string_take_a_slot_reference_each_spec_28_11) {
    const std::string src =
        "module M; "
        "import System; "
        "import System.Collections.Generic; "
        "public class Program "
        "  static method Mk(i: int): string => i.ToString() + \"x\"; "
        "  static method Use(x: string): int => x.Length; "
        "  static method Step(i: int): int "
        "    var acc := 0; "
        "    var a := new Array<string>(2, \"d\"); "
        "    var v: string := Mk(i); "
        "    var sp := a.AsSpan(); "
        "    sp[0] := v; "
        "    sp.Fill(v); "
        "    acc := acc + Use(a[0]) + Use(a[1]); "
        "    return acc; "
        "  end Step; "
        "  public static method Main(): int "
        "    var tot := 0; "
        "    for var i in 0..<200 do tot := tot + Step(i); end; "
        "    Console.WriteLine(tot); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAotChecked(src);
    expectClean(r, 0, "1380\n");
}

// ── Row 2 (§28.11 / §28.9 / §4.15): the FUNCTION-VALUE twin. A closure
// local is stored into an `ArraySpan<() -> int>` and then FILLED with it.
//
// RED on the base: a heap-use-after-free — the closure the slot names is
// released by its own producer while the array still names it.
BEZEL_TEST(arrayspan_store_element_slot_reference_10774,
           span_store_and_fill_of_a_function_value_take_a_slot_reference_each_spec_28_11) {
    const std::string src =
        "module M; "
        "import System; "
        "import System.Collections.Generic; "
        "public class Program "
        "  static method Mk(i: int): () -> int "
        "    var s := i.ToString() + \"x\"; "
        "    return lambda() => i + s.Length; "
        "  end Mk; "
        "  static method Use(x: () -> int): int => x(); "
        "  static method Step(i: int): int "
        "    var acc := 0; "
        "    var a := new Array<() -> int>(2, lambda() => 0); "
        "    var v: () -> int := Mk(i); "
        "    var sp := a.AsSpan(); "
        "    sp[0] := v; "
        "    sp.Fill(v); "
        "    acc := acc + Use(a[0]) + Use(a[1]); "
        "    return acc; "
        "  end Step; "
        "  public static method Main(): int "
        "    var tot := 0; "
        "    for var i in 0..<200 do tot := tot + Step(i); end; "
        "    Console.WriteLine(tot); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAotChecked(src);
    expectClean(r, 0, "41180\n");
}

// ── Row 3 (§28.11 / §28.9): the FRESH-PRODUCER case. The store's and the
// fill's value is a +1 producer (a call result), so no local holds a second
// reference: the slots' references are the value's, and the value's own
// reference must be discharged exactly once.
//
// RED on the base: the same §28.9 over-release abort.
BEZEL_TEST(arrayspan_store_element_slot_reference_10774,
           span_store_and_fill_of_a_fresh_string_producer_spec_28_9) {
    const std::string src =
        "module M; "
        "import System; "
        "import System.Collections.Generic; "
        "public class Program "
        "  static method Mk(i: int): string => i.ToString() + \"x\"; "
        "  static method Use(x: string): int => x.Length; "
        "  static method Step(i: int): int "
        "    var acc := 0; "
        "    var a := new Array<string>(2, \"d\"); "
        "    var sp := a.AsSpan(); "
        "    sp[0] := Mk(i); "
        "    sp.Fill(Mk(i)); "
        "    acc := acc + Use(a[0]) + Use(a[1]); "
        "    return acc; "
        "  end Step; "
        "  public static method Main(): int "
        "    var tot := 0; "
        "    for var i in 0..<200 do tot := tot + Step(i); end; "
        "    Console.WriteLine(tot); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAotChecked(src);
    expectClean(r, 0, "1380\n");
}

// ── Row 4 (§28.9 / §28.11): the OUT-OF-RANGE store — the span's bounds check
// throws BEFORE the store, so the slot takes no reference. The source local's
// own reference must still be released at its scope end: the store is a
// BORROW of the source's reference (the slot takes one of its own), not a
// transfer of it.
//
// RED on the base: a leak of one string per iteration (7290 byte(s) in 400
// allocation(s) over the 200 iterations).
BEZEL_TEST(arrayspan_store_element_slot_reference_10774,
           span_store_out_of_range_still_releases_the_source_local_spec_28_9) {
    const std::string src =
        "module M; "
        "import System; "
        "import System.Collections.Generic; "
        "public class Program "
        "  static method Mk(i: int): string => i.ToString() + \"x\"; "
        "  static method Use(x: string): int => x.Length; "
        "  static method Step(i: int): int "
        "    var acc := 0; "
        "    var a := new Array<string>(2, \"d\"); "
        "    var v: string := Mk(i); "
        "    var sp := a.AsSpan(); "
        "    try "
        "      sp[5] := v; "
        "    catch "
        "      Exception => do acc := acc + 1; end "
        "    end try; "
        "    acc := acc + Use(a[0]); "
        "    return acc; "
        "  end Step; "
        "  public static method Main(): int "
        "    var tot := 0; "
        "    for var i in 0..<200 do tot := tot + Step(i); end; "
        "    Console.WriteLine(tot); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAotChecked(src);
    expectClean(r, 0, "400\n");
}

} // namespace
