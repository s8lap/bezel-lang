// Regression tests for issue #10841 — a `for` over an ERASED collection view
// (`IReadOnlyCollection<T>` / `IReadOnlyList<T>` / `IOwningCollection<T>`,
// stdlib §4.1 / §4.2) did not detect a structural modification of the
// collection behind the view.
//
// THE RULE (spec §29.12, v0.363):
//
//   "Modifying a collection while iterating it invalidates the active
//   enumerator. Standard collections detect this and throw
//   `InvalidOperationException` on the next `MoveNext()` ..."
//   "Structural modification invalidates: any operation that adds, removes,
//   or repositions entries ... `Add`, ... `Clear`, ..."
//   "The §29.2 protocol-elision optimization must preserve these faults: a
//   `for` loop the compiler lowers to direct indexing still raises
//   `InvalidOperationException` at the iteration boundary following a
//   structural modification, exactly as the enumerator path would."
//
// The CONCRETE paths (`for var x in a` over `OwningArray<T>` /
// `OwningLinkedList<T>` / `Array<T>` / `Set<T>`) already compare the
// collection's epoch at every advance (#1232). The ERASED-view scan
// (`Emitter::lowerIEnumerableBuiltinFor`, the array-backed protocol) read the
// length once — and, for a list or dict backing, a SNAPSHOT — and compared
// nothing, so after a structural modification in the body:
//
//   * an `OwningArray` behind the view, `Clear()`ed: the scan read the
//     cleared slots — MEASURED SIGSEGV at 0x8 (both disposal modes);
//   * an `OwningLinkedList` behind the view, `Clear()`ed: the scan handed
//     the loop variable the snapshot's DISPOSED elements — MEASURED ASan
//     heap-use-after-free (the read of `x.V` on the second advance);
//   * an `Array` / `Set` / `OwningLinkedList` behind the view, `Add`ed to:
//     no exception — the loop silently ran to the old length.
//
// THE FIX. A runtime epoch reader for the erased backing
// (`bz_runtime_get_mod`, word-0 dispatch over the three backings, 0 for any
// other value), captured from the BACKING before the scan and compared at
// every advance, ahead of any element read — the concrete paths' check.
//
// NOT IN SCOPE (measured, reported in the handback): reading the loop
// variable AFTER a `Clear()` (`a.Clear(); t := t + x.V;`). §28.11/§28.2:
// `Clear` disposes the elements, and a use of a disposed instance raises
// `DisposedAccessException` in checked mode (MEASURED: it does, on every
// family) and is undefined in unchecked mode — bezelc's current default
// (#4602 tracks the flip).
//
// ORACLE. `runAotChecked` (ASan + LSan over the generated code), 200
// iterations per program so a per-iteration leak or stale read cannot hide.
// Each Run() yields 1 (the first element) + 100 (the caught exception) = 101.
//
// RED ON THE BASE (MEASURED): rows 1 and 3 SIGSEGV, row 2 is an ASan
// heap-use-after-free, rows 4-6 print total=1200 (no exception).

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// LeakSanitizer / AddressSanitizer reported nothing.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocs << " allocation(s) / "
                  << leakedBytes << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(sawSummary ? leakedAllocs : 0ull, 0ull);
    BEZEL_EXPECT_EQ(sawSummary ? leakedBytes : 0ull, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

void expectClean(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    assertNoLeak(r);
}

// ROW 1 — THE ISSUE'S SHAPE through a view: an `OwningArray<Item>` behind an
// `IReadOnlyCollection<Item>`, `Clear()`ed in the body (rev-m114 q09b, with
// the read before the Clear). 3 elements x 200 runs are each disposed once.
const char* kOwningArrayViewClear =
    "module M;\n"
    "class Item public V: int; public static freed: int := 0; public constructor(v: int) V := v; end constructor; destructor freed := freed + 1; end destructor; end Item;\n"
    "class Main\n"
    "  public static method Run(): int\n"
    "    using var a := new OwningArray<Item>();\n"
    "    a.Add(new Item(1)); a.Add(new Item(2)); a.Add(new Item(3));\n"
    "    var c: IReadOnlyCollection<Item> := a;\n"
    "    var t := 0;\n"
    "    try\n"
    "      for var x in c do\n"
    "        t := t + x.V;\n"
    "        a.Clear();\n"
    "      end for;\n"
    "    catch\n"
    "      InvalidOperationException => do t := t + 100; end\n"
    "    end try;\n"
    "    return t;\n"
    "  end Run;\n"
    "  public static method Main(): int\n"
    "    var total := 0;\n"
    "    var i := 0;\n"
    "    while i < 200 do\n"
    "      total := total + Run();\n"
    "      i := i + 1;\n"
    "    end while;\n"
    "    Console.WriteLine($\"total={total} freed={Item.freed}\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Main;\n";

// ROW 2 — the same over an `OwningLinkedList<Item>` (a list backing: the scan
// reads a snapshot of the nodes, which the check must protect).
const char* kOwningLinkedListViewClear =
    "module M;\n"
    "class Item public V: int; public static freed: int := 0; public constructor(v: int) V := v; end constructor; destructor freed := freed + 1; end destructor; end Item;\n"
    "class Main\n"
    "  public static method Run(): int\n"
    "    using var a := new OwningLinkedList<Item>();\n"
    "    a.Add(new Item(1)); a.Add(new Item(2)); a.Add(new Item(3));\n"
    "    var c: IReadOnlyCollection<Item> := a;\n"
    "    var t := 0;\n"
    "    try\n"
    "      for var x in c do\n"
    "        t := t + x.V;\n"
    "        a.Clear();\n"
    "      end for;\n"
    "    catch\n"
    "      InvalidOperationException => do t := t + 100; end\n"
    "    end try;\n"
    "    return t;\n"
    "  end Run;\n"
    "  public static method Main(): int\n"
    "    var total := 0;\n"
    "    var i := 0;\n"
    "    while i < 200 do\n"
    "      total := total + Run();\n"
    "      i := i + 1;\n"
    "    end while;\n"
    "    Console.WriteLine($\"total={total} freed={Item.freed}\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Main;\n";

// ROW 3 — the OWNING view head (`IOwningCollection<Item>`, #10805) over an
// `OwningArray<Item>` (rev-m114 q09c).
const char* kOwningArrayOwningViewClear =
    "module M;\n"
    "class Item public V: int; public static freed: int := 0; public constructor(v: int) V := v; end constructor; destructor freed := freed + 1; end destructor; end Item;\n"
    "class Main\n"
    "  public static method Run(): int\n"
    "    using var a := new OwningArray<Item>();\n"
    "    a.Add(new Item(1)); a.Add(new Item(2)); a.Add(new Item(3));\n"
    "    var c: IOwningCollection<Item> := a;\n"
    "    var t := 0;\n"
    "    try\n"
    "      for var x in c do\n"
    "        t := t + x.V;\n"
    "        a.Clear();\n"
    "      end for;\n"
    "    catch\n"
    "      InvalidOperationException => do t := t + 100; end\n"
    "    end try;\n"
    "    return t;\n"
    "  end Run;\n"
    "  public static method Main(): int\n"
    "    var total := 0;\n"
    "    var i := 0;\n"
    "    while i < 200 do\n"
    "      total := total + Run();\n"
    "      i := i + 1;\n"
    "    end while;\n"
    "    Console.WriteLine($\"total={total} freed={Item.freed}\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Main;\n";

// ROW 4 — an `Add` (§29.12's list) through the borrowing family: an
// `Array<int>` behind an `IReadOnlyList<int>` (rev-m114 q08b's shape).
const char* kArrayViewAdd =
    "module M;\n"
    "class Main\n"
    "  public static method Run(): int\n"
    "    var a := new Array<int>();\n"
    "    a.Add(1); a.Add(2); a.Add(3);\n"
    "    var c: IReadOnlyList<int> := a;\n"
    "    var t := 0;\n"
    "    try\n"
    "      for var x in c do\n"
    "        t := t + x;\n"
    "        a.Add(9);\n"
    "      end for;\n"
    "    catch\n"
    "      InvalidOperationException => do t := t + 100; end\n"
    "    end try;\n"
    "    return t;\n"
    "  end Run;\n"
    "  public static method Main(): int\n"
    "    var total := 0;\n"
    "    var i := 0;\n"
    "    while i < 200 do\n"
    "      total := total + Run();\n"
    "      i := i + 1;\n"
    "    end while;\n"
    "    Console.WriteLine($\"total={total}\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Main;\n";

// ROW 5 — a DICT backing: a `Set<int>` behind an `IReadOnlyCollection<int>`,
// a fresh key `Add`ed in the body.
const char* kSetViewAdd =
    "module M;\n"
    "class Main\n"
    "  public static method Run(): int\n"
    "    var a := new Set<int>();\n"
    "    _ := a.Add(1); _ := a.Add(2); _ := a.Add(3);\n"
    "    var c: IReadOnlyCollection<int> := a;\n"
    "    var t := 0;\n"
    "    try\n"
    "      for var x in c do\n"
    "        t := t + 1;\n"
    "        _ := a.Add(t + 10);\n"
    "      end for;\n"
    "    catch\n"
    "      InvalidOperationException => do t := t + 100; end\n"
    "    end try;\n"
    "    return t;\n"
    "  end Run;\n"
    "  public static method Main(): int\n"
    "    var total := 0;\n"
    "    var i := 0;\n"
    "    while i < 200 do\n"
    "      total := total + Run();\n"
    "      i := i + 1;\n"
    "    end while;\n"
    "    Console.WriteLine($\"total={total}\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Main;\n";

// ROW 6 — an `Add` to an `OwningLinkedList<Item>` behind the view: 4
// elements x 200 runs are each disposed once.
const char* kOwningLinkedListViewAdd =
    "module M;\n"
    "class Item public V: int; public static freed: int := 0; public constructor(v: int) V := v; end constructor; destructor freed := freed + 1; end destructor; end Item;\n"
    "class Main\n"
    "  public static method Run(): int\n"
    "    using var a := new OwningLinkedList<Item>();\n"
    "    a.Add(new Item(1)); a.Add(new Item(2)); a.Add(new Item(3));\n"
    "    var c: IReadOnlyCollection<Item> := a;\n"
    "    var t := 0;\n"
    "    try\n"
    "      for var x in c do\n"
    "        t := t + x.V;\n"
    "        a.Add(new Item(7));\n"
    "      end for;\n"
    "    catch\n"
    "      InvalidOperationException => do t := t + 100; end\n"
    "    end try;\n"
    "    return t;\n"
    "  end Run;\n"
    "  public static method Main(): int\n"
    "    var total := 0;\n"
    "    var i := 0;\n"
    "    while i < 200 do\n"
    "      total := total + Run();\n"
    "      i := i + 1;\n"
    "    end while;\n"
    "    Console.WriteLine($\"total={total} freed={Item.freed}\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Main;\n";

}  // namespace

