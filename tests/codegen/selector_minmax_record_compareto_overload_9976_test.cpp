// Regression tests for issue #9976 — the SELECTOR `Min`/`Max` whose result
// type `U` is a USER RECORD that declares an `int`-taking `CompareTo`
// BEFORE the record-taking one.
//
// WHAT THE DOCUMENTS REQUIRE.
//
//   * stdlib §5 (v0.361) declares the selector form
//         public method Min<U>(selector: (T) -> U): U where U: IComparable<U>;
//         public method Max<U>(selector: (T) -> U): U where U: IComparable<U>;
//     ⇒ `U` is the SELECTOR's RETURN TYPE — here the RECORD itself — and the
//     ORDER is that type's own `IComparable<U>.CompareTo`.
//   * stdlib §2.8 (v0.361) declares `IComparable<T>`, and its comparison
//     fixes what the ORDER means: "`a.CompareTo(b)` returns a negative number
//     if `a < b`, zero if equal, a positive number if `a > b`".
//   * spec §14.2 *Interface conformance* rule 2 (v0.361): the type conforms
//     to `IComparable<U>` by declaring the MATCHING member — the overload
//     whose parameter is `U`.
//   * spec §22.6 (v0.361): overloads are legal, so a type may declare more
//     than one `CompareTo`.
//
// THE DEFECT. The SELECTOR `Min`/`Max` arm of
// `src/codegen/LlvmBackend_Calls.cpp`'s
// `Emitter::tryLowerCollectionInstanceCall` decided the §2.8 shape itself:
// it looked the member up with `findMethodByName(uRef->declaration,
// "CompareTo")`, which returns the FIRST member of that name, and then
// checked that overload's parameter. With `CompareTo(other: int)` declared
// BEFORE `CompareTo(other: R)` the arm read the `int` overload, judged it NOT
// self-taking, and refused the call with
//
//   "Min() with a selector requires the selector's result type to satisfy
//    `U: IComparable<U>` (stdlib §5 / §2.8, spec §14.2); `R` does not — its
//    `CompareTo` could not be resolved for dispatch."
//
// — a FALSE rejection, for a record that DOES declare the matching member.
//
// The sibling no-selector path had already been fixed on this base by #9444
// (aa447a16a): the comparator thunks call the overload whose parameter is the
// element type, not the first by name. That fix introduced the ONE lookup
// `selfCompareToOverload`; the SELECTOR arm kept its own copy of the
// decision, and a second spelling of one decision is exactly how the two
// paths came to disagree. The fix reuses that lookup.
//
// ⇒ EVERY ROW HERE IS RED ON THE BASE: the program must COMPILE, RUN and
// PRINT the expected value. A refusal is observed as a FAILURE of the row.
//
// New tests use the `runAot` oracle (the in-process JIT harness is
// deprecated); the leak row uses the checked oracle (`runAotChecked`), whose
// LeakSanitizer leg makes a leaked closure cell a non-zero exit.

#include "support/aot_support.hpp"
#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "test_harness.hpp"

#include <string>

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// The issue's own record, VERBATIM: the `int` overload comes FIRST and
// always returns 0; the `R` overload REVERSES the order (`other.V - V`, so
// `a.CompareTo(b)` is positive exactly when `a < b`).
const char* kRec =
    "module M;\n"
    "record R(V: int): IComparable<R>\n"
    "  public method CompareTo(other: int): int => 0;\n"
    "  public method CompareTo(other: R): int => other.V - V;\n"
    "end R;\n";

// The issue's own program, VERBATIM: an `Array<int>` of 1, 5, 3 projected
// onto `R`, whose `CompareTo` REVERSES the value order — so the MINIMUM by
// `CompareTo` is the LARGEST value (5) and the MAXIMUM is the smallest (1).
const char* kProg =
    "public class Program\n"
    "  public static method Main(): int\n"
    "    using var a := new Array<int>(3, 0);\n"
    "    a[0] := 1; a[1] := 5; a[2] := 3;\n"
    "    var m := a.%s(lambda(x: int) => new R(x));\n"
    "    Console.WriteLine(m.V.ToString());\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The GENERIC-RECORD twin of the record above: `R<T>` with a second field of
