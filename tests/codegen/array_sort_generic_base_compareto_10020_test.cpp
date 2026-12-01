// Regression tests for issue #10020 — `Array<T>.Sort()` / `Array<T>.Sorted()`
// REFUSE an element class that reaches `IComparable<T>` through a GENERIC
// base, while `Array<T>.Min()` / `Max()` — the sibling members of the SAME
// `where T: IComparable<T>` block — ACCEPT the very same element type.
//
// WHAT THE DOCUMENTS REQUIRE.
//
//   * spec §14.2 "Constraints" *Interface conformance* rule 1 (v0.361): "T is
//     a class that lists `I` (or any interface extending `I`) in its
//     inheritance clause, **that inherits from a class which conforms to `I`**,
//     or that conforms implicitly … Implementation may be direct (the class
//     declares the matching members), **inherited (a base class declares
//     them)**". ⇒ `class B2<T>: IComparable<T>` CONFORMS to
//     `IComparable<B2<Item2>>`, and `class Item2: B2<Item2>` conforms through
//     it.
//   * spec §14.1 "Generic declarations" *Instantiation and its site*: "An
//     instantiation of a generic declaration is the constructed type or
//     constructed member obtained by substituting type arguments for its type
//     parameters" ⇒ the `CompareTo` that orders `Item2` is the one
//     MONOMORPHIZED at `B2<Item2>` — `B2<Item2>.CompareTo(other: Item2)` —
//     NOT the erased template `B2<T>.CompareTo(other: T)`.
//   * stdlib §4.4 declares, on `Array<T>`:
//         public method Sort() where T: IComparable<T>;                  // in place
//         public method Sorted(): owned Array<T> where T: IComparable<T>; // fresh copy
//     and stdlib §5.1 declares `Min()` / `Max()` under the SAME constraint —
//     so the two gates must agree on the element types they admit.
//
// THE DEFECT (TWO HALVES, and BOTH are needed for the issue's repro to WORK).
//
//   1. sema — the §4.4 `Sort()` / `Sorted()` gate (`isComparableElem` in
//      `src/sema/ExprTypecheck_Calls.cpp`) carried its OWN chain: it scanned
//      the element class's OWN `baseTypeRefs` for an `IComparable` entry (plus
//      a name-only `declaresBuiltinInterface` fallback for the imported case)
//      and never consulted the base CLOSURE. §14.2 rule 1's third clause —
//      "that inherits from a class which conforms to `I`" — was therefore
//      never read, and the element was REFUSED.
//
//      MEASURED on the base (r30-c1 = 5b1362e98), the issue's repro verbatim:
//          p_genbase_ok.bzl:12:5: Array<Item2>.Sort() requires T: IComparable<T>
//          (spec §14.2, stdlib §4.4, v0.355); Item2 does not implement
//          IComparable<Item2>. Use Sort(comparer: (Item2, Item2) -> int)
//          instead.
//      and `Array<Item2>.Sorted()` failed identically, while
//      `Array<Item2>.Min()` — the SAME element type, read through the ONE
//      §14.2 decision the §5.1 path uses — compiled and ran.
//
//   2. codegen — with sema admitting the shape, the §4.4 comparator thunk
//      called the ERASED TEMPLATE, whose `T`-typed parameter lowers to the
//      i32 placeholder, so the call passed the ELEMENT POINTER where an
//      `i32` was expected:
//          Call parameter type does not match function signature!
//            %3 = load ptr, ptr %1, align 8
//           i32  %4 = call i32 @"bz$M.B2$CompareTo"(ptr %2, ptr %3)
//          bezelc: codegen error: IR verification failed (malformed IR
//          emitted)
//      — a COMPILER ABORT, which this project treats as strictly worse than
//      a located diagnostic. §14.1 makes the MONOMORPHIZED member the
//      authority, and #8272's collection path already monomorphized it for
//      `Min()` / `Max()`; the §4.4 thunk could not reach it.
//
// WHY THE ORACLE IS stdout AND NOT "IT COMPILED". A refusal and an abort are
// both "the program did not run", so a row that only asserted "no diagnostic"
// could not tell the fix from a lucky one. Every row PRINTS the post-sort
// sequence, and the ordering rows print a sequence the element's own
// `CompareTo` decides — so a fix that swapped the two operands of the
// dispatch, or that ordered by the ERASED template, prints a DIFFERENT
// sequence and fails.
//
// WHY EVERY ORDERING ROW LOOPS 200 TIMES. The sort is repeated 200× inside
// the program, so the comparator runs hundreds of times and a leak or a
// use-after-free in the dispatch is not a one-shot accident the sanitizer can
// miss (CLAUDE.md, *Test and oracle rules*: "one-shot leak repros (loop
// 50–500×)"), and the ASan leg asserts LeakSanitizer counted nothing.
//
// THE CONTROLS. The last rows pin the shapes this fix must NOT admit: a
// class with no `CompareTo` at all, and a class that reaches `IComparable`
// only at OTHER type arguments (`class Item3: B2<int>` — §14.1's
// substitution does not carry `IComparable<Item3>`). Both keep the
// BYTE-IDENTICAL diagnostic the gate has always produced.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// The issue's own shape, VERBATIM from #10020's repro: a GENERIC base
// `B2<T>: IComparable<T>` whose `CompareTo(other: T)` is NON-VIRTUAL, and an
// element class that reaches `IComparable<Item2>` through `B2<Item2>`
// (spec §14.2 rule 1's inherited implementation).
//
// Its `CompareTo` returns a CONSTANT, so the ordering it induces is "all
// elements are equal" — the sort keeps the FIRST element. The row is about
// the CALL: on the base the call was REFUSED (and, once sema admitted it, the
// compiler ABORTED on the malformed IR).
const char* kIssueDecls =
    "module M;\n"
    "class B2<T>: IComparable<T>\n"
    "  public method CompareTo(other: T): int => 0;\n"
    "end B2;\n"
    "class Item2: B2<Item2>\n"
    "  public A: int;\n"
    "  public constructor(a: int) A := a; end;\n"
    "end Item2;\n";