BEZEL_TEST(forin_erased_view_mutation_10841,
           owning_array_view_clear_raises_at_next_advance_spec_29_12) {
    expectClean(runAotChecked(kOwningArrayViewClear),
                "total=20200 freed=600\n");
}

BEZEL_TEST(forin_erased_view_mutation_10841,
           owning_linked_list_view_clear_raises_at_next_advance_spec_29_12) {
    expectClean(runAotChecked(kOwningLinkedListViewClear),
                "total=20200 freed=600\n");
}

BEZEL_TEST(forin_erased_view_mutation_10841,
           owning_array_owning_view_clear_raises_at_next_advance_spec_29_12) {
    expectClean(runAotChecked(kOwningArrayOwningViewClear),
                "total=20200 freed=600\n");
}

BEZEL_TEST(forin_erased_view_mutation_10841,
           array_list_view_add_raises_at_next_advance_spec_29_12) {
    expectClean(runAotChecked(kArrayViewAdd), "total=20200\n");
}

BEZEL_TEST(forin_erased_view_mutation_10841,
           set_view_add_raises_at_next_advance_spec_29_12) {
    expectClean(runAotChecked(kSetViewAdd), "total=20200\n");
}

BEZEL_TEST(forin_erased_view_mutation_10841,
           owning_linked_list_view_add_raises_at_next_advance_spec_29_12) {
    expectClean(runAotChecked(kOwningLinkedListViewAdd),
                "total=20200 freed=800\n");
}
