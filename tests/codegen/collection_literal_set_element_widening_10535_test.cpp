// Regression tests for issue #10535 — a COLLECTION LITERAL whose integer
// elements WIDEN at the target element type (`Set<long> := [1, 2]`,
// `Set<double> := [1, 2]`) stores the elements UNCONVERTED (a 4-byte `int`)
// in the 8-byte slot the target element type occupies, so the §8.3 hash
// trampoline reads 8 bytes out of a 4-byte slot.
//
// THE ISSUE'S OWN REPRO (v0.361, §5.1 / §15.4):
//
//     var s: Set<long> := [1, 2];
//     Console.WriteLine(s.Count);
//
// MEASURED on the base (`r30-c1`, 03294969e): `Set<long> := [1, 2]` and
// `Set<double> := [1, 2]` fail under `bezelc --sanitize=address` with
// "ERROR: AddressSanitizer: stack-buffer-overflow ... READ of size 8 ...
// in bz$valkey$hash" (the set's hash trampoline loads the element's LLVM
// type — i64 / double — out of the 4-byte slot the unconverted `int`
// element was spilled into); `Set<long> := [1L, 2L]` and `Set<int> := [1, 2]`
// are clean; `Array<long> := [1, 2, 3]` converts correctly.
//
// WITHOUT the sanitizer the defect is still observable: the element read back
// is the 4-byte value PLUS the 4 bytes of stack that follow it, so the sum of
// the set's elements is garbage (MEASURED on the base: 7161533820603203587
// where §5.1 requires 3) and `Contains(1)` is false.
//
// THE RULE. §15.4: a collection literal "has no standalone type. It is
// well-typed only in a context that provides the target type", and each
// element is converted to the target element type before it is stored. §5.1's
// implicit numeric conversion is that conversion: `int → long` widens, and
// `int → double` converts.
//
// THE FIX (`src/codegen/LlvmBackend_Setup.cpp`). The Array/Stack/Queue literal
// path already applied §5.1 per element; the Set/OwningSet literal path did
// not. Both now call ONE helper — `coerceCollectionLiteralElementToTarget` —
// so the two literal paths cannot drift.
//
// ORACLE. `runAotChecked` — the AOT + generated-code ASan/LSan oracle, never
// the deprecated in-process JIT harness. The checked oracle is what makes the
// failure DETERMINISTIC: without the sanitizer the base reads 8 bytes out of
// a 4-byte slot and merely gets a garbage value (a stack-dependent number),
// while under ASan the read is caught at the access and the program aborts —
// so every row below is red on the base for a MECHANICAL reason, not for a
// value that happens to differ.
//
// Each row asserts the program's own stdout AND its exit code, and the leak
// row runs the construction 200 times so LeakSanitizer has a signal
// (tests/README.md: a one-shot leak can hide under the sanitizer's noise).
//
// The admitting twins of this shape — `Set<long> := [1L, 2L]` (the elements
// are ALREADY `long`) and `Set<int> := [1, 2]` (the target element type is
// `int`, so there is nothing to widen) — are green on the base and on the
// fix, so they pin nothing as gtest rows; they live under the lane's
// `probes/corpus-candidates/` directory with the sentence that decides them.
//
// Cite: spec §5.1 (implicit numeric conversion), §15.4 (a collection
// literal's target type and its per-element conversion), §14.1
// (monomorphization resolves the element type at the instantiation), §3.6
// rule 2 (the element category is fixed at the instantiation), §8.3 (the
// value hash of a set element), §22.10 (a primary constructor's parameter
// default), v0.361. Related: #10095 (the Array path's nullable-carrier half
// of the same helper), #559 (the Set literal materializer), #6541 (the
// dictionary KEY path's §5.1 widening).

#include <string>

#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "support/aot_support.hpp"          // runAotChecked
#include "support/codegen_support.hpp"      // JitResult
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::checkedToolchainSkipped;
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

}  // namespace

