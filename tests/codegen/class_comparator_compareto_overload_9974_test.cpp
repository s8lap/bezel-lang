// Regression tests for issue #9974 — a CLASS element's comparator picked the
// FIRST declared `CompareTo` overload BY NAME, so `Array<C>.Sort()` (and
// `Sorted()`, `Min()`, `Max()`, and `Math.Min`/`Max`/`Clamp`) dispatched the
// wrong overload.
//
// WHAT THE DOCUMENTS REQUIRE.
//
//   * spec §14.2 *Interface conformance* rule 2 (v0.361): a type conforms to
//     `IComparable<T>` by declaring the MATCHING member — the overload whose
//     parameter is `T`.
//   * spec §22.6 (v0.361): overloads are legal, so a type may declare more
//     than one `CompareTo`; the first one by name is not thereby the
//     conforming one.
//   * spec §11.2 (v0.361): for interface implementation the parameter types
//     must match exactly, with only the `T -> T?` nullability widening
//     admitted — so a class that declares ONLY `CompareTo(other: int)` does
//     NOT conform, and sema rejects it.
//   * stdlib §4.4 (v0.361): `Array<T>.Sort()` / `Sorted()` — "for a concrete
//     element type the natural-order comparer is that type's own `CompareTo`";
//     stdlib §5.1 (v0.361): `Min()` / `Max()` under the same
//     `where T: IComparable<T>` constraint; stdlib §2.2 (v0.361; §2.8 for `IComparable`):
//     `Math.Min<T>(a: T, b: T): T where T: IComparable<T>`.
//   * stdlib §2.8 (v0.361, `IComparable<T>`): "`a.CompareTo(b)` returns a negative number if
//     `a < b`, zero if equal, a positive number if `a > b`" — the order the
//     class's own member defines is the order the collections must impose.
//
// THE DEFECT. The CLASS comparator thunk (`buildObjectCompareToThunk`,
// src/codegen/LlvmBackend_Calls3.cpp) and the class arms of
// src/codegen/LlvmBackend_Calls.cpp (`Array<T>.Sort()` / `Sorted()` /
// `Min()` / `Max()`, the selector `Min`/`Max`, and `Math.Min`/`Max`/`Clamp`)
// looked the member up with `findMethodByName(decl, "CompareTo")` — the
// FIRST member of that name. With `CompareTo(other: int)` declared BEFORE
// `CompareTo(other: C)` the `int` overload was selected in its place: its
// ABI is `int CompareTo(ptr, i32)`, so the ordering call passed the ELEMENT
// POINTER where the callee wanted an `i32` —
//
//     Call parameter type does not match function signature!
//       %3 = load ptr, ptr %1, align 8
//      i32  %4 = call i32 @"bz$P.C$CompareTo"(ptr %2, ptr %3)
//     bezelc: codegen error: IR verification failed (malformed IR emitted)
//
// — the compiler ABORTED, so the program never ran.
//
// MEASURED on the base (r30-c1 = 8e4bf4b81): the issue's own repro below
// ABORTED the compiler with exactly that report.
//
// ORACLE. `runAot` — the AOT path. Every row asserts the EXACT STDOUT (a
// VALUE oracle, never "no diagnostic was produced"), so the program must
// BUILD, RUN and print what the class's own `CompareTo` orders. A rejected
// program — or one whose compile aborts, which is the base's behaviour —
// yields the harness's "<did-not-run>" sentinel, which no expected string
// matches, so the base's malformed-IR abort is observed as a FAILURE.
//
// WHY EVERY ROW LOOPS 200 TIMES. The comparison is repeated 200× inside the
// program, so the comparator runs hundreds of times and a wrong dispatch is
// not a one-shot accident (CLAUDE.md, *Test and oracle rules*: "one-shot leak
// repros (loop 50–500×)"). The last row is the suite's named LEAK BOUNDARY
// CONTROL: it mints fresh objects 200 times under the checked oracle, whose
// LeakSanitizer leg turns a leak into a non-zero exit.
//
// THE ORDER. The class's `CompareTo(other: C)` is `other.V - this.V`, so it
// ranks the LARGER `V` FIRST: the elements 0, 2, 1 come out `210`, and the
// MINIMUM by that order is the element with the LARGEST `V` (2).

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// THE ISSUE'S OWN CLASS, VERBATIM: the `int` overload comes FIRST and
// always returns 0; the `C` overload REVERSES the value order
// (`other.V - this.V`, so `a.CompareTo(b)` is positive exactly when
// `a < b`).
const char* kClass =
    "module P;\n"
    "class C: IComparable<C>\n"
    "  public V: int;\n"
    "  public constructor(v: int) this.V := v; end constructor;\n"
    "  public method CompareTo(other: int): int => 0;\n"
    "  public method CompareTo(other: C): int => other.V - this.V;\n"
    "end C;\n";

// THE ISSUE'S OWN PROGRAM, VERBATIM (the element sequence 0, 2, 1), plus
// the 200× repetition the oracle rule asks for.
const char* kFill =
    "    using var c0 := new C(0);\n"
    "    using var c1 := new C(2);\n"
    "    using var c2 := new C(1);\n"
    "    using var a := new Array<C>(3, c0);\n"
    "    a[0] := c0; a[1] := c1; a[2] := c2;\n";

