// Regression tests for issue #10805 — a `for` over an `IOwningCollection<T>`-
// typed local hit codegen's "not yet implemented: codegen for this for
// statement".
//
// THE DEFECT.
//
// §29.2 states the rule the shape needs:
//
//   "When `source` is typed as `IEnumerable<T>` (or implements `IEnumerable<T>`
//   through inheritance), the desugaring is: ..."
//
// stdlib §4.2 declares
//
//   public interface IOwningCollection<T>: IReadOnlyCollection<T>, IDisposable
//     where T: class
//     ...
//
// and §4.1 declares `IReadOnlyCollection<out T>: IEnumerable<T>` — so
// `IOwningCollection<T>` DOES implement `IEnumerable<T>` through inheritance,
// and the §29.2 desugaring applies to it. Its runtime value is the same
// ERASED BACKING the borrowing family carries (the `bz_array_t*` /
// `bz_llist_t*` / `bz_dict_t*` of the backing collection), which is exactly
// what the borrowing family's for-in lowering already reads.
//
// But the §29.2 builtin for-in FAMILY GATE — `common::isBuiltinForInEnumerableHead`,
// the authority table `Emitter::classifyBuiltinForInSource` reads — listed
// only the two iterator-format heads (`IEnumerable<T>` /
// `IOwningEnumerable<T>`) and the four BORROWING collection heads of stdlib
// §4.1 (`IReadOnlyCollection<T>` / `IReadOnlyList<T>` / `ICollection<T>` /
// `IList<T>`).
//
// The OWNING collection family — stdlib §4.2's `IOwningCollection<T>` and
// `IOwningList<T>` — was missing, so a source at either head fell through
// every `for`-handler to the generic refusal:
//
//   "not yet implemented: codegen for this for statement"
//
// MEASURED on the base (r30-c1 @ abeb33b5e), `bezelc` (no sanitizer needed —
// the program does not even compile):
//
//   `for var x in c do t := t + x.V; end for;`
//     with `var c: IOwningCollection<Item> := l;`
//     -> "pFc2.bzl:1:257: not yet implemented: codegen for this for statement"
//
// (The finding is the rev-fx-10789 review's side finding #1, filed as #10805.)
//
// THE FIX.
//
// The one-line root cause: the owning collection family joins the borrowing
// one in `kBuiltinForInEnumerableHeads` (src/common/BuiltinRegistry.cpp). The
// protocol is NOT changed — `IOwningCollection<T>` takes the SAME array-backed
// protocol `IReadOnlyCollection<T>` takes, because its runtime value is the
// same erased backing and its iteration is the BORROWING one (stdlib §4.2
// inherits `IEnumerable<T>`'s `Current: T` — a borrow, stdlib §4.12 — NOT
// `IOwningEnumerable<T>`'s owning `TakeCurrent(): owned T`, stdlib §4.13).
// §29.2 says the same: "The choice is made by the static type of `source` ...
// default iteration is borrowing."
//
// WHAT THE ITERATION VARIABLE IS. §29.2's `IEnumerable<T>` path binds
// `var x := __enumerator.Current;` — and stdlib §4.12 says `IEnumerator<T>`'s
// `Current` "is non-destructive — it returns a borrow of the most-recently-
// yielded value, which the enumerator continues to own". So `x` is a BORROW
// of the element: the collection keeps owning it, and the element is released
// exactly ONCE, by the collection's own disposal (§28.2, §28.3) — never by
// the loop. ROW 6 pins that count exactly (400 elements created, 400
// destructions, 200 iterations, under ASan + LSan).
//
// ORACLE. `runAotChecked` — the checked AOT path with the
// AddressSanitizer/LSan pass over the GENERATED module. `runAot` CANNOT be
// the oracle for the release-count row: it does not set
// `opts.sanitizeAddress`, so a leak would go unreported and the row would be
// green on the base — pinning nothing (tests/README.md, "runAot does NOT
// leak-check"). The rows LOOP (200 iterations inside the program), so a
// per-iteration leak cannot hide under the sanitizer's noise.
//
// RED ON THE BASE. Every row below is RED on the base: the program does not
// compile there (the refusal above), so `r.ran` is false. The rows are not
// "controls" — the borrowing-family twin (`IReadOnlyCollection<T>`, which
// already worked) is a CORPUS candidate, not a gtest row; see the handback.
//
// The §4.2 constraint is NOT relaxed by this fix: `IOwningCollection<T>` has
// `where T: class`, so a `string` or `int` element is refused at the type
// argument (stdlib §4.2 / §14.4). The `string` / `int` shapes are corpus
// candidates (they are green on the base — the refusal is the constraint's
// decision, not this fix's).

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
    const unsigned long long leakedAllocations = sawSummary ? leakedAllocs : 0ull;
    const unsigned long long leakedByteCount = sawSummary ? leakedBytes : 0ull;
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocations
                  << " allocation(s) / " << leakedByteCount
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(leakedAllocations, 0ull);
    BEZEL_EXPECT_EQ(leakedByteCount, 0ull);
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