// the type parameter, so the matching member is `CompareTo(other: R<T>)` —
// monomorphized at the instantiation (§14.1).
const char* kGenericRec =
    "module M;\n"
    "record R<T>(V: int, W: T): IComparable<R<T>>\n"
    "  public method CompareTo(other: int): int => 0;\n"
    "  public method CompareTo(other: R<T>): int => other.V - V;\n"
    "end R;\n";

const char* kGenericProg =
    "public class Program\n"
    "  public static method Main(): int\n"
    "    using var a := new Array<int>(3, 0);\n"
    "    a[0] := 1; a[1] := 5; a[2] := 3;\n"
    "    var m := a.Min(lambda(x: int) => new R<int>(x, 0));\n"
    "    Console.WriteLine(m.V.ToString());\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

std::string prog(const std::string& which) {
    std::string p = kProg;
    const std::string marker = "%s";
    const std::size_t at = p.find(marker);
    p.replace(at, marker.size(), which);
    return std::string(kRec) + p;
}

// The 201-iteration program: the selector arm is exercised 201 times, so a
// leaked closure cell (one per call, fix #9375's shape) is far above the
// sanitizer's noise. `for var i in 0 .. 200` is INCLUSIVE — 201 iterations,
// as the neighbouring rows in
// `linq_minmax_selector_empty_source_leak_9375_test.cpp` count.
const char* kProgLoop =
    "public class Program\n"
    "  public static method Main(): int\n"
    "    using var a := new Array<int>(3, 0);\n"
    "    a[0] := 1; a[1] := 5; a[2] := 3;\n"
    "    var acc := 0;\n"
    "    for var i in 0 .. 200 do\n"
    "      var m := a.Min(lambda(x: int) => new R(x));\n"
    "      acc := acc + m.V;\n"
    "    end;\n"
    "    Console.WriteLine(acc.ToString());\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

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

// The GENERIC-RECORD sibling: the same gate, one step further — the
// selector's result type is a GENERIC record `R<T>`, whose
// `CompareTo(other: R<T>)` is monomorphized at the instantiation (§14.1).
// The gate's copy of the lookup read the `int` overload here too, and the
// record DOES declare the matching member.
//
// MEASURED on the base: the program was REFUSED with the same false
// diagnostic.
BEZEL_TEST(selector_minmax_record_compareto_overload_9976,
           min_over_a_generic_record_u_whose_int_compare_to_overload_is_declared_first) {
    auto r = runAot(std::string(kGenericRec) + kGenericProg);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "5\n");
}

// The issue's own repro, verbatim: the MINIMUM by the record's own
// `CompareTo(R)` — which reverses the value order — is the element with the
// LARGEST value (5).
//
// MEASURED on the base (r30-c1): the program was REFUSED with "Min() with a
// selector requires the selector's result type to satisfy `U: IComparable<U>`
// …; `R` does not — its `CompareTo` could not be resolved for dispatch."
BEZEL_TEST(selector_minmax_record_compareto_overload_9976,
           min_over_a_record_u_whose_int_compare_to_overload_is_declared_first) {
    auto r = runAot(prog("Min"));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "5\n");
}

// The `Max` sibling of the issue's repro: the MAXIMUM by the record's own
// `CompareTo(R)` — which reverses the value order — is the element with the
// SMALLEST value (1).
//
// MEASURED on the base: the same false refusal.
BEZEL_TEST(selector_minmax_record_compareto_overload_9976,
           max_over_a_record_u_whose_int_compare_to_overload_is_declared_first) {
    auto r = runAot(prog("Max"));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "1\n");
}

// THE LEAK BOUNDARY CONTROL. The selector arm mints a closure cell per call
// and releases it at the loop end; 201 calls must leave nothing behind. The
// checked oracle arms LeakSanitizer BY CONSTRUCTION, so a leaked cell is a
// non-zero exit (and a SUMMARY line).
//
// MEASURED on the base: the program was REFUSED before it ever ran.
BEZEL_TEST(selector_minmax_record_compareto_overload_9976,
           min_over_a_record_u_whose_int_compare_to_overload_is_declared_first_leaks_nothing) {
    auto r = runAotChecked(std::string(kRec) + kProgLoop);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "1005\n");
    assertNoLeak(r);
}
