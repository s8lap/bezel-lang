// Codegen / silent misread — fix #3677 (§29.2 / §28.9 / stdlib §4.4 / §4.11,
// v0.363): the enumerable-machinery cache key `enumMachineryElementName`
// (`src/codegen/LlvmBackend_Assign.cpp`) was ALLOCATION-SIZE-only for every
// non-integer, non-pointer element type ("f<allocSize>"), and every one of
// the families that use it returns the element type BY VALUE from `Current`:
//
//     llvm::FunctionType::get(elemTy, {ptrTy()}, false)      // Current
//     b.CreateRet(b.CreateLoad(elemTy, ep));                 // Current's body
//
// The x86-64 SysV ABI classifies a by-value aggregate return by its LAYOUT,
// not by its size: an all-integer aggregate comes back in the INTEGER
// registers, an aggregate with a `double` in the SSE registers. Two element
// types of the SAME alloc size but a DIFFERENT layout therefore shared one
// `bz$arrenum$f8$Current` (etc.) whose `FunctionType` is the FIRST creator's
// — and the second type's elements were read through the first type's
// return-register class. That is a WRONG VALUE, not a crash (both register
// classes are architecturally valid, so nothing traps).
//
// #3663 MEASURED this exact hazard for the LinkedList family and fixed it
// there with a per-family key (`linkedListEnumElementName`, keyed on the
// struct's own LLVM type name). Its own commit body left the OTHER sites of
// the SHARED helper "UNMEASURED, not confirmed" and filed #3677 for them.
//
// THIS FILE MEASURES #3677's THREE REMAINING SITES and pins the fix.
//
// MEASURED on the base (r30-c1, `ab876f1b5`):
//
//   (A) array family, `IntPair` (2 ints, 8 B, INTEGER class) first and
//       `OneDouble` (1 double, 8 B, SSE class) second:
//           base `t=21 sum=0`        fixed `t=21 sum=300`
//   (B) the same pair, REVERSED (the SSE-class type mints first):
//           base `t=4958496 sum=300` fixed `t=21 sum=300`
//           (the IntPair's `X` read as the OneDouble's bits — garbage)
//   (C) a STDLIB value record: `Guid` ({i64,i64}, 16 B, INTEGER class) at an
//       `IEnumerable<Guid>` target, beside a 16-byte SSE-class record:
//           base `guid=40cc2500-0000-0000-1000-000000000000`
//           fixed `guid=00000000-0000-0000-0000-000000000000` (`Guid.Empty`)
//   (D) stack family (#3661's site), same pairing:
//           base `t=21 sum=0`        fixed `t=21 sum=300`
//   (E) view-factory family (#3662's site), the doubly-nested view over the
//       same pairing:
//           base `t=11 sum=0`        fixed `t=11 sum=300`
//
// THE FIX. `enumMachineryElementName` now carries the element type's
// IDENTITY instead of its size: a NAMED struct keys on its own LLVM type
// name (`recordStruct` / `classStruct` mint one per declaration and per
// generic instantiation; LLVM's own struct-name uniquing is the safety net
// across two same-named declarations in different modules), an ANONYMOUS
// (literal) struct keys on a structural signature (LLVM uniques literal
// structs structurally, so the signature IS its identity, and it separates
// two literal structs of the same size but a different layout — e.g. the
// §7.2 nullable carrier `{i8, {i64,i64}}` vs `{i8, {double,double}}`), and
// a bare floating-point element gets its own `fp<bits>` arm (a bare `double`
// is not an `llvm::StructType` and used to share `f8` with every 8-byte
// struct). The integer / pointer arms are unchanged, and the dict-entry
// site (`wrapDictionaryEntryArrayAsIEnumerable`) still derives its key from
// the SAME helper on the SAME element struct type, so it keeps sharing the
// plain array family's `MoveNext`/`Current` (#3570's requirement).
//
// THE LINKED-LIST FAMILY is untouched: `linkedListEnumElementName` already
// keys a named struct on its own type name (since #3663), and only its
// literal-struct arm differs from the widened helper.
//
// ORACLE. `runAot` for the value rows (the pre-fix symptom is silent — no
// fault, exit 0, a wrong answer — on both oracles, so the printed value is
// the load-bearing indicator and a crash-pinning row would be vacuous), and
// `runAotChecked` (the sanitizer leg) for the 200-iteration row: the
// same-shape repro run 200 times so LeakSanitizer has a signal
// (tests/README.md: a one-shot leak can hide under the sanitizer's noise).
//
// Spec: §29.2 (the for-in desugaring and the enumerable-machinery
// families), §28.9 (runtime-managed types), §7.2 (the nullable value
// carrier's tagged layout), §15.1.2 (the inline-array element type),
// stdlib §4.4 (`Array<T>`), §4.11 (`Stack<T>`), §2.6 (`Guid` — the stdlib
// value record used by row (C)). Revision v0.363.
// Related: #3570 (the array family's allocSize key), #3661 (the stack
// family), #3662 (the view-factory family), #3663 (the LinkedList family —
// the same hazard, already fixed there).

#include <string>

