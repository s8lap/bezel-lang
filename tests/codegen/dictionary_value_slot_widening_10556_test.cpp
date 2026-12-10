// Regression tests for issue #10556 — a Dictionary<K, V>'s VALUE slot applies
// NO §5.1 implicit numeric conversion to the DECLARED value type V: the
// value is stored with its SOURCE width and encoding, and the read back
// decodes it as V, so a value that WIDENS at V is read back as the wrong
// NUMBER.
//
// THE ISSUE'S OWN REPRO (v0.361, §5.1):
//
//     var d: Dictionary<string, double> := ["a": 1];
//     Console.WriteLine(d["a"]);        // 5e-324  (must be 1)
//     var e: Dictionary<string, long> := ["a": -1];
//     Console.WriteLine(e["a"]);        // 4294967295  (must be -1)
//
// MEASURED on the base (`r30-c1`, 03294969e): the `double` value 1 was stored
// as the `int` BITS (the `int` 1 decoded as a `double` is 5e-324) and the
// `long` value -1 was ZERO-EXTENDED into the 8-byte slot (the sign lost).
// The third row of the issue's table — a value ALREADY at the declared value
// type (`["a": 1.5]` at a `double` value) — is correct on the base, so the
// defect is exactly the MISSING conversion, not the slot's encoding.
//
// THE RULE. §5.1's implicit numeric conversion is admitted "at every position
// where this section's implicit conversions apply — there is no position
// carve-out: initializers, assignments, call arguments (Set(3)), returns,
// record positional arguments, collection-literal elements (§15.4), and
// default arguments". The dictionary's KEY slot already applies it (fix
// #6541, `coerceDictKeyToKeyType`); the VALUE slot applied none.
//
// THE FIX (src/codegen/). ONE helper — `coerceDictValueToValueType`, the
// VALUE slot's twin of `coerceDictKeyToKeyType` — applied at all THREE sites
// that encode a value into the slot:
//
//   * the dictionary LITERAL (`materializeHeapDictLiteralImpl`'s `encodeVal`,
//     LlvmBackend_Setup.cpp);
//   * the `.Add` / `.TryAdd` / `.GetOrAdd` member
//     (`tryLowerCollectionInstanceCall`'s `encodeValue`,
//     LlvmBackend_Calls.cpp);
//   * the INDEXER SET (`lowerCollectionIndexerSet`'s `encodeValue`,
//     LlvmBackend_Assign.cpp).
//
// The literal is one of three spellings of the same defect, so the other two
// move with it: a literal-built dictionary and an `.Add`-built one must not
// disagree.
//
// ORACLE. `runAot` — the AOT oracle (never the deprecated in-process JIT
// harness). The defect is a wrong NUMBER, not a memory error (the value slot
// is an `inttoptr`'d `void*`), so the plain AOT path decides it
// DETERMINISTICALLY: the base stores the `int` BITS and the read back decodes
// them as the declared `double` / `long` — 5e-324 and 4294967295, every run.
//
// Each row asserts the program's own stdout AND its exit code, and the leak
// row runs the construction 200 times so LeakSanitizer has a signal
// (tests/README.md: a one-shot leak can hide under the sanitizer's noise).
//
// The admitting twins of this shape — a value ALREADY at the declared value
// type (`["a": 1.5]` at a `double` value) and the KEY slot's own §5.1
// widening (`Dictionary<long, string> := [7: "LIT"]`, found by an `int`
// lookup) — are green on the base and on the fix, so they pin nothing as
// gtest rows; they live under the lane's `probes/corpus-candidates/`
// directory with the sentence that decides them.
//
// Cite: spec §5.1 (implicit numeric conversion), §15.4 (a collection
// literal's target type and its per-element conversion), §4.8 (the
// dictionary's key and value slots), §22.10 (a primary constructor's
// parameter default), v0.361. Related: #6541 (the dictionary KEY path's §5.1
// widening), #10535 (the Set literal's element widening — the twin of this
// issue), #5084 (the nullable-value carrier lift the value slot shares).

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
// `Dictionary<string, double> := ["a": 1]` (int → double) and
// `Dictionary<string, long> := ["a": -1]` (int → long, and the SIGN must
// survive: §5.1's `int` → `long` is a SIGN extension, not a zero extension).
//
// FAIL-WITHOUT (base `r30-c1`, 03294969e): the value is stored with its
// SOURCE width and encoding and the read back decodes it as the declared V —
// 5e-324 (the `int` 1's BITS decoded as a `double`) and 4294967295 (the
// ZERO-EXTENDED `int` -1 decoded as a `long`).
//
// PASS-WITH: the values are converted to the declared V before they are
// stored — 1 and -1.
BEZEL_TEST(dictionary_value_slot_widening_10556,
           issue_repro_dict_literal_value_widened_spec_5_1) {
    const JitResult r = runAot(R"BZ(
module Repro;
public class Program
  public static method Main(): int
    var d: Dictionary<string, double> := ["a": 1];
    Console.WriteLine(d["a"]);
    var e: Dictionary<string, long> := ["a": -1];
    Console.WriteLine(e["a"]);
    return 0;
  end Main;
end Program;
)BZ");
    ranAndPrinted(r, "1\n-1\n");
}