// ROW 1's program — THE ISSUE'S LITERAL REPRO, verbatim (rev-fx-10789's
// probe pFc2.bzl): an `OwningLinkedList<Item>` (stdlib §4.7) viewed through
// its declared `IOwningCollection<Item>` conformance (stdlib §4.2), iterated
// with `for`.
//
// The expected value is 3 — the element's `V`.
const char* kLiteralRepro =
    "module M; "
    "class Item public V: int; public constructor(v: int) V := v; "
    "end constructor; end Item; "
    "class Main "
    "  public static method Main(): int "
    "    using var l := new OwningLinkedList<Item>(); "
    "    l.Add(new Item(3)); "
    "    var c: IOwningCollection<Item> := l; "
    "    var t := 0; "
    "    for var x in c do t := t + x.V; end for; "
    "    Console.WriteLine($\"t={t}\"); "
    "    return 0; "
    "  end Main; "
    "end Main; ";

// ROW 2's program — VALUES and ORDER: three elements, accumulated as
// digits. The collection's iteration order is the insertion order (the
// `OwningLinkedList` node chain), so the accumulated value is 123 — a
// mis-ordered scan would print 321, and a scan that yielded nothing 0.
const char* kValuesAndOrder =
    "module M; "
    "class Item public V: int; public constructor(v: int) V := v; "
    "end constructor; end Item; "
    "class Main "
    "  public static method Main(): int "
    "    using var l := new OwningLinkedList<Item>(); "
    "    l.Add(new Item(1)); "
    "    l.Add(new Item(2)); "
    "    l.Add(new Item(3)); "
    "    var c: IOwningCollection<Item> := l; "
    "    var t := 0; "
    "    for var x in c do t := t * 10 + x.V; end for; "
    "    Console.WriteLine($\"t={t}\"); "
    "    return 0; "
    "  end Main; "
    "end Main; ";

// ROW 3's program — EARLY BREAK: the loop stops after the second element.
// §29.2: "break exits the surrounding do ... end, triggering disposal of
// both." The value is 3 (1 + 2) — a loop that ignored the break would
// print 6, and one that broke before the body ran would print 0.
const char* kEarlyBreak =
    "module M; "
    "class Item public V: int; public constructor(v: int) V := v; "
    "end constructor; end Item; "
    "class Main "
    "  public static method Main(): int "
    "    using var l := new OwningLinkedList<Item>(); "
    "    l.Add(new Item(1)); "
    "    l.Add(new Item(2)); "
    "    l.Add(new Item(3)); "
    "    var c: IOwningCollection<Item> := l; "
    "    var t := 0; "
    "    for var x in c do "
    "      t := t + x.V; "
    "      if x.V = 2 then break; end if; "
    "    end for; "
    "    Console.WriteLine($\"t={t}\"); "
    "    return 0; "
    "  end Main; "
    "end Main; ";

// ROW 4's program — NESTED LOOPS over the SAME erased source: the outer and
// the inner loop each take their own snapshot of the erased backing, so a
// snapshot that the first loop consumed would make the second read an empty
// collection. The value is 66 — 11 + 12 + 21 + 22 for the four (x, y) pairs
// of the two elements 1 and 2.
const char* kNestedLoops =
    "module M; "
    "class Item public V: int; public constructor(v: int) V := v; "
    "end constructor; end Item; "
    "class Main "
    "  public static method Main(): int "
    "    using var l := new OwningLinkedList<Item>(); "
    "    l.Add(new Item(1)); "
    "    l.Add(new Item(2)); "
    "    var c: IOwningCollection<Item> := l; "
    "    var t := 0; "
    "    for var x in c do "
    "      for var y in c do "
    "        t := t + x.V * 10 + y.V; "
    "      end for; "
    "    end for; "
    "    Console.WriteLine($\"t={t}\"); "
    "    return 0; "
    "  end Main; "
    "end Main; ";

