// Regression tests for issue #10570 — an ARRAY-BACKED collection family's
// ELEMENT slot applies §5.1's implicit numeric conversion only to the
// INTEGER widening, so an `int` source against a `double` / `float` element
// keeps its 4-byte width and the read back decodes those bytes as the
// declared element type.
//
// THE ISSUE'S OWN REPRO (v0.361, §5.1):
//
//     var a := new Array<double>();
//     a.Add(1);
//     Console.WriteLine(a[0]);        // -3.381803357954176e-233  (must be 1)
//
// MEASURED on the base (`r30-c1`, 170155535): the `int` 1 was stored as the
// `int` BITS and the read back decoded the 8 bytes as a `double` —
// -3.381803357954176e-233. The same garbage came back from
// `Array<float>.Add(1)` (1e-45), `Queue<double>.Enqueue(1)`
// (-8.718298190841723e+185) and `Stack<double>.Push(1)`
// (2.36641195306232e-39), and `float` → `double` was equally unconverted.
//
// THE RULE. §5.1's implicit numeric conversion applies "at every position
// where this section's implicit conversions apply — there is no position
// carve-out". The collection LITERAL path applies it (fix #10535,
// `coerceCollectionLiteralElementToTarget`) and the dictionary's VALUE slot
// applies it (fix #10556, `coerceDictValueToValueType`), so a literal-built
// array and an `.Add`-built one disagreed: `Array<double> := [1]` read 1
// while `new Array<double>()` + `.Add(1)` read garbage.
//
// THE FIX (src/codegen/). ONE helper — `coerceArrayElementToElementType`,
// the array-backed element slot's twin of the dictionary's VALUE-slot helper
// — applied at every element-slot store of the family:
//
//   * the `.Add` / `.Push` / `.Enqueue` member
//     (`tryLowerCollectionInstanceCall`, LlvmBackend_Calls.cpp);
//   * the `.Insert` member (the same function);
//   * the `.Set(index, value)` member (the same function);
//   * the INDEXER SET (`lowerCollectionIndexerSet`, LlvmBackend_Assign.cpp —
//     the `Array<T>` / `IList<T>` arm and the `ArraySpan<T>` arm);
//   * the `Array<T>(size, fill)` CONSTRUCTOR
//     (LlvmBackend_Exprs2.cpp);
//   * the `ArraySpan<T>.Fill(value)` member (LlvmBackend_Calls3.cpp).
//
// Its numeric half is `coerceNumericToTargetType` — the SAME helper the
// collection-literal element path (fix #10535) and the dictionary's VALUE
// slot (fix #10556) apply — so the three slots cannot drift.
//
// §5.1's CONSTANT NARROWING stays decided in sema and is NOT re-implemented
// here: a constant that does not fit the element type's range is a compile
// error at the conversion site, and a constant that DOES fit is re-typed to
// the element type (`narrowIntConstantToTarget`), so `lowerExpr` lowers it
// at the narrowed width. No Trunc is emitted, so a non-constant narrowing
// (rejected in sema) cannot be silently truncated.
//
// ORACLE. `runAot` — the AOT oracle (never the deprecated in-process JIT
// harness). The defect is a wrong NUMBER, not a memory error, so the plain
// AOT path decides it DETERMINISTICALLY: the base stores the `int` BITS and
// the read back decodes them as the declared element type, every run.
//
// Each row asserts the program's own stdout AND its exit code, and the leak
// row runs the construction 200 times so LeakSanitizer has a signal
// (tests/README.md: a one-shot leak can hide under the sanitizer's noise).
//
// Cite: spec §5.1 (implicit numeric conversion), §15.4 (a collection
// literal's target type and its per-element conversion), §4.4 (`Array<T>`'s
// members), §4.11 (`Stack<T>` / `Queue<T>`), §4.15 (`ArraySpan<T>`'s
// `Fill`), v0.361. Related: #5201 (the INTEGER widening at the array
// element slot), #10535 (the collection literal's element widening), #10556
// (the dictionary VALUE slot's widening).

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

// ── The issue's own repro, verbatim in shape ───────────────────────────────
// `Array<double>` + `.Add(1)` — §5.1's `int` → `double` widening at the
// array-backed element slot.
//
// FAIL-WITHOUT (base `r30-c1`, 170155535): -3.381803357954176e-233 (the
// `int` 1's BITS decoded as a `double`).
//
// PASS-WITH: 1.
BEZEL_TEST(array_element_slot_widening_10570,
           issue_repro_array_double_add_widened_spec_5_1) {
    const JitResult r = runAot(R"BZ(
module Repro;
public class Program
  public static method Main(): int
    var a := new Array<double>();
    a.Add(1);
    Console.WriteLine(a[0]);
    return 0;
  end Main;
end Program;
)BZ");
    ranAndPrinted(r, "1\n");
}