#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "support/aot_support.hpp"          // runAot / runAotChecked
#include "support/codegen_support.hpp"      // JitResult
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::checkedToolchainSkipped;
using bezel::test::runAot;
using bezel::test::runAotChecked;
using bezel::test::aot_detail::hasSanitizerReport;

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
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    BEZEL_EXPECT_TRUE(sawSummary == false);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

// The program ran to completion: it compiled, the sanitizer leg really ran
// (a toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code, it printed EXACTLY the expected
// output, and neither AddressSanitizer nor LeakSanitizer fired.
void ranAndPrinted(const JitResult& r, const std::string& expected) {
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, expected);
    BEZEL_EXPECT_FALSE(hasSanitizerReport(diagnosticText(r)));
}

// (A) ARRAY family — the INTEGER-class element type mints the machinery
// first, the SSE-class one inherits it.
const char* const kArrayIntPairFirst = R"BZ(
module M;
public record IntPair(X: int, Y: int);
public record OneDouble(V: double);
public class Main
  public static method Main(): int
    var t := 0;
    var a: Array<IntPair> := [new IntPair(X := 10, Y := 20), new IntPair(X := 11, Y := 21)];
    var va: IEnumerable<IntPair> := a;
    for var x in va do t := t + x.X; end for;
    var b: Array<OneDouble> := [new OneDouble(V := 100.0), new OneDouble(V := 200.0)];
    var vb: IEnumerable<OneDouble> := b;
    var sum := 0.0;
    for var y in vb do sum := sum + y.V; end for;
    Console.WriteLine($"t={t} sum={sum}");
    return 0;
  end Main;
end Main;
)BZ";

// (B) ARRAY family — REVERSED: the SSE-class element type mints first, and
// the INTEGER-class one then reads its `X` through the wrong register class.
const char* const kArrayOneDoubleFirst = R"BZ(
module M;
public record IntPair(X: int, Y: int);
public record OneDouble(V: double);
public class Main
  public static method Main(): int
    var b: Array<OneDouble> := [new OneDouble(V := 100.0), new OneDouble(V := 200.0)];
    var vb: IEnumerable<OneDouble> := b;
    var sum := 0.0;
    for var y in vb do sum := sum + y.V; end for;
    var a: Array<IntPair> := [new IntPair(X := 10, Y := 20), new IntPair(X := 11, Y := 21)];
    var va: IEnumerable<IntPair> := a;
    var t := 0;
    for var x in va do t := t + x.X; end for;
    Console.WriteLine($"t={t} sum={sum}");
    return 0;
  end Main;
end Main;
)BZ";

// (C) A STDLIB value record as the element type: `Guid` ({i64,i64}, 16 B,
// INTEGER class) at an `IEnumerable<Guid>` target, beside a 16-byte SSE-class
// record. `Guid.Empty` is the all-zero UUID, so its canonical rendering is
// the fixed string the row asserts; pre-fix the Guid's bytes were the other
// record's doubles.
const char* const kArrayStdlibValueRecord = R"BZ(
module M;
public record TwoDoubles(a: double, b: double);
public class Main
  public static method Main(): int
    using var b := new Array<TwoDoubles>();
    b.Add(new TwoDoubles(a := 1.0, b := 2.0));
    var vb: IEnumerable<TwoDoubles> := b;
    var n := 0;
    for var y in vb do n := n + 1; end for;
    using var g := new Array<Guid>();
    g.Add(Guid.Empty);
    var vg: IEnumerable<Guid> := g;
    var s := "";
    for var x in vg do s := x.ToString(); end for;
    Console.WriteLine($"n={n} guid={s}");
    return 0;
  end Main;
end Main;
)BZ";

// (D) STACK family (#3661's site of the shared helper) — the same pairing.
const char* const kStackIntPairFirst = R"BZ(
module M;
public record IntPair(X: int, Y: int);
public record OneDouble(V: double);
public class Main
  public static method Main(): int
    using var s1 := new Stack<IntPair>();
    s1.Push(new IntPair(X := 10, Y := 20));
    s1.Push(new IntPair(X := 11, Y := 21));
    var e1: IEnumerable<IntPair> := s1;
    var t := 0;
    for var x in e1 do t := t + x.X; end for;
    using var s2 := new Stack<OneDouble>();
    s2.Push(new OneDouble(V := 100.0));
    s2.Push(new OneDouble(V := 200.0));
    var e2: IEnumerable<OneDouble> := s2;
    var sum := 0.0;
    for var y in e2 do sum := sum + y.V; end for;
    Console.WriteLine($"t={t} sum={sum}");
    return 0;
  end Main;
end Main;
)BZ";

