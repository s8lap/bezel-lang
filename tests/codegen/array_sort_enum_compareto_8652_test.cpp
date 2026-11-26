// Regression tests for issue #8652 — `Array<T>.Sort()` / `Array<T>.Sorted()`
// over an ENUM element that declares `CompareTo`.
//
// WHAT THE DOCUMENTS REQUIRE.
//
//   * spec §10.5 *Ordering* (v0.360): "An enum has no intrinsic ordering. […]
//     An enum that wants an order states it: at the use, by comparing the
//     underlying values explicitly (`int(a) < int(b)`); on the type, by
//     declaring the four-operator group, whose bodies are the order; or, for
//     interface-constrained generics such as `Sort` and `OrderBy`, by
//     implementing `IComparable<E>` as above." — so an enum that implements
//     `IComparable<E>` and declares the member (spec §10.4's
//     `enum Priority: IComparable<Priority>` example) is ordered by THAT
//     member wherever an `IComparable<T>` order is required.
//   * stdlib §4.4 declares, on `Array<T>`:
//         public method Sort() where T: IComparable<T>;                  // in place
//         public method Sorted(): owned Array<T> where T: IComparable<T>; // fresh copy
//     and states of the parameterless natural-order form: "for a concrete
//     element type the natural-order comparer is that type's own `CompareTo`
//     (for example `int.CompareTo`)".
//   * stdlib §2.8 declares `IComparable<T>`, which gives that member its
//     meaning: "`a.CompareTo(b)` returns a
//     negative number if `a < b`, zero if equal, a positive number if
//     `a > b`" — so a type whose `CompareTo` ranks the LARGER ordinal first
//     is naturally ranked larger-first.
//
// THE DEFECT. The comparator selection in `Array<T>.Sort()` / `Array<T>.Sorted()`
// had no arm for an ENUM: the class arm requires `TypeDeclKind::Class`, the
// interface arm requires an interface, the record arm requires
// `TypeDeclKind::Record` (#8584), the `string` arm needs a `ptrTy()` element
// — and an enum is a Named VALUE type whose representation IS its underlying
// integer (§10.3, CG24/CG30), so none of them matched and the order fell
// through to the `bz$intcmp` fallback, which loads an i32 out of the element
// SLOT. For an enum that slot IS the ORDINAL, so the elements were ranked by
// their ORDINAL and the enum's `CompareTo` was never called.
//
// MEASURED on the base (`r30-c1` = 44419fd18): the issue's own repro below
// printed `012` — the ORDINAL order — where §4.4 requires `210`, the order
// the enum's `CompareTo` defines.
//
// WHY THE ORACLE IS stdout AND NOT AN EXIT CODE. The subject is the ORDER of
// the elements; a wrong order and the right order both exit 0. Each row
// PRINTS the post-sort sequence.
//
// WHY `runAotChecked` AND NOT `runAot`. The checked oracle compiles the
// generated code with AddressSanitizer, so the dispatch's ABI (an enum's
// `CompareTo` takes the enum VALUE as `this` — CG30 / §10.3 — and its one
// operand BY VALUE) is checked by the sanitizer, not merely observed through
// the printed order.
//
// WHY EVERY ROW LOOPS 200 TIMES. The sort is repeated 200× inside the
// program, so the comparator runs hundreds of times and a leak or a
// use-after-free in the dispatch is not a one-shot accident the sanitizer can
// miss (CLAUDE.md, *Test and oracle rules*: "one-shot leak repros (loop
// 50–500×)"), and the row asserts LeakSanitizer counted nothing.
//
// THE ONE CONTROL. The last row's enum declares a `CompareTo` that orders
// ASCENDING, so the order its `CompareTo` defines is the ORDINAL order: the
// row is green on the BASE as well as on the tip. It is the suite's named
// boundary control — it goes RED under a wrong fix that swapped the two
// operands of the dispatch (a fix that ranked `b` before `a` would reverse
// this row's order). Every other row here is red on the base.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