// ── The other members of the same family ──────────────────────────────────
// The element slot is ONE rule with SEVERAL spellings, so a fix that only
// reached `.Add` would leave the `.Push` / `.Enqueue` / `.Insert` /
// indexer-set / constructor spellings reading the same wrong number.
//
// `Stack<double>.Push(1)` (§4.11) and `Queue<double>.Enqueue(1)` (§4.11) —
// the same store as `.Add`, under the other two member names.
//
// FAIL-WITHOUT (base): 2.36641195306232e-39 and -8.718298190841723e+185.
//
// PASS-WITH: 1 and 1.
BEZEL_TEST(array_element_slot_widening_10570,
           stack_queue_double_push_enqueue_widened_spec_5_1) {
    const JitResult r = runAot(R"BZ(
module Repro;
public class Program
  public static method Main(): int
    var s := new Stack<double>();
    s.Push(1);
    Console.WriteLine(s.Peek());
    var q := new Queue<double>();
    q.Enqueue(1);
    Console.WriteLine(q.Peek());
    return 0;
  end Main;
end Program;
)BZ");
    ranAndPrinted(r, "1\n1\n");
}

// `Array<float>` (§5.1's `int` → `float` widening).
//
// FAIL-WITHOUT (base): 1e-45.
//
// PASS-WITH: 1.
BEZEL_TEST(array_element_slot_widening_10570,
           array_float_add_widened_spec_5_1) {
    const JitResult r = runAot(R"BZ(
module Repro;
public class Program
  public static method Main(): int
    var a := new Array<float>();
    a.Add(1);
    Console.WriteLine(a[0]);
    return 0;
  end Main;
end Program;
)BZ");
    ranAndPrinted(r, "1\n");
}

// The INDEXER SET (`a[0] := 1`) — the store that OVERWRITES a slot.
//
// FAIL-WITHOUT (base): -3.381803357954176e-233.
//
// PASS-WITH: 1.
BEZEL_TEST(array_element_slot_widening_10570,
           array_double_indexer_set_widened_spec_5_1) {
    const JitResult r = runAot(R"BZ(
module Repro;
public class Program
  public static method Main(): int
    var a := new Array<double>();
    a.Add(0.0);
    a[0] := 1;
    Console.WriteLine(a[0]);
    return 0;
  end Main;
end Program;
)BZ");
    ranAndPrinted(r, "1\n");
}

// The `.Insert(index, item)` member (§4.4).
//
// FAIL-WITHOUT (base): -3.381803357954176e-233.
//
// PASS-WITH: 1.
BEZEL_TEST(array_element_slot_widening_10570,
           array_double_insert_widened_spec_5_1) {
    const JitResult r = runAot(R"BZ(
module Repro;
public class Program
  public static method Main(): int
    var a := new Array<double>();
    a.Insert(0, 1);
    Console.WriteLine(a[0]);
    return 0;
  end Main;
end Program;
)BZ");
    ranAndPrinted(r, "1\n");
}

// The `Array<T>(size, fill)` CONSTRUCTOR (§4.4) — the fill value reaches
// EVERY slot in the element type's representation.
//
// FAIL-WITHOUT (base): the `int` BITS are stored in the `double` slots.
//
// PASS-WITH: 1 and 1.
BEZEL_TEST(array_element_slot_widening_10570,
           array_double_ctor_fill_widened_spec_5_1) {
    const JitResult r = runAot(R"BZ(
module Repro;
public class Program
  public static method Main(): int
    var a := new Array<double>(2, 1);
    Console.WriteLine(a[0]);
    Console.WriteLine(a[1]);
    return 0;
  end Main;
end Program;
)BZ");
    ranAndPrinted(r, "1\n1\n");
}

// `ArraySpan<T>.Fill(value)` (§4.15) — the span's own element slot.
//
// FAIL-WITHOUT (base): the `int` BITS are stored in the `double` slots.
//
// PASS-WITH: 1 and 1.
BEZEL_TEST(array_element_slot_widening_10570,
           array_span_double_fill_widened_spec_5_1) {
    const JitResult r = runAot(R"BZ(
module Repro;
public class Program
  public static method Main(): int
    var a := new Array<double>(2, 0.0);
    a.AsSpan().Fill(1);
    Console.WriteLine(a[0]);
    Console.WriteLine(a[1]);
    return 0;
  end Main;
end Program;
)BZ");
    ranAndPrinted(r, "1\n1\n");
}

