// Regression test for issue #10801 — an `ArraySpan<string>`'s BULK COPY
// (`CopyFrom` / `CopyTo`) over-released the copied string element (the
// runtime's §28.9 "refcount over-release (string)" abort, exit 134), and a
// function element over-released its closure.
//
// THE DEFECT. §4.15 (v0.363): an `ArraySpan<T>` is a VIEW over an `Array<T>`'s
// slots, so a copy through it IS a store into the ARRAY's slots — and §28.11's
// element-slot policy (the runtime-managed-reference row: a `string` or a
// function type) is a PAIR: the store "stores the reference", so the
// COLLECTION takes a reference of its OWN on the element it stores, and the
// collection's free (and every overwriting store) gives that reference back.
//
// The DIRECT indexer-set (`a[i] := v`) applies BOTH halves, and so does the
// SPAN's indexer-set and the span's `Fill` — all three through ONE shared
// spelling (`storeRuntimeManagedElementSlot`, fix #10774). The span's two
// BULK-COPY arms applied NEITHER: `CopyFrom` / `CopyTo` wrote the copied
// element RAW through `bz_array_ptr_at`, so the destination slot named the
// SOURCE slot's reference without taking one of its own. The two slots then
// co-owned ONE reference, and the array's free-time walk released it twice.
//
// MEASURED on the base (r30-c1 @ d475f1cac), the issue's own 200-iteration
// repro under `bezelc --sanitize=address` with leak detection:
//
//   c1_copyfrom : exit 134 — "refcount over-release (string) — two releases
//                              for one reference; terminating per §28.9"
//   c3_copyto   : exit 134 — the same fatal
//   s_copyfrom  : exit 134 — the same fatal
//
// THE FIX. The bulk copies take the same shared helper the indexer-set and the
// `Fill` take (`storeRuntimeManagedElementSlot`): a TAKE per copied slot (each
// destination slot takes a reference of its OWN; the source slot keeps its
// own) and a GIVE-BACK of the DISPLACED slot's co-owned reference by the
// DISPOSING setter. The take is a RETAIN, never a transfer: the copied value
// is a slot READ, not a producer, so no single reference can be moved into the
// destination.
//
// ORACLE. `runAotChecked` — the checked AOT path with the AddressSanitizer
// pass over the GENERATED code and LeakSanitizer at exit. Every row asserts
// the program's own output AND its exit code AND that LeakSanitizer counted
// nothing, so a silent zero-fill cannot pass. The rows LOOP (200 iterations
// inside the program), so a per-iteration leak cannot hide under the
// sanitizer's noise.
//
// ROWS (all RED on the base, GREEN with the fix).
//   Row 1 — the ISSUE'S OWN REPRO, `CopyFrom` over an `Array<string>`: the
//           §28.9 over-release abort (exit 134) on the base.
//   Row 2 — the `CopyTo` twin: the same abort on the base.
//   Row 3 — the FUNCTION-VALUE twin (`CopyFrom` over an `Array<() -> int>`):
//           the closure's reference is released twice on the base.
//   Row 4 — the `CopyTo` FUNCTION-VALUE twin: the same on the base.
//   Row 5 — the PARTIAL-RANGE copy (`AsSpan(1, 2)`): the same on the base.
//
// per §28.11, §28.9, §4.15 (issue #10801)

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

// ── Row 1 (§28.11 / §28.9 / §4.15): the ISSUE'S OWN REPRO — `CopyFrom` into
// an `Array<string>`'s span. The source array's slots hold heap strings the
// source array owns; the copy must give the DESTINATION's slots a reference of
// their own.
//
// RED on the base: the §28.9 over-release abort (exit 134, "refcount
// over-release (string) — two releases for one reference").
BEZEL_TEST(arrayspan_bulk_copy_element_slot_reference_10801,
           span_copy_from_of_a_heap_string_takes_a_slot_reference_each_spec_28_11) {
    const std::string src =
        "module M; "
        "import System; "
        "import System.Collections.Generic; "
        "public class Program "
        "  static method Mk(i: int): string => i.ToString() + \"x\"; "
        "  static method Use(x: string): int => x.Length; "
        "  static method Step(i: int): int "
        "    var acc := 0; "
        "    var a := new Array<string>(3, \"d\"); "
        "    var sp := a.AsSpan(); "
        "    var b := new Array<string>(3, \"q\"); "
        "    b[0] := Mk(i); b[1] := Mk(i+1); "
        "    sp.CopyFrom(b.AsReadOnlySpan()); "
        "    acc := acc + Use(a[0]) + Use(a[1]) + Use(a[2]); "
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
    expectClean(r, 0, "1582\n");
}