// The SAME shape, with the base's `CompareTo` PASSING its argument on to a
// virtual helper the derived class implements — so the ordering READS the
// argument's own data (`A - other.A`).
//
// This is the VALUE oracle: the ordering now depends on the ARGUMENT the fix
// passes, so a fix that swapped the two operands (or passed the wrong one)
// would select the other element and print the other numbers. `A` is an
// `int` field, so the element's LAYOUT is the same at every instantiation
// and the row isolates the ARGUMENT from the layout.
//
// The helper is `virtual` on purpose: the base's `CompareTo` is still the
// NON-VIRTUAL witness the issue is about, and the helper is what lets the
// base's body reach the derived class's data at all — the base's own type
// parameter is unconstrained, so `other.A` is not nameable there.
const char* kReadingDecls =
    "module M;\n"
    "class B2<T>: IComparable<T>\n"
    "  public virtual method Cmp(other: T): int => 0;\n"
    "  public method CompareTo(other: T): int => Cmp(other);\n"
    "end B2;\n"
    "class Item2: B2<Item2>\n"
    "  public A: int;\n"
    "  public constructor(a: int) A := a; end;\n"
    "  public override method Cmp(other: Item2): int => A - other.A;\n"
    "end Item2;\n";

// CONTROL: a class with NO `CompareTo` at all — the refusal this gate owns
// is real and must stay (the issue's own CONTROL paragraph).
const char* kPlainDecls =
    "module M;\n"
    "class Plain\n"
    "  public A: int;\n"
    "  public constructor(a: int) A := a; end;\n"
    "end Plain;\n";