// ── The other §5.1 widening directions, and the SIGN ──────────────────────
// `float` → `double` (§5.1's one binary-float widening), through a
// NON-constant source so the fix cannot be a literal-only special case.
//
// FAIL-WITHOUT (base): the `float`'s BITS are decoded as a `double`.
//
// PASS-WITH: 1.5.
BEZEL_TEST(array_element_slot_widening_10570,
           array_double_add_widened_from_float_spec_5_1) {
    const JitResult r = runAot(R"BZ(
module Repro;
public class Program
  public static method Main(): int
    var f: float := 1.5f;
    var a := new Array<double>();
    a.Add(f);
    Console.WriteLine(a[0]);
    return 0;
  end Main;
end Program;
)BZ");
    ranAndPrinted(r, "1.5\n");
}

// The SIGN of the source decides the widening direction (§5.1 / issue #410):
// a SIGNED source SIGN-converts (`int` → `double` is `SIToFP`), so a
// NEGATIVE `int` must come back as a NEGATIVE `double` — not the unsigned
// interpretation (which would read -1 as 18446744073709551615.0).
//
// MEASURED on the base (r30-c1, 170155535): the `int` -1's BITS are stored in
// the `double` slot and the read back decodes them as a `double`.
//
// PASS-WITH: -1.
BEZEL_TEST(array_element_slot_widening_10570,
           array_double_add_negative_sign_survives_spec_5_1) {
    const JitResult r = runAot(R"BZ(
module Repro;
public class Program
  public static method Main(): int
    var i := -1;
    var a := new Array<double>();
    a.Add(i);
    Console.WriteLine(a[0]);
    return 0;
  end Main;
end Program;
)BZ");
    ranAndPrinted(r, "-1\n");
}

// A NULLABLE-VALUE element (`Array<long?>`) occupies the tagged
// `{i8 hasValue; T}` carrier (§17.5), so §5.1's widening applies to the
// CARRIER'S PAYLOAD — the same rule the indexer setter applies (fix #5005's
// `S → T → T?` widening). Without it the `int` source sat in the low 4
// bytes of the `i64` payload and the read back decoded the payload's high
// bytes as the value.
//
// MEASURED on the base (r30-c1, 170155535): 140698833649665 (must be 1).
//
// PASS-WITH: 1.
BEZEL_TEST(array_element_slot_widening_10570,
           array_nullable_long_add_widened_to_the_payload_spec_5_1) {
    const JitResult r = runAot(R"BZ(
module Repro;
public class Program
  public static method Main(): int
    var a := new Array<long?>();
    a.Add(1);
    Console.WriteLine(a[0] ?? 0);
    return 0;
  end Main;
end Program;
)BZ");
    ranAndPrinted(r, "1\n");
}

// The COLLECTION LITERAL is the other spelling of the same element store
// (§15.4), so it must widen to the carrier's PAYLOAD too — the ONE rule
// (`coerceNumericToNullablePayload`) both stores apply.
//
// MEASURED on the base (r30-c1, 170155535): 140393890971649 (must be 1).
//
// PASS-WITH: 1.
BEZEL_TEST(array_element_slot_widening_10570,
           array_nullable_long_literal_widened_to_the_payload_spec_5_1) {
    const JitResult r = runAot(R"BZ(
module Repro;
public class Program
  public static method Main(): int
    var a: Array<long?> := [1];
    Console.WriteLine(a[0] ?? 0);
    return 0;
  end Main;
end Program;
)BZ");
    ranAndPrinted(r, "1\n");
}

// ── The leak leg ───────────────────────────────────────────────────────────
// The issue's repro run 200 times, so LeakSanitizer has a signal (a one-shot
// leak can hide under the sanitizer's noise). The array is a heap object, so
// every iteration's array must be released at scope end.
//
// FAIL-WITHOUT (base): the value is the `int` BITS, so the row fails on the
// printed value before the leak census can say anything.
//
// PASS-WITH: 200 iterations, the value is 1 every time, and LeakSanitizer
// counts nothing.
BEZEL_TEST(array_element_slot_widening_10570,
           array_double_add_widening_no_leak_spec_5_1) {
    const JitResult r = runAotChecked(R"BZ(
module Repro;
public class Program
  public static method Main(): int
    var last: double := 0.0;
    for var i in 0..<200 do
      var a := new Array<double>();
      a.Add(1);
      last := a[0];
    end for;
    Console.WriteLine(last);
    return 0;
  end Main;
end Program;
)BZ");
    ranAndPrinted(r, "1\n");
    assertNoLeak(r);
}