// The issue's own enum, VERBATIM from #8652's repro (the coordinator's
// `probes8652/p.bzl`): an enum whose `CompareTo` REVERSES the ordinal order
// — `CompareTo` says "this is GREATER than other" exactly when this ordinal
// is SMALLER. So the order §4.4 requires is the DESCENDING-ordinal order
// `210`, and the pre-fix fallback's ordinal order `012` disagrees with it.
const char* kPrio =
    "module M;\n"
    "enum Prio: IComparable<Prio>\n"
    "  Low, Medium, High;\n"
    "\n"
    "  public method CompareTo(other: Prio): int =>\n"
    "    (if int(this) < int(other) then 1\n"
    "     elif int(this) > int(other) then -1\n"
    "     else 0);\n"
    "end Prio;\n";

// The issue's own element sequence: Low (ordinal 0), High (ordinal 2),
// Medium (ordinal 1) — the receiver's order is `021`, the ORDINAL order is
// `012`, and the order the enum's `CompareTo` defines is `210`.
const char* kPrioFill =
    "    using var a := new Array<Prio>(3, Prio.Low);\n"
    "    a[0] := Prio.Low; a[1] := Prio.High; a[2] := Prio.Medium;\n";

// The order §4.4 requires (the enum's own `CompareTo`): High, Medium, Low.
const char* kPrioByCompareTo = "210\n";
// The order the pre-fix `bz$intcmp` fallback produced (the ORDINAL): Low,
// Medium, High.
const char* kPrioByOrdinal = "012\n";
// The order the RECEIVER keeps after `Sorted()` (stdlib §4.4: "the
// past-participle form (`Reversed`, `Sorted`) leaves the receiver unchanged").
const char* kPrioReceiver = "021\n";

// The 200× loop, so the comparator is exercised hundreds of times under the
// sanitizer (a one-shot sort can hide a wrong ABI).
const char* kLoop200 = "    for var i in 0..<200 do a.Sort(); end for;\n";

// Print the three elements' ORDINALS on one line.
const char* kPrintElems =
    "    Console.WriteLine(int(a[0]).ToString() + int(a[1]).ToString() + "
    "int(a[2]).ToString());\n";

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
// normally with the program's own exit code and the exact expected output,
// and neither AddressSanitizer nor the runtime's §28.9 over-release check
// fired.
void didNotCrash(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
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

void expectClean(const JitResult& r, int exitCode, const std::string& out) {
    didNotCrash(r, exitCode, out);
    assertNoLeak(r);
}

}  // namespace