// CONTROL: a class that reaches `IComparable` only at OTHER type arguments —
// `B2<int>` declares `IComparable<int>`, so `Item3` implements
// `IComparable<int>` and NOT `IComparable<Item3>` (§14.1's substitution).
// The self-recurrence of `where T: IComparable<T>` is not satisfied, so the
// element is NOT comparable by its own identity and must stay refused.
const char* kWrongArgDecls =
    "module M;\n"
    "class B2<T>: IComparable<T>\n"
    "  public method CompareTo(other: T): int => 0;\n"
    "end B2;\n"
    "class Item3: B2<int>\n"
    "  public A: int;\n"
    "  public constructor(a: int) A := a; end;\n"
    "end Item3;\n";

// The 200× loop, so the comparator is exercised hundreds of times under the
// sanitizer (a one-shot sort can hide a wrong ABI).
const char* kLoop200 = "    for var i in 0..<200 do a.Sort(); end for;\n";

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

// The program ran to completion: it compiled, it exited normally with the
// program's own exit code and the EXACT expected output, and neither
// AddressSanitizer nor the runtime's §28.9 over-release check fired.
void didNotCrash(const JitResult& r, int exitCode, const std::string& out) {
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

// A refusal, with the diagnostic TEXT the gate has always produced — the
// substituted receiver, the constraint, the structural reason and the
// remedy (spec §14.2 / stdlib §4.4, the #2790/#3329 diagnostic contract).
bool rejectsWith(const std::string& program, const std::string& needle) {
    auto r = runAot(program);
    if (r.ran || !r.diagnostics.hasErrors()) return false;
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.message.find(needle) != std::string::npos) return true;
    return false;
}

// `decls` are the module-level type declarations; `body` is Main's body.
std::string prog(const std::string& decls, const std::string& body) {
    return decls +
           "class C public static method Main(): int " + body +
           " return 0; end Main; end C;\n";
}

}  // namespace

// ===========================================================================
// ROW 1 — THE ISSUE'S OWN REPRO, with the sort repeated 200×.
//
// The elements are 3 and 1 and the base's `CompareTo` returns a constant, so
// the ordering is "all equal" and the sort keeps the FIRST element (3).
//
// Base: the program is REFUSED ("Item2 does not implement
// IComparable<Item2>"). Fixed: "3".
// ===========================================================================
BEZEL_TEST(array_sort_generic_base_compareto_10020,
           the_issue_repro_the_generic_base_shape_sorts) {
    auto r = runAot(prog(kIssueDecls,
        "    var a: Array<Item2> := [new Item2(3), new Item2(1)];\n" +
        std::string(kLoop200) +
        "    Console.WriteLine(a[0].A.ToString());\n"));
    didNotCrash(r, 0, "3\n");
    assertNoLeak(r);
}

// ===========================================================================
// ROW 2 — THE SAME SHAPE with a base `CompareTo` that READS its argument
// (`A - other.A`). The ordering is now the element's own value, so the
// printed numbers depend on the ARGUMENT the ordering call passes: a fix
// that swapped the operands would print the other sequence.
//
// Base: REFUSED. Fixed: "1" / "2" / "3".
// ===========================================================================
BEZEL_TEST(array_sort_generic_base_compareto_10020,
           the_ordering_reads_the_compared_element) {
    auto r = runAot(prog(kReadingDecls,
        "    var a: Array<Item2> := [new Item2(3), new Item2(1), "
        "new Item2(2)];\n" +
        std::string(kLoop200) +
        "    Console.WriteLine(a[0].A.ToString());\n"
        "    Console.WriteLine(a[1].A.ToString());\n"
        "    Console.WriteLine(a[2].A.ToString());\n"));
    didNotCrash(r, 0, "1\n2\n3\n");
    assertNoLeak(r);
}