// (E) VIEW-FACTORY family (#3662's site) — the doubly-nested view
// (`Array<Array<T>>` at an `IEnumerable<IEnumerable<T>>` target) over the
// same pairing.
const char* const kNestedViewIntPairFirst = R"BZ(
module M;
public record IntPair(X: int, Y: int);
public record OneDouble(V: double);
public class Main
  public static method Main(): int
    var t := 0;
    var innerA: Array<IntPair> := [new IntPair(X := 1, Y := 2), new IntPair(X := 10, Y := 20)];
    var outerA: Array<Array<IntPair>> := [innerA];
    var viewA: IEnumerable<IEnumerable<IntPair>> := outerA;
    for var row in viewA do
      for var p in row do t := t + p.X; end for;
    end for;
    var innerB: Array<OneDouble> := [new OneDouble(V := 100.0), new OneDouble(V := 200.0)];
    var outerB: Array<Array<OneDouble>> := [innerB];
    var viewB: IEnumerable<IEnumerable<OneDouble>> := outerB;
    var sum := 0.0;
    for var row in viewB do
      for var p in row do sum := sum + p.V; end for;
    end for;
    Console.WriteLine($"t={t} sum={sum}");
    return 0;
  end Main;
end Main;
)BZ";

// (F) The 200-iteration shape of row (A), under the sanitizer leg: the same
// colliding pair, driven 200 times, so LeakSanitizer has a signal.
const char* const kArrayIntPairFirst200 = R"BZ(
module M;
public record IntPair(X: int, Y: int);
public record OneDouble(V: double);
public class Main
  public static method Main(): int
    var total := 0.0;
    for var i in 0..<200 do
      using var a := new Array<IntPair>();
      a.Add(new IntPair(X := 10, Y := 20));
      a.Add(new IntPair(X := 11, Y := 21));
      var va: IEnumerable<IntPair> := a;
      var t := 0;
      for var x in va do t := t + x.X; end for;
      using var b := new Array<OneDouble>();
      b.Add(new OneDouble(V := 100.0));
      b.Add(new OneDouble(V := 200.0));
      var vb: IEnumerable<OneDouble> := b;
      var sum := 0.0;
      for var y in vb do sum := sum + y.V; end for;
      total := total + sum;
    end for;
    Console.WriteLine($"total={total}");
    return 0;
  end Main;
end Main;
)BZ";

}  // namespace

// ---------------------------------------------------------------------------
// (A) ARRAY family — INTEGER-class element type first.
//   per §29.2, §28.9, stdlib §4.4
// ---------------------------------------------------------------------------
BEZEL_TEST(enumerable_machinery_element_type_identity_3677,
           array_family_same_size_different_layout_29_2) {
    const JitResult r = runAot(kArrayIntPairFirst);
    // "sum=300", not "sum=3e+02": fix #5079 (stdlib §2.18, v0.307) made
    // double no-format ToString() prefer fixed-point notation when it
    // round-trips and is not longer.
    ranAndPrinted(r, "t=21 sum=300\n");
    assertNoLeak(r);
}

// ---------------------------------------------------------------------------
// (B) ARRAY family — SSE-class element type first (order independence).
//   per §29.2, §28.9, stdlib §4.4
// ---------------------------------------------------------------------------
BEZEL_TEST(enumerable_machinery_element_type_identity_3677,
           array_family_same_size_different_layout_reversed_29_2) {
    const JitResult r = runAot(kArrayOneDoubleFirst);
    ranAndPrinted(r, "t=21 sum=300\n");
    assertNoLeak(r);
}

// ---------------------------------------------------------------------------
// (C) ARRAY family — a STDLIB value record (`Guid`) as the element type.
//   per §29.2, §28.9, stdlib §4.4, stdlib §2.6
// ---------------------------------------------------------------------------
BEZEL_TEST(enumerable_machinery_element_type_identity_3677,
           array_family_stdlib_value_record_element_29_2) {
    const JitResult r = runAot(kArrayStdlibValueRecord);
    ranAndPrinted(r, "n=1 guid=00000000-0000-0000-0000-000000000000\n");
    assertNoLeak(r);
}

// ---------------------------------------------------------------------------
// (D) STACK family (#3661's site of the shared helper).
//   per §29.2, §28.9, stdlib §4.11
// ---------------------------------------------------------------------------
BEZEL_TEST(enumerable_machinery_element_type_identity_3677,
           stack_family_same_size_different_layout_29_2) {
    const JitResult r = runAot(kStackIntPairFirst);
    ranAndPrinted(r, "t=21 sum=300\n");
    assertNoLeak(r);
}

// ---------------------------------------------------------------------------
// (E) VIEW-FACTORY family (#3662's site of the shared helper).
//   per §29.2, §28.9
// ---------------------------------------------------------------------------
BEZEL_TEST(enumerable_machinery_element_type_identity_3677,
           nested_view_family_same_size_different_layout_29_2) {
    const JitResult r = runAot(kNestedViewIntPairFirst);
    ranAndPrinted(r, "t=11 sum=300\n");
    assertNoLeak(r);
}

// ---------------------------------------------------------------------------
// (F) The same shape, 200 iterations, under the sanitizer leg.
//   per §29.2, §28.9, stdlib §4.4
// ---------------------------------------------------------------------------
BEZEL_TEST(enumerable_machinery_element_type_identity_3677,
           array_family_same_size_different_layout_200_iterations_asan_29_2) {
    const JitResult r = runAotChecked(kArrayIntPairFirst200);
    ranAndPrinted(r, "total=60000\n");
    assertNoLeak(r);
}
