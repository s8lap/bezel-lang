// Regression tests for issue #9991 — `Math.Min` / `Math.Max` / `Math.Clamp`
// over a RECORD (or CLASS) operand whose type declares an `int`-taking
// `CompareTo` BEFORE the record-taking one.
//
// WHAT THE DOCUMENTS REQUIRE.
//
//   * stdlib §2.2 (v0.361) declares the intrinsics
//         public static method Min<T>(a: T, b: T): T where T: IComparable<T>;
//         public static method Max<T>(a: T, b: T): T where T: IComparable<T>;
//         public static method Clamp<T>(value: T, low: T, high: T): T
//                                            where T: IComparable<T>;
//     and fixes what they compute: "Ordering throughout is `T`'s `CompareTo`
//     (§2.8). `Min(a, b)` returns `a` when `a.CompareTo(b) <= 0` and `b`
//     otherwise; `Max(a, b)` returns `a` when `a.CompareTo(b) >= 0` and `b`
//     otherwise — so a tie returns `a` in both […] `Clamp(value, low, high)`
//     returns `low` when `value` compares less than `low`, `high` when it
//     compares greater than `high`, and `value` otherwise."
//   * stdlib §2.8 (v0.361) fixes what the ORDER means: "`a.CompareTo(b)`
//     returns a negative number if `a < b`, zero if equal, a positive number
//     if `a > b`".
//   * spec §14.2 *Interface conformance* rule 2 (v0.361): the type conforms to
//     `IComparable<R>` by declaring the MATCHING member — the overload whose
//     parameter is `R`.
//   * spec §22.6 (v0.361): overloads are legal, so a type may declare more
//     than one `CompareTo`.
//
// THE DEFECT. `Emitter::tryLowerBuiltinClassCall`'s `comparableCompareTo`
// lambda (`src/codegen/LlvmBackend_Calls.cpp`, the `if (cls == "Math")` arm)
// resolved the operand's comparison member with
// `findMethodByName(t->declaration, "CompareTo")` — the FIRST member of that
// NAME — and accepted it whenever it had one parameter, WITHOUT asking
// whether that parameter IS the operand's own type. With
// `CompareTo(other: int)` declared BEFORE `CompareTo(other: R)` the `int`
// overload was chosen and was then called with a RECORD operand:
//
//   Call parameter type does not match function signature!
//     %12 = load %record.R, ptr %3, align 4
//    i32  %13 = call i32 @"bz$M.R$CompareTo"(ptr %2, %record.R %12)
//   bezelc: codegen error: IR verification failed (malformed IR emitted; see
//   report above)
//
// — an ABORTED compiler on a program the documents admit.
//
// The sibling paths already ask the ONE lookup that decides this correctly:
// the comparator thunks (fix #9444) and the SELECTOR `Min`/`Max` arm (fix
// #9976) both use `selfCompareToOverload` — the non-static, single-parameter
// `CompareTo` whose parameter IS the declaring type. This lambda kept its own
// copy of the decision, and a second spelling of one decision is exactly how
// the paths came to disagree. The fix reuses that lookup.
//
// ⇒ EVERY ROW HERE IS RED ON THE BASE: the program must COMPILE, RUN and PRINT
// the expected value. A refusal, or an aborted compiler, is observed as a
// FAILURE of the row.
//
// New tests use the `runAot` oracle (the in-process JIT harness is
// deprecated); the leak row uses the checked oracle (`runAotChecked`), whose
// LeakSanitizer leg makes a leaked allocation a non-zero exit.

#include "support/aot_support.hpp"
#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "test_harness.hpp"

#include <string>

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// The issue's own record, VERBATIM: the `int` overload comes FIRST and always
// returns 0; the `R` overload REVERSES the order (`other.V - V`, so
// `a.CompareTo(b)` is positive exactly when `a < b`).
//
// ⇒ IN THE RECORD'S OWN ORDER the values run BACKWARDS: R(7) < R(5) < R(3) <
// R(1). So `Max(R(1), R(5))` is R(1) ("1"), `Min(R(1), R(5))` is R(5) ("5"),
// and `Clamp(R(7), R(5), R(1))` — whose `low` (R(5)) is below its `high`
// (R(1)) in that order, so stdlib §2.2's `ArgumentException` precondition
// holds — returns `low` ("5"), because R(7) compares less than R(5).
const char* kRec =
    "module M;\n"
    "record R(V: int): IComparable<R>\n"
    "  public method CompareTo(other: int): int => 0;\n"
    "  public method CompareTo(other: R): int => other.V - V;\n"
    "end R;\n";