// ===========================================================================
// ROW 3 — THE COPY FORM (`Sorted()`), which stdlib §4.4 constrains with the
// SAME `where T: IComparable<T>` and which the base refused identically.
// The past-participle form leaves the RECEIVER unchanged, so the row prints
// the COPY's sequence.
//
// Base: REFUSED. Fixed: "1" / "2" / "3".
// ===========================================================================
BEZEL_TEST(array_sort_generic_base_compareto_10020,
           the_copy_form_sorted_orders_the_same_way) {
    auto r = runAot(prog(kReadingDecls,
        "    var a: Array<Item2> := [new Item2(3), new Item2(1), "
        "new Item2(2)];\n"
        "    var s := a.Sorted();\n"
        "    Console.WriteLine(s[0].A.ToString());\n"
        "    Console.WriteLine(s[1].A.ToString());\n"
        "    Console.WriteLine(s[2].A.ToString());\n"));
    didNotCrash(r, 0, "1\n2\n3\n");
    assertNoLeak(r);
}

// ===========================================================================
// ROW 4 — THE ASAN LEG of row 1: the same program compiled with
// AddressSanitizer, so the dispatch's ABI (the inherited `CompareTo` takes
// the element POINTER, and the erased template's `i32` placeholder would
// have been the wrong shape) is checked by the sanitizer and not merely
// observed through the printed order.
//
// Base: REFUSED. Fixed: "3", and LeakSanitizer counts nothing.
// ===========================================================================
BEZEL_TEST(array_sort_generic_base_compareto_10020,
           the_asan_leg_finds_no_leak) {
    auto r = runAotChecked(prog(kIssueDecls,
        "    var a: Array<Item2> := [new Item2(3), new Item2(1)];\n" +
        std::string(kLoop200) +
        "    Console.WriteLine(a[0].A.ToString());\n"));
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    didNotCrash(r, 0, "3\n");
    assertNoLeak(r);
}

// ===========================================================================
// ROW 5 — CONTROL: the class with NO `CompareTo` at all is still REFUSED,
// with the byte-identical diagnostic (the issue's own CONTROL paragraph).
//
// Base and fixed: REFUSED, same text.
// ===========================================================================
BEZEL_TEST(array_sort_generic_base_compareto_10020,
           control_a_plain_class_is_still_refused) {
    BEZEL_EXPECT_TRUE(rejectsWith(
        prog(kPlainDecls,
             "    var a: Array<Plain> := [new Plain(3), new Plain(1)];\n"
             "    a.Sort();\n"),
        "Array<Plain>.Sort() requires T: IComparable<T> "
        "(spec §14.2, stdlib §4.4, v0.355); Plain does not implement "
        "IComparable<Plain>"));
}

// ===========================================================================
// ROW 6 — CONTROL: a class that reaches `IComparable` only at OTHER type
// arguments (`class Item3: B2<int>`) is still REFUSED — §14.1's
// substitution does not carry `IComparable<Item3>`, so the self-recurrence
// of `where T: IComparable<T>` is not satisfied.
//
// Base and fixed: REFUSED, same text.
// ===========================================================================
BEZEL_TEST(array_sort_generic_base_compareto_10020,
           control_a_generic_base_at_other_type_arguments_is_still_refused) {
    BEZEL_EXPECT_TRUE(rejectsWith(
        prog(kWrongArgDecls,
             "    var a: Array<Item3> := [new Item3(3), new Item3(1)];\n"
             "    a.Sort();\n"),
        "Array<Item3>.Sort() requires T: IComparable<T> "
        "(spec §14.2, stdlib §4.4, v0.355); Item3 does not implement "
        "IComparable<Item3>"));
}

// ===========================================================================
// ROW 7 — THE DIRECT-IMPLEMENTATION CONTROL (`class Box: IComparable<Box>`)
// is NOT a row here: the house rule is at most TWO gtest boundary controls
// per suite, and that shape is already pinned — byte-identically — by
// `array_sort_constraint_gate_2790`'s `control_comparable_class_still_sorts`
// and by `array_sort_generic_class_elem_3530`. It is banked as the
// spec-decided corpus candidate `l4_4_1912` instead, beside the two ADMITTING
// twins `l4_4_1910` (the in-place `Sort()`) and `l4_4_1911` (the copy-form
// `Sorted()`) — the newly-admitted shapes a gtest row cannot carry, because
// they are green on the base.