// ── The OTHER TWO sites that encode a value into the slot ──────────────────
// The literal is one of three spellings of the SAME defect, so a literal-only
// fix would leave the `.Add`-built and the literal-built dictionary
// disagreeing. These two rows pin the twins.
//
// The `.Add` member (`tryLowerCollectionInstanceCall`'s `encodeValue`).
//
// FAIL-WITHOUT (base): 5e-324 / 4294967295, exactly as the literal path.
//
// PASS-WITH: 1 and -1.
BEZEL_TEST(dictionary_value_slot_widening_10556,
           dict_add_member_value_widened_spec_5_1) {
    const JitResult r = runAot(R"BZ(
module Repro;
public class Program
  public static method Main(): int
    var d := new Dictionary<string, double>();
    d.Add("a", 1);
    Console.WriteLine(d["a"]);
    var e := new Dictionary<string, long>();
    e.Add("a", -1);
    Console.WriteLine(e["a"]);
    return 0;
  end Main;
end Program;
)BZ");
    ranAndPrinted(r, "1\n-1\n");
}

// The INDEXER SET (`lowerCollectionIndexerSet`'s `encodeValue`).
//
// FAIL-WITHOUT (base): 5e-324 / 4294967295.
//
// PASS-WITH: 1 and -1.
BEZEL_TEST(dictionary_value_slot_widening_10556,
           dict_indexer_set_value_widened_spec_5_1) {
    const JitResult r = runAot(R"BZ(
module Repro;
public class Program
  public static method Main(): int
    var d := new Dictionary<string, double>();
    d["a"] := 1;
    Console.WriteLine(d["a"]);
    var e := new Dictionary<string, long>();
    e["a"] := -1;
    Console.WriteLine(e["a"]);
    return 0;
  end Main;
end Program;
)BZ");
    ranAndPrinted(r, "1\n-1\n");
}

// ── EVERY position a dictionary literal can appear in ─────────────────────
// §5.1's conversions apply at "every position where this section's implicit
// conversions apply — there is no position carve-out", and the literal's
// element conversion (§15.4) is decided by the TARGET TYPE, so the value
// conversion follows the literal into every position. One row per position,
// because a fix that only reached the LOCAL declaration would leave the
// other four reading the wrong number.
//
// (i) the FIELD INITIALIZER.
//
// FAIL-WITHOUT (base): the field's dictionary stores the `int` BITS.
//
// PASS-WITH: -1.
BEZEL_TEST(dictionary_value_slot_widening_10556,
           dict_literal_in_field_initializer_value_widened_spec_15_4) {
    const JitResult r = runAot(R"BZ(
module Repro;
public class Holder
  public d: Dictionary<string, long> := ["a": -1];
end Holder;
public class Program
  public static method Main(): int
    var h := new Holder();
    Console.WriteLine(h.d["a"]);
    return 0;
  end Main;
end Program;
)BZ");
    ranAndPrinted(r, "-1\n");
}

// (ii) the PARAMETER DEFAULT (§22.10 — a primary constructor's parameter
// default; the default's literal is materialized by the SAME dictionary
// literal materializer).
//
// FAIL-WITHOUT (base): -1 is stored as the zero-extended `int`.
//
// PASS-WITH: -1.
BEZEL_TEST(dictionary_value_slot_widening_10556,
           dict_literal_in_parameter_default_value_widened_spec_22_10) {
    const JitResult r = runAot(R"BZ(
module Repro;
public class Box
  public _c: Dictionary<string, long>;
  public constructor(c: Dictionary<string, long> := ["a": -1])
    _c := c;
  end constructor;
end Box;
public class Program
  public static method Main(): int
    var b := new Box();
    Console.WriteLine(b._c["a"]);
    return 0;
  end Main;
end Program;
)BZ");
    ranAndPrinted(r, "-1\n");
}

// (iii) the RETURN VALUE.
//
// FAIL-WITHOUT (base): the returned dictionary's value is the `int` BITS.
//
// PASS-WITH: 1.
BEZEL_TEST(dictionary_value_slot_widening_10556,
           dict_literal_as_return_value_widened_spec_15_4) {
    const JitResult r = runAot(R"BZ(
module Repro;
public class Program
  public static method Make(): owned Dictionary<string, double> => ["a": 1];
  public static method Main(): int
    var d := Make();
    Console.WriteLine(d["a"]);
    return 0;
  end Main;
end Program;
)BZ");
    ranAndPrinted(r, "1\n");
}

// (iv) the ARGUMENT.
//
// FAIL-WITHOUT (base): the argument's dictionary stores the `int` BITS.
//
// PASS-WITH: 1.
BEZEL_TEST(dictionary_value_slot_widening_10556,
           dict_literal_as_argument_value_widened_spec_15_4) {
    const JitResult r = runAot(R"BZ(
module Repro;
public class Program
  public static method Take(d: Dictionary<string, double>): int
    Console.WriteLine(d["a"]);
    return 0;
  end Take;
  public static method Main(): int
    return Take(["a": 1]);
  end Main;
end Program;
)BZ");
    ranAndPrinted(r, "1\n");
}