// The issue's own program, VERBATIM: `Math.Max` over two records whose
// `CompareTo` REVERSES the value order, so the MAXIMUM is the SMALLEST value.
const char* kMaxProg =
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var a := new R(1);\n"
    "    var b := new R(5);\n"
    "    var m := Math.Max(a, b);\n"
    "    Console.WriteLine(m.V.ToString());\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The `Min` sibling of the issue's repro: the MINIMUM by the record's own
// `CompareTo(R)` — which reverses the value order — is the LARGEST value.
const char* kMinProg =
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var a := new R(1);\n"
    "    var b := new R(5);\n"
    "    var m := Math.Min(a, b);\n"
    "    Console.WriteLine(m.V.ToString());\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The `Clamp` sibling: stdlib §2.2's "returns `low` when `value` compares less
// than `low`, `high` when it compares greater than `high`, and `value`
// otherwise". In the record's own (reversed) order R(7) < R(5) < R(1), so
// `low` = R(5) and `high` = R(1) are in the order §2.2 requires (no
// `ArgumentException`), and R(7) compares less than `low` — the answer is
// `low`, i.e. R(5) → "5".
const char* kClampProg =
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var v := new R(7);\n"
    "    var lo := new R(5);\n"
    "    var hi := new R(1);\n"
    "    var m := Math.Clamp(v, lo, hi);\n"
    "    Console.WriteLine(m.V.ToString());\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The CLASS sibling: the same first-by-name lookup served a class operand too
// (the `comparableCompareTo` lambda's kind test admits a class that implements
// `IComparable<T>`, §14.2 rule 1 / stdlib §2.2). `C` declares the `int`
// overload BEFORE the `C` one, so the base read the `int` overload and called
// it with a CLASS operand — malformed IR again.
//
// A class instance is a DISPOSABLE heap object, so the operands are bound
// with `using var` (the class row owns its instances; stdlib §2.2's
// "Ownership at class-typed substitutions" makes `Math.Max` return a BORROW of
// one of them, so the caller takes no disposal obligation).
const char* kClass =
    "module M;\n"
    "class C: IComparable<C>\n"
    "  public V: int;\n"
    "  public constructor(v: int) V := v; end constructor;\n"
    "  public method CompareTo(other: int): int => 0;\n"
    "  public method CompareTo(other: C): int => other.V - V;\n"
    "end C;\n";

const char* kClassProg =
    "public class Program\n"
    "  public static method Main(): int\n"
    "    using var a := new C(1);\n"
    "    using var b := new C(5);\n"
    "    var m := Math.Max(a, b);\n"
    "    Console.WriteLine(m.V.ToString());\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The same record with a REFERENCE-typed foreign overload declared FIRST: the
// `string`-taking `CompareTo` precedes the record-taking one.
const char* kRecStrOverload =
    "module M;\n"
    "record R(V: int): IComparable<R>\n"
    "  public method CompareTo(other: string): int => 0;\n"
    "  public method CompareTo(other: R): int => other.V - V;\n"
    "end R;\n";

// The 201-iteration program: the intrinsic is exercised 201 times, so a
// leaked allocation (one per call) is far above the sanitizer's noise.
// `for var i in 0 .. 200` is INCLUSIVE — 201 iterations, as the neighbouring
// rows in `linq_minmax_selector_empty_source_leak_9375_test.cpp` count.
//
// `Math.Max` returns R(1) every time (the record's own order REVERSES the
// value order), so the accumulator is 201.
const char* kProgLoop =
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var a := new R(1);\n"
    "    var b := new R(5);\n"
    "    var acc := 0;\n"
    "    for var i in 0 .. 200 do\n"
    "      var m := Math.Max(a, b);\n"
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