// The order the class's own `CompareTo` defines: 2, 1, 0.
const char* kByCompareTo = "210\n";
// The `Sorted()` copy and the receiver, on ONE line: the copy is ordered
// (`210`), the receiver is not (stdlib §4.4: "the past-participle form
// (`Reversed`, `Sorted`) leaves the receiver unchanged" — `021`).
const char* kSortedCopy = "210 021\n";
// The MINIMUM by that order — the element with the LARGEST `V`.
const char* kMinimum = "2\n";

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

// ── THE ISSUE'S OWN REPRO ────────────────────────────────────────────────────
// stdlib §4.4: `Array<T>.Sort()` — "for a concrete element type the
// natural-order comparer is that type's own `CompareTo`" — and §2.8: that
// member's sign fixes the order. This class's `CompareTo` reverses the value
// order, so the elements 0, 2, 1 come out `210`.
//
// MEASURED on the base: the compile ABORTED ("IR verification failed
// (malformed IR emitted)").
BEZEL_TEST(class_comparator_compareto_overload_9974,
           class_sort_calls_the_overload_taking_the_class) {
    auto r = runAot(std::string(kClass) +
                    "public class Program\n"
                    "  public static method Main(): int\n" +
                    std::string(kFill) +
                    "    for var i in 0..<200 do a.Sort(); end for;\n"
                    "    Console.WriteLine(a[0].V.ToString() + a[1].V.ToString() + "
                    "a[2].V.ToString());\n"
                    "    return 0;\n"
                    "  end Main;\n"
                    "end Program;\n");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string(kByCompareTo));
}

// The `Sorted()` TWIN: the copy form of the same stdlib §4.4 member. It must
// impose the SAME order (the two arms share ONE comparator) and must leave
// the RECEIVER unchanged.
BEZEL_TEST(class_comparator_compareto_overload_9974,
           class_sorted_copy_calls_the_overload_taking_the_class) {
    auto r = runAot(std::string(kClass) +
                    "public class Program\n"
                    "  public static method Main(): int\n" +
                    std::string(kFill) +
                    "    using var s := a.Sorted();\n"
                    "    Console.WriteLine(s[0].V.ToString() + s[1].V.ToString() + "
                    "s[2].V.ToString() + \" \" + a[0].V.ToString() + "
                    "a[1].V.ToString() + a[2].V.ToString());\n"
                    "    return 0;\n"
                    "  end Main;\n"
                    "end Program;\n");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string(kSortedCopy));
}

// stdlib §5.1: the no-selector `Min()` is declared under the SAME
// `where T: IComparable<T>` constraint, so it orders by the element's own
// `CompareTo` too — and the class arm that picks the member is a DIFFERENT
// call site from the comparator thunk's.
//
// MEASURED on the base: the compile ABORTED (the `int` overload's
// `int CompareTo(ptr, i32)` ABI against the element POINTER).
BEZEL_TEST(class_comparator_compareto_overload_9974,
           class_min_calls_the_overload_taking_the_class) {
    auto r = runAot(std::string(kClass) +
                    "public class Program\n"
                    "  public static method Main(): int\n" +
                    std::string(kFill) +
                    "    var last := 0;\n"
                    "    for var i in 0..<200 do var m := a.Min(); last := m.V; "
                    "end for;\n"
                    "    Console.WriteLine(last.ToString());\n"
                    "    return 0;\n"
                    "  end Main;\n"
                    "end Program;\n");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string(kMinimum));
}

// stdlib §2.2: `Math.Min<T>(a: T, b: T): T where T: IComparable<T>` — the
// THIRD call site of the same decision (the class arm of the builtin class
// call), which picks the member itself.
//
// MEASURED on the base: the compile ABORTED.
BEZEL_TEST(class_comparator_compareto_overload_9974,
           math_min_calls_the_overload_taking_the_class) {
    auto r = runAot(std::string(kClass) +
                    "public class Program\n"
                    "  public static method Main(): int\n" +
                    std::string(kFill) +
                    "    var last := 0;\n"
                    "    for var i in 0..<200 do var m := Math.Min(c0, c1); "
                    "last := m.V; end for;\n"
                    "    Console.WriteLine(last.ToString());\n"
                    "    return 0;\n"
                    "  end Main;\n"
                    "end Program;\n");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string(kMinimum));
}

// THE LEAK BOUNDARY CONTROL. The comparison mints a fresh element set 200
// times, so a leaked element or array is far above the sanitizer's noise.
// The checked oracle arms LeakSanitizer BY CONSTRUCTION, so a leak is a
// non-zero exit (and a SUMMARY line).
//
// MEASURED on the base: the program never ran — the compile aborted.
BEZEL_TEST(class_comparator_compareto_overload_9974,
           class_sort_leaks_nothing) {
    auto r = runAotChecked(std::string(kClass) +
                           "public class Program\n"
                           "  public static method Main(): int\n"
                           "    var acc := 0;\n"
                           "    for var i in 0..<200 do\n"
                           "      using var c0 := new C(0);\n"
                           "      using var c1 := new C(2);\n"
                           "      using var c2 := new C(1);\n"
                           "      using var a := new Array<C>(3, c0);\n"
                           "      a[0] := c0; a[1] := c1; a[2] := c2;\n"
                           "      a.Sort();\n"
                           "      acc := acc + a[0].V;\n"
                           "    end;\n"
                           "    Console.WriteLine(acc.ToString());\n"
                           "    return 0;\n"
                           "  end Main;\n"
                           "end Program;\n");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "400\n");
    assertNoLeak(r);
}