// ── The other §5.1 widening directions at the value slot ───────────────────
// The trigger is a PAIR of types, so a fix written for `int` → `long` alone
// would leave `int` → `double`, `int` → `float` and `float` → `double`
// untouched. One row each.
//
// `int` → `float` (§5.1's table admits `int` → `float`).
//
// FAIL-WITHOUT (base): the `int` BITS are decoded as a `float`.
//
// PASS-WITH: 1.5.
BEZEL_TEST(dictionary_value_slot_widening_10556,
           dict_literal_float_value_widened_from_int_spec_5_1) {
    const JitResult r = runAot(R"BZ(
module Repro;
public class Program
  public static method Main(): int
    var d: Dictionary<string, float> := ["a": 2];
    Console.WriteLine(d["a"]);
    return 0;
  end Main;
end Program;
)BZ");
    ranAndPrinted(r, "2\n");
}

// `float` → `double` (§5.1's one binary-float widening row).
//
// FAIL-WITHOUT (base): the `float`'s BITS are decoded as a `double`.
//
// PASS-WITH: 1.5.
BEZEL_TEST(dictionary_value_slot_widening_10556,
           dict_literal_double_value_widened_from_float_spec_5_1) {
    const JitResult r = runAot(R"BZ(
module Repro;
public class Program
  public static method Main(): int
    var d: Dictionary<string, double> := ["a": 1.5f];
    Console.WriteLine(d["a"]);
    return 0;
  end Main;
end Program;
)BZ");
    ranAndPrinted(r, "1.5\n");
}

// A NEGATIVE value at a `long` slot, so a fix that got the sign wrong (a
// zero extension where §5.1 wants a sign extension) is caught — the issue's
// own `["a": -1]` row is the same shape, and this row pins it through the
// `.Add` path with a NON-constant source (a `long` local's `int` value).
//
// FAIL-WITHOUT (base): the `int` -1 is zero-extended.
//
// PASS-WITH: -1.
BEZEL_TEST(dictionary_value_slot_widening_10556,
           dict_add_negative_value_sign_extends_spec_5_1) {
    const JitResult r = runAot(R"BZ(
module Repro;
public class Program
  public static method Main(): int
    var i := -1;
    var d := new Dictionary<string, long>();
    d.Add("a", i);
    Console.WriteLine(d["a"]);
    return 0;
  end Main;
end Program;
)BZ");
    ranAndPrinted(r, "-1\n");
}

// ── The `decimal` value type: the same missing conversion, with a
//    memory-safety consequence ─────────────────────────────────────────────
// §5.1's table admits `int` → `decimal`, and `decimal` is a 16-byte STRUCT
// (the value slot stores a heap-boxed struct for it), so the unconverted
// `int` was stored in the SCALAR slot and the read back loaded a 16-byte
// decimal struct out of it — a read from an `inttoptr`'d address.
//
// FAIL-WITHOUT (base): the program dies with SIGSEGV (exit 139) — MEASURED on
// the base, both the literal and the `.Add` spelling.
//
// PASS-WITH: the `int` is converted to the `decimal` it is, the decimal is
// boxed, and the read back is 1.
BEZEL_TEST(dictionary_value_slot_widening_10556,
           dict_literal_decimal_value_widened_from_int_spec_5_1) {
    const JitResult r = runAot(R"BZ(
module Repro;
public class Program
  public static method Main(): int
    var d: Dictionary<string, decimal> := ["a": 1];
    Console.WriteLine(d["a"]);
    var e := new Dictionary<string, decimal>();
    e.Add("a", 1);
    Console.WriteLine(e["a"]);
    return 0;
  end Main;
end Program;
)BZ");
    ranAndPrinted(r, "1\n1\n");
}

// ── The leak leg ───────────────────────────────────────────────────────────
// The issue's repro run 200 times, so LeakSanitizer has a signal (a one-shot
// leak can hide under the sanitizer's noise). The dictionary is a heap
// object, so every iteration's dictionary must be released at scope end.
//
// FAIL-WITHOUT (base): the value is the `int` BITS, so the row fails on the
// printed value before the leak census can say anything.
//
// PASS-WITH: 200 iterations, the value is -1 every time, and LeakSanitizer
// counts nothing.
BEZEL_TEST(dictionary_value_slot_widening_10556,
           dict_literal_value_widening_no_leak_spec_15_4) {
    const JitResult r = runAotChecked(R"BZ(
module Repro;
public class Program
  public static method Main(): int
    var last: long := 0;
    for var i in 0..<200 do
      var d: Dictionary<string, long> := ["a": -1];
      last := d["a"];
    end for;
    Console.WriteLine(last);
    return 0;
  end Main;
end Program;
)BZ");
    ranAndPrinted(r, "-1\n");
    assertNoLeak(r);
}