// The issue's own repro, VERBATIM: the MAXIMUM by the record's own
// `CompareTo(R)` — which reverses the value order — is the SMALLEST value (1).
//
// MEASURED on the base (r30-c1): the compiler ABORTED —
// "Call parameter type does not match function signature! … bezelc: codegen
// error: IR verification failed (malformed IR emitted; see report above)".
BEZEL_TEST(math_minmax_clamp_record_compareto_overload_9991,
           max_over_a_record_whose_int_compare_to_overload_is_declared_first) {
    auto r = runAot(std::string(kRec) + kMaxProg);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "1\n");
}

// The `Min` sibling of the issue's repro: the MINIMUM by the record's own
// `CompareTo(R)` is the LARGEST value (5).
//
// MEASURED on the base: the same aborted compiler.
BEZEL_TEST(math_minmax_clamp_record_compareto_overload_9991,
           min_over_a_record_whose_int_compare_to_overload_is_declared_first) {
    auto r = runAot(std::string(kRec) + kMinProg);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "5\n");
}

// The `Clamp` sibling: stdlib §2.2's order over the record's own (reversed)
// order returns `low` — R(5) → "5".
//
// MEASURED on the base: the same aborted compiler.
BEZEL_TEST(math_minmax_clamp_record_compareto_overload_9991,
           clamp_over_a_record_whose_int_compare_to_overload_is_declared_first) {
    auto r = runAot(std::string(kRec) + kClampProg);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "5\n");
}

// The CLASS sibling of the issue's repro: the same first-by-name lookup served
// a class operand too, and the `int` overload was called with a CLASS operand.
//
// MEASURED on the base: the same aborted compiler.
BEZEL_TEST(math_minmax_clamp_record_compareto_overload_9991,
           max_over_a_class_whose_int_compare_to_overload_is_declared_first) {
    auto r = runAot(std::string(kClass) + kClassProg);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "1\n");
}

// The same defect with a REFERENCE-typed foreign overload: `CompareTo(other:
// string)` declared BEFORE `CompareTo(other: R)`. The record still conforms to
// `IComparable<R>` (§14.2 rule 2 — the matching member is the one whose
// parameter is `R`), so the call is admissible and must be ordered by the
// record's own `CompareTo(R)`.
//
// This row also pins that the fix selects the SELF-TYPED overload, not merely
// an overload whose parameter happens to lower compatibly: the `string`
// overload lowers to a pointer, so a lookup that accepted it would have
// produced a call with the wrong argument type.
//
// MEASURED on the base: the same aborted compiler ("Call parameter type does
// not match function signature!").
BEZEL_TEST(math_minmax_clamp_record_compareto_overload_9991,
           max_over_a_record_whose_string_compare_to_overload_is_declared_first) {
    auto r = runAot(std::string(kRecStrOverload) + kMaxProg);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "1\n");
}

// THE LEAK BOUNDARY CONTROL. The intrinsic is exercised 201 times and must
// leave nothing behind. The checked oracle arms LeakSanitizer BY CONSTRUCTION,
// so a leaked allocation is a non-zero exit (and a SUMMARY line).
//
// MEASURED on the base: the program was REFUSED by the aborted compiler before
// it ever ran.
BEZEL_TEST(math_minmax_clamp_record_compareto_overload_9991,
           max_over_a_record_whose_int_compare_to_overload_is_declared_first_leaks_nothing) {
    auto r = runAotChecked(std::string(kRec) + kProgLoop);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "201\n");
    assertNoLeak(r);
}

// ---------------------------------------------------------------------------
// fix-forward (review rev-m20m26m28, REJECT of bc62d2785): a CLASS whose ONLY
// `CompareTo` takes `C?`. spec §14.2 *Interface conformance* rule 2 with §11.2
// (v0.361): the parameter of a conforming member must match exactly, "only the
// T -> T? nullability widening admitted", so `CompareTo(other: C?)` IS the
// class's `IComparable<C>` witness and `Math.Min`/`Max`/`Clamp` (stdlib §2.2)
// order by it. The first cut of this fix asked the RECORD rule's exact-only
// lookup (`selfCompareToOverload`) for a class and REFUSED the call with the
// #2786 guard ("`Math.Min` could not lower a comparison …"), which the base
// (r30-c1) and the collection arms (fix #9974) both admit.
//
// The witness REVERSES the value order (`other!.V - this.V`), so in the
// class's own order C(2) < C(1) < C(0).
namespace {
const char* kNullableClass =
    "module P;\n"
    "class C: IComparable<C>\n"
    "  public V: int;\n"
    "  public constructor(v: int) this.V := v; end constructor;\n"
    "  public method CompareTo(other: C?): int => other!.V - this.V;\n"
    "end C;\n";
}  // namespace