// ── THE ISSUE'S OWN REPRO ────────────────────────────────────────────────────
// spec §10.5 *Ordering* + stdlib §4.4: an enum that implements
// `IComparable<E>` is ranked by the `CompareTo` it declares. This enum's
// `CompareTo` reverses the ordinal order, so the elements come out
// `210`. The pre-fix fallback ranked them by the ORDINAL and printed `012`.
BEZEL_TEST(array_sort_enum_compareto_8652, enum_sort_orders_by_compare_to) {
    const JitResult r = runAotChecked(
        std::string(kPrio) +
        "public class Program\n"
        "  public static method Main(): int\n" +
        kPrioFill + kLoop200 + kPrintElems +
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    expectClean(r, 0, std::string(kPrioByCompareTo));
}

// The `Sorted()` TWIN: the copy form of the same stdlib §4.4 member. It must
// impose the SAME order (the two arms share ONE comparator) and must leave
// the RECEIVER unchanged (stdlib §4.4: "the past-participle form (`Reversed`,
// `Sorted`) leaves the receiver unchanged").
BEZEL_TEST(array_sort_enum_compareto_8652,
           enum_sorted_copy_form_orders_by_compare_to) {
    const JitResult r = runAotChecked(
        std::string(kPrio) +
        "public class Program\n"
        "  public static method Main(): int\n" +
        kPrioFill +
        "    for var i in 0..<200 do using var s0 := a.Sorted(); end for;\n"
        "    using var s := a.Sorted();\n"
        "    Console.WriteLine(int(s[0]).ToString() + int(s[1]).ToString() + "
        "int(s[2]).ToString());\n" +
        kPrintElems +
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    expectClean(r, 0, std::string(kPrioByCompareTo) + kPrioReceiver);
}

// The STATIC form `Array.Sort(a)` (fix #3345's spelling: the static-call form
// re-binds the receiver to `args[0]`, so it lowers through the same arm). An
// enum element must be ranked by its `CompareTo` here too.
//
// The array is built with `new Array<Prio>()` + `Add` (the house idiom of the
// #1195 / #8584 rows) rather than an array LITERAL: the static-call form
// SKIPS the array-literal temporary's cleanup (the
// `freeUnboundOwnedBorrowingArrayTemp` path is gated on a receiver the static
// form never produces), so an array LITERAL leaks its backing buffer under
// the sanitizer. That leak is a PRE-EXISTING, SEPARATE defect — it reproduces
// with an `int` element, whose comparator path this fix does not touch — and
// it is filed separately; this row uses the leak-free spelling so that the
// row pins the ORDER and nothing else.
BEZEL_TEST(array_sort_enum_compareto_8652,
           enum_static_array_sort_orders_by_compare_to) {
    const JitResult r = runAotChecked(
        std::string(kPrio) +
        "public class Program\n"
        "  public static method Main(): int\n"
        "    using var a := new Array<Prio>();\n"
        "    a.Add(Prio.Low); a.Add(Prio.High); a.Add(Prio.Medium);\n"
        "    for var i in 0..<200 do Array.Sort(a); end for;\n" +
        kPrintElems +
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    expectClean(r, 0, std::string(kPrioByCompareTo));
}

// An enum with an EXPLICIT underlying type (`byte`). §10.3: an enum's
// representation is its underlying integer, at THAT width — so the element
// slot is ONE byte here, and the pre-fix `bz$intcmp` fallback (an i32 LOAD
// out of the element SLOT) read THREE BYTES PAST the element: the order it
// produced was not even the ordinal order, it was whatever the neighbouring
// bytes happened to say.
//
// MEASURED on the base: this program printed `120` — neither the ordinal
// order (`012`) nor the order the enum's `CompareTo` defines (`210`) — and
// under the checked oracle the out-of-bounds read is an ASan report. The row
// pins the WIDTH as well as the order: the enum's own `CompareTo` is called
// with the enum's own value.
BEZEL_TEST(array_sort_enum_compareto_8652,
           enum_byte_underlying_type_orders_by_compare_to) {
    const char* kByte =
        "module M;\n"
        "enum Prio: byte, IComparable<Prio>\n"
        "  Low, Medium, High;\n"
        "\n"
        "  public method CompareTo(other: Prio): int =>\n"
        "    (if int(this) < int(other) then 1\n"
        "     elif int(this) > int(other) then -1\n"
        "     else 0);\n"
        "end Prio;\n";
    const JitResult r = runAotChecked(
        std::string(kByte) +
        "public class Program\n"
        "  public static method Main(): int\n" +
        kPrioFill + kLoop200 + kPrintElems +
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    expectClean(r, 0, std::string(kPrioByCompareTo));
}

// ── THE CONTROL (green on the BASE as well as on the tip) ───────────────────
// The SAME shape — an enum that implements `IComparable<E>` and declares the
// member — whose `CompareTo` orders ASCENDING, so the order it defines IS
// the ordinal order. The row is green on the base (the pre-fix fallback
// ranked by the ordinal, which here agrees with `CompareTo`) and on the tip.
//
// It is the suite's named boundary control: it goes RED under a wrong fix
// that swapped the dispatch's two operands (a fix that ranked `b` before `a`
// would print `210` here, where both arms print `012`). It pins the SHAPE
// — the enum's `CompareTo` is called at all — independently of the ORDER it
// defines.
BEZEL_TEST(array_sort_enum_compareto_8652,
           enum_ascending_compare_to_control_keeps_ordinal_order) {
    const char* kAsc =
        "module M;\n"
        "enum Prio: IComparable<Prio>\n"
        "  Low, Medium, High;\n"
        "\n"
        "  public method CompareTo(other: Prio): int =>\n"
        "    (if int(this) < int(other) then -1\n"
        "     elif int(this) > int(other) then 1\n"
        "     else 0);\n"
        "end Prio;\n";
    const JitResult r = runAotChecked(
        std::string(kAsc) +
        "public class Program\n"
        "  public static method Main(): int\n" +
        kPrioFill + kLoop200 + kPrintElems +
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    expectClean(r, 0, std::string(kPrioByOrdinal));
}