// ROW 5's program — the EMPTY collection: the loop body never runs. The
// value is 0 — an erased scan that read the backing's length wrongly (the
// backing of an empty list) would read a garbage length and walk off the
// node chain.
const char* kEmptyCollection =
    "module M; "
    "class Item public V: int; public constructor(v: int) V := v; "
    "end constructor; end Item; "
    "class Main "
    "  public static method Main(): int "
    "    using var l := new OwningLinkedList<Item>(); "
    "    var c: IOwningCollection<Item> := l; "
    "    var t := 0; "
    "    for var x in c do t := t + x.V; end for; "
    "    Console.WriteLine($\"t={t}\"); "
    "    return 0; "
    "  end Main; "
    "end Main; ";

// ROW 6's program — the RELEASE COUNT. 200 iterations, two class elements
// each: the elements' destructor counts its own executions, so the printed
// count is the number of times the elements were RELEASED.
//
// 200 x 2 elements created = 400 destructions expected. The count is 400
// when every element is released EXACTLY ONCE: 800 would mean the loop
// released the borrowed element as well (a double free — ASan would fire
// too), and 0 would mean the collection released none (a leak — LSan would
// fire too). `total=600` is the sum of the elements' values over the loop:
// sum over i in 0..<200 of (i + i + 1 + i + 2) = 3 * (200 * 199 / 2) + 600.
const char* kReleaseCount =
    "module M; "
    "class Item "
    "  public V: int; "
    "  public static disposed: int := 0; "
    "  public constructor(v: int) V := v; end constructor; "
    "  destructor disposed := disposed + 1; end destructor; "
    "end Item; "
    "class Main "
    "  public static method Main(): int "
    "    var total := 0; "
    "    for var i in 0 ..< 200 do "
    "      using var l := new OwningLinkedList<Item>(); "
    "      l.Add(new Item(1)); "
    "      l.Add(new Item(2)); "
    "      var c: IOwningCollection<Item> := l; "
    "      for var x in c do total := total + x.V; end for; "
    "    end for; "
    "    Console.WriteLine($\"total={total} disposed={Item.disposed}\"); "
    "    return 0; "
    "  end Main; "
    "end Main; ";

}  // namespace

// ===========================================================================
// ROW 1 — the issue's LITERAL repro: `for var x in c` over an
// `IOwningCollection<Item>`-typed local holding an `OwningLinkedList<Item>`.
//
// RED on the base: the program does not compile ("not yet implemented:
// codegen for this for statement"), so `r.ran` is false. GREEN with the
// fix: 3.
// ===========================================================================
BEZEL_TEST(forin_ioowning_collection_local_10805,
           ioowning_collection_local_is_iterated_spec_29_2) {
    expectClean(runAotChecked(kLiteralRepro), 0, "t=3\n");
}

// ===========================================================================
// ROW 2 — VALUES and ORDER: three elements, accumulated as digits → 123.
//
// RED on the base: the program does not compile.
// ===========================================================================
BEZEL_TEST(forin_ioowning_collection_local_10805,
           ioowning_collection_local_iterates_in_insertion_order_spec_29_2) {
    expectClean(runAotChecked(kValuesAndOrder), 0, "t=123\n");
}

// ===========================================================================
// ROW 3 — EARLY BREAK: the loop stops after the second element → 3.
//
// RED on the base: the program does not compile.
// ===========================================================================
BEZEL_TEST(forin_ioowning_collection_local_10805,
           ioowning_collection_local_break_stops_the_iteration_spec_29_2) {
    expectClean(runAotChecked(kEarlyBreak), 0, "t=3\n");
}

// ===========================================================================
// ROW 4 — NESTED LOOPS over the same erased source → 66.
//
// RED on the base: the program does not compile.
// ===========================================================================
BEZEL_TEST(forin_ioowning_collection_local_10805,
           ioowning_collection_local_nested_loops_each_see_the_source_spec_29_2) {
    expectClean(runAotChecked(kNestedLoops), 0, "t=66\n");
}

// ===========================================================================
// ROW 5 — the EMPTY collection → 0.
//
// RED on the base: the program does not compile.
// ===========================================================================
BEZEL_TEST(forin_ioowning_collection_local_10805,
           ioowning_collection_local_empty_collection_iterates_zero_times_spec_29_2) {
    expectClean(runAotChecked(kEmptyCollection), 0, "t=0\n");
}

// ===========================================================================
// ROW 6 — the RELEASE COUNT: 200 iterations x 2 class elements, each
// released EXACTLY ONCE (400 destructions), under ASan + LSan.
//
// RED on the base: the program does not compile.
// ===========================================================================
BEZEL_TEST(forin_ioowning_collection_local_10805,
           ioowning_collection_local_releases_each_element_once_spec_28_2) {
    expectClean(runAotChecked(kReleaseCount), 0,
                "total=600 disposed=400\n");
}