// THE ISSUE'S OWN REPRO — `Set<long> := [1, 2]`, the elements widened at the
// target element type.
//
// FAIL-WITHOUT (base `r30-c1`, 03294969e): the 4-byte `int` element is
// spilled into the 8-byte key slot the `long` element type occupies, so
//   * under ASan: "ERROR: AddressSanitizer: stack-buffer-overflow ... READ of
//     size 8 ... in bz$valkey$hash" — the program ABORTS, so the row's
//     "it ran and printed exactly this" assertion fails on the sanitizer leg;
//   * without the sanitizer: the elements read back as the 4-byte value plus
//     the 4 bytes of stack that follow it — MEASURED: the sum was
//     7161533820603203587 (where §5.1 requires 3) and `Contains(1)` /
//     `Contains(2)` were both false (where §4.10 requires true).
//
// PASS-WITH: the elements are converted to `long` before they are stored; the
// sum is 3, both membership tests are true, the count is 2.
BEZEL_TEST(collection_literal_set_element_widening_10535,
           issue_repro_set_long_literal_element_widened_spec_5_1) {
    const JitResult r = runAotChecked(R"BZ(
module Repro;
public class Program
  public static method Main(): int
    var s: Set<long> := [1, 2];
    var sum: long := 0;
    for var x in s do
      sum := sum + x;
    end for;
    Console.WriteLine(sum);
    Console.WriteLine(s.Contains(1));
    Console.WriteLine(s.Contains(2));
    Console.WriteLine(s.Count);
    return 0;
  end Main;
end Program;
)BZ");
    ranAndPrinted(r, "3\nTrue\nTrue\n2\n");
}

// THE ISSUE'S SECOND ELEMENT TYPE — `Set<double> := [1, 2]`. §5.1's
// int→double conversion is a CONVERSION (not a width change), so the base
// stored the integer's BITS and the set's hash / equality trampolines read
// them as a double.
//
// FAIL-WITHOUT (base): the elements read back as the integer's bits
// reinterpreted as a double (MEASURED on the `Dictionary` twin: 5e-324), so
// the sum is not 3 and `Contains(1.0)` is false; under ASan the base's
// 8-byte read of the 4-byte slot is a stack-buffer-overflow and the program
// aborts.
//
// PASS-WITH: the sum is 3 and the membership test is true.
BEZEL_TEST(collection_literal_set_element_widening_10535,
           issue_repro_set_double_literal_element_widened_spec_5_1) {
    const JitResult r = runAotChecked(R"BZ(
module Repro;
public class Program
  public static method Main(): int
    var s: Set<double> := [1, 2];
    var sum: double := 0.0;
    for var x in s do
      sum := sum + x;
    end for;
    Console.WriteLine(sum);
    Console.WriteLine(s.Contains(1.0));
    return 0;
  end Main;
end Program;
)BZ");
    ranAndPrinted(r, "3\nTrue\n");
}

// THE ISSUE'S SECOND POSITION — the same literal as a CLASS PRIMARY-
// CONSTRUCTOR PARAMETER'S DEFAULT (`class Box(c: Set<long> := [1, 2, 3])`).
// §22.10 puts the default in the class header and §22.5 requires it to be
// type-compatible with the parameter's declared type; the default's literal
// is materialized by the SAME Set literal materializer, so the same
// conversion applies there.
//
// FAIL-WITHOUT (base): the same stack-buffer-overflow in `bz$valkey$hash`
// (MEASURED under ASan on the base), and the elements read back as garbage.
//
// PASS-WITH: the set's elements are `long`, and their sum is 6.
BEZEL_TEST(collection_literal_set_element_widening_10535,
           class_primary_ctor_default_set_long_element_widened_spec_22_10) {
    const JitResult r = runAotChecked(R"BZ(
module Repro;
public class Box
  public _c: Set<long>;
  public constructor(c: Set<long> := [1, 2, 3])
    _c := c;
  end constructor;
  public method Sum(): long
    var sum: long := 0;
    for var x in _c do
      sum := sum + x;
    end for;
    return sum;
  end Sum;
end Box;
public class Program
  public static method Main(): int
    var b := new Box();
    Console.WriteLine(b.Sum());
    return 0;
  end Main;
end Program;
)BZ");
    ranAndPrinted(r, "6\n");
}

// THE LEAK LEG — the issue's repro run 200 times, so LeakSanitizer has a
// signal (a one-shot leak can hide under the sanitizer's noise). The set is
// a heap object, so every iteration's set must be released at scope end.
//
// FAIL-WITHOUT (base): the sanitizer leg's stack-buffer-overflow aborts the
// program on the FIRST iteration, so the row fails before the leak census
// can even run.
//
// PASS-WITH: 200 iterations, the sum is 3 every time, and LeakSanitizer
// counts nothing.
BEZEL_TEST(collection_literal_set_element_widening_10535,
           set_long_literal_element_widening_no_leak_spec_15_4) {
    const JitResult r = runAotChecked(R"BZ(
module Repro;
public class Program
  public static method Main(): int
    var last: long := 0;
    for var i in 0..<200 do
      var s: Set<long> := [1, 2];
      var sum: long := 0;
      for var x in s do
        sum := sum + x;
      end for;
      last := sum;
    end for;
    Console.WriteLine(last);
    return 0;
  end Main;
end Program;
)BZ");
    ranAndPrinted(r, "3\n");
    assertNoLeak(r);
}