// ── Row 2 (§28.11 / §28.9 / §4.15): the `CopyTo` twin — the same copy with
// the source and the destination swapped. The destination array's slots must
// take a reference of their own, and the values copied must be the SOURCE's.
//
// RED on the base: the same §28.9 over-release abort.
BEZEL_TEST(arrayspan_bulk_copy_element_slot_reference_10801,
           span_copy_to_of_a_heap_string_takes_a_slot_reference_each_spec_28_11) {
    const std::string src =
        "module M; "
        "import System; "
        "import System.Collections.Generic; "
        "public class Program "
        "  static method Mk(i: int): string => i.ToString() + \"x\"; "
        "  static method Use(x: string): int => x.Length; "
        "  static method Step(i: int): int "
        "    var acc := 0; "
        "    var a := new Array<string>(3, \"d\"); "
        "    var sp := a.AsSpan(); "
        "    var b := new Array<string>(3, \"q\"); "
        "    b[0] := Mk(i); "
        "    b.AsSpan().CopyTo(sp); "
        "    acc := acc + Use(a[0]) + Use(a[1]) + Use(a[2]); "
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
    expectClean(r, 0, "1090\n");
}

// ── Row 3 (§28.11 / §28.9 / §4.15): the FUNCTION-VALUE twin. A function
// type is a runtime-managed reference too (§28.9), so a copied closure must
// be taken by the destination slot and given back by the destination array's
// free.
//
// RED on the base: the closure's reference is released twice (the §28.9
// over-release abort).
BEZEL_TEST(arrayspan_bulk_copy_element_slot_reference_10801,
           span_copy_from_of_a_function_value_takes_a_slot_reference_each_spec_28_11) {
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
        "    var a := new Array<() -> int>(3, lambda() => 0); "
        "    var sp := a.AsSpan(); "
        "    var b := new Array<() -> int>(3, lambda() => 0); "
        "    b[0] := Mk(i); b[1] := Mk(i+1); "
        "    sp.CopyFrom(b.AsReadOnlySpan()); "
        "    acc := acc + Use(a[0]) + Use(a[1]) + Use(a[2]); "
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
    expectClean(r, 0, "41382\n");
}

// ── Row 4 (§28.11 / §28.9 / §4.15): the `CopyTo` FUNCTION-VALUE twin.
//
// RED on the base: the same over-release abort.
BEZEL_TEST(arrayspan_bulk_copy_element_slot_reference_10801,
           span_copy_to_of_a_function_value_takes_a_slot_reference_each_spec_28_11) {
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
        "    var a := new Array<() -> int>(3, lambda() => 0); "
        "    var b := new Array<() -> int>(3, lambda() => 0); "
        "    b[0] := Mk(i); "
        "    b.AsSpan().CopyTo(a.AsSpan()); "
        "    acc := acc + Use(a[0]) + Use(a[1]) + Use(a[2]); "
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
    expectClean(r, 0, "20590\n");
}

// ── Row 5 (§28.11 / §28.9 / §4.15): the PARTIAL-RANGE copy — the copy
// covers a SUB-RANGE of the destination (`AsSpan(1, 2)`), so the slots OUTSIDE
// the range keep their own references and the two INSIDE take one of their
// own. The values copied must be the source range's.
//
// RED on the base: the same §28.9 over-release abort.
BEZEL_TEST(arrayspan_bulk_copy_element_slot_reference_10801,
           span_copy_from_over_a_partial_range_takes_a_slot_reference_each_spec_28_11) {
    const std::string src =
        "module M; "
        "import System; "
        "import System.Collections.Generic; "
        "public class Program "
        "  static method Mk(i: int): string => i.ToString() + \"x\"; "
        "  static method Use(x: string): int => x.Length; "
        "  static method Step(i: int): int "
        "    var acc := 0; "
        "    var a := new Array<string>(4, \"d\"); "
        "    var b := new Array<string>(4, \"q\"); "
        "    b[1] := Mk(i); b[2] := Mk(i+1); "
        "    a.AsSpan(1, 2).CopyFrom(b.AsReadOnlySpan(1, 2)); "
        "    acc := acc + Use(a[0]) + Use(a[1]) + Use(a[2]) + Use(a[3]); "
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
    expectClean(r, 0, "1782\n");
}

} // namespace