// The reviewer's probe (p2_nullable_param.bzl): Min(C(0), C(2)) is C(2) and
// Max is C(0) in the reversed order; the collection arms agree.
//
// MEASURED on bc62d2785 (cherry-picked onto r30-c1): REFUSED with the #2786
// "could not lower a comparison" error.
BEZEL_TEST(math_minmax_clamp_record_compareto_overload_9991,
           min_max_over_a_class_whose_only_compare_to_takes_nullable_self) {
    auto r = runAot(std::string(kNullableClass) +
        "public class Program\n"
        "  public static method Main(): int\n"
        "    using var c0 := new C(0);\n"
        "    using var c1 := new C(2);\n"
        "    using var c2 := new C(1);\n"
        "    using var a := new Array<C>(3, c0);\n"
        "    a[0] := c0; a[1] := c1; a[2] := c2;\n"
        "    Console.WriteLine(Math.Min(c0, c1).V.ToString() + \" \" + Math.Max(c0, c1).V.ToString());\n"
        "    Console.WriteLine(a.Min().V.ToString() + \" \" + a.Max().V.ToString());\n"
        "    using var s := a.Sorted();\n"
        "    Console.WriteLine(s[0].V.ToString() + s[1].V.ToString() + s[2].V.ToString());\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "2 0\n2 0\n210\n");
}

// The `Clamp` sibling, low = C(2), high = C(0) (low below high in the class's
// reversed order, so stdlib §2.2's precondition holds): C(5) is below low
// ("2"), C(1) is inside ("1"), C(-1) is above high ("0").
//
// MEASURED on bc62d2785: REFUSED with the same #2786 error.
BEZEL_TEST(math_minmax_clamp_record_compareto_overload_9991,
           clamp_over_a_class_whose_only_compare_to_takes_nullable_self) {
    auto r = runAot(std::string(kNullableClass) +
        "public class Program\n"
        "  public static method Main(): int\n"
        "    using var lo := new C(2);\n"
        "    using var hi := new C(0);\n"
        "    using var below := new C(5);\n"
        "    using var inside := new C(1);\n"
        "    using var above := new C(-1);\n"
        "    Console.WriteLine(Math.Clamp(below, lo, hi).V.ToString() + \" \" +\n"
        "      Math.Clamp(inside, lo, hi).V.ToString() + \" \" +\n"
        "      Math.Clamp(above, lo, hi).V.ToString());\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "2 1 0\n");
}

// The CONVERTIBLE twin: `class Node: IFoo` whose only witness is
// `CompareTo(other: IFoo?)` — the §11.2 widening of the interface-typed
// witness `math_minmax_iface_arg_2782`'s `control_class_argument_unchanged`
// pins (§14.2 rule 1, "the class declares the matching members"). Reversed
// order again: Min(Node(0), Node(2)) is Node(2), Max is Node(0).
//
// MEASURED on bc62d2785: REFUSED with the same #2786 error
// (`convertibleCompareToOverload` skipped a nullable formal).
BEZEL_TEST(math_minmax_clamp_record_compareto_overload_9991,
           min_max_over_a_class_whose_only_compare_to_takes_nullable_interface) {
    auto r = runAot(
        "module P;\n"
        "interface IFoo: IComparable<IFoo>\n"
        "  method Key(): int;\n"
        "end IFoo;\n"
        "class Node: IFoo\n"
        "  public V: int;\n"
        "  public constructor(v: int) this.V := v; end constructor;\n"
        "  public method Key(): int => this.V;\n"
        "  public method CompareTo(other: IFoo?): int => other!.Key() - this.V;\n"
        "end Node;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    using var a := new Node(0);\n"
        "    using var b := new Node(2);\n"
        "    Console.WriteLine(Math.Min(a, b).V.ToString() + \" \" + Math.Max(a, b).V.ToString());\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "2 0\n");
}
