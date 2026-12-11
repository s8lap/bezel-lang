// fix #10583 (§28.9 / §28.11, v0.361): a function value stored into an
// `Object`-typed LINKED LIST element slot (`LinkedList<Object>`) took no
// reference of its own, so the slot ALIASED the closure cell: the store
// leaked the closure (64 B per store) and the call site's extra keep was a
// reference nobody ever gave back.
//
// THE DEFECT. §28.11's element-slot policy classifies a slot by the
// collection's family and the element type's category, and its
// *runtime-managed reference* row (a `string`, a function type, `Type` —
// §28.9) reads "shared references": the slot "stores the reference", `Remove`
// "removes the reference", the collection's `Dispose()` gives the references
// back invisibly, and the indexer-get is a "reference out". A function value
// is runtime-managed "regardless of whether it captures" (§28.9), so the
// `Object` element slot that holds one must hold a reference of its own: the
// slot's occupant is only known at run time (a class instance, a string, a
// box or a function value), so the pairing is the runtime stamp the
// `Array<Object>` / `Set<Object>` slots already use (`bz_seq_objfn_pair`, the
// occupant test `bz_obj_is_fnval`) — and the `LinkedList<Object>` slot did
// not.
//
// A LINKED LIST is a different family: its payload lives in the NODE, not in
// an array slot, so the array-backed stamp never reaches it. The pairing has
// to be built for the node family (`bz_llist_objfn_pair`, stamp value 2), and
// every take and give-back has to test the OCCUPANT (`bz_obj_is_fnval`): an
// `Object` slot may hold a class instance, a string or a box, and only a
// function value's object view holds a reference the slot can pair.
//
// MEASURED on the base (r30-c1), the issue's own repro verbatim,
// `--sanitize=address`, 200 iterations:
//   "SUMMARY: AddressSanitizer: 12800 byte(s) leaked in 200 allocation(s)"
// (64 B per store).
//
// THE FIX.
//   * the runtime pairs the node family (`bz_llist_objfn_pair`), takes the
//     slot's reference in `llist_node_alloc` and gives it back in
//     `llist_unlink` / `bz_llist_release_contents` — every one of them
//     occupant-tested;
//   * codegen stamps the list while it is still EMPTY (the `new` arm and the
//     literal arm), exactly as lane C stamps the array-backed family;
//   * the store is a REFERENCE-TAKING site (`isBuiltinObjectFunctionElementStore`
//     gains the `LinkedList` rows), so the source local keeps its own
//     reference and releases it at its scope end, and the store's hand-off
//     re-counts the slot's reference as one the value always had
//     (`bz_llist_objfn_relieved`);
//   * the call site's SCAN keep is dropped: a linked list compares by a byte
//     compare of the inline element, never by a user `Equals`, so the keep
//     was a reference nobody gave back.
//
// ORACLE. `runAotChecked` — the checked AOT path with the AddressSanitizer
// pass over the GENERATED module and LeakSanitizer at exit (the lane
// contract's rule for disposal / ownership work). Every row asserts the
// program's own stdout and exit code as well as the leak count, so a silent
// zero-fill cannot pass, and the program LOOPS 200 times (the issue's own
// repro) so a leak cannot hide under the sanitizer's noise.
//
// FAIL-WITHOUT / PASS-WITH. The first row is RED on the base (the leak) and
// GREEN with the fix; the second row is the FUNCTION-TYPED twin, which lane B
// already pairs, and must stay clean (a control).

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

// The program ran to completion: it compiled, the sanitizer leg really ran
// (a toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the exact expected output,
// and neither AddressSanitizer nor the runtime's §28.9 over-release check
// fired. `runAotChecked` reports an abort and any sanitizer report as
// `ran == false`.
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
}

void expectClean(const JitResult& r, int exitCode, const std::string& out) {
    didNotCrash(r, exitCode, out);
    assertNoLeak(r);
}

// THE ISSUE'S OWN REPRO (the store): a `LinkedList<Object>` element slot
// takes the function value the local holds and gives it back at the list's
// disposal. Nothing reads the value, so the slot's reference is the only one
// the closure has: the list's disposal must give it back.
//
// RED on the base: 12800 byte(s) leaked in 200 allocation(s). GREEN with the
// fix.
BEZEL_TEST(linkedlist_object_element_slot_10583,
           linkedlist_object_element_slot_takes_a_reference_of_its_own_spec_28_9) {
    const std::string source = R"BZL(
module P;
import System;
import System.Collections;
public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      using var l: LinkedList<Object> := new LinkedList<Object>();
      do
        var f: () -> int := lambda() => 2;
        l.AddLast(f);
      end;
      acc := acc + 1;
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
)BZL";
    auto r = runAotChecked(source);
    expectClean(r, 0, "200\n");
}

// THE FUNCTION-TYPED TWIN of the row above: a `LinkedList<() -> int>` element
// slot is the CONCRETELY TYPED slot #10583's `Object`-typed slot must behave
// like — lane B already pairs it, and it must stay clean.
//
// A CONTROL row: clean on the base and clean with the fix.
BEZEL_TEST(linkedlist_object_element_slot_10583,
           linkedlist_function_typed_element_slot_keeps_its_own_reference_spec_28_9) {
    const std::string source = R"BZL(
module P;
import System;
import System.Collections;
public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      using var l: LinkedList<() -> int> := new LinkedList<() -> int>();
      do
        var f: () -> int := lambda() => 2;
        l.AddLast(f);
      end;
      acc := acc + 1;
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
)BZL";
    auto r = runAotChecked(source);
    expectClean(r, 0, "200\n");
}

// THE INSERT ROWS of the same slot: `AddFirst` and `AddAfter` reach the same
// node-backed element slot (the item is argument 0 for `AddFirst` /
// `AddLast`, argument 1 for `AddBefore` / `AddAfter`, whose argument 0 is the
// anchor node). Every one of them takes the slot's reference of its own.
//
// RED on the base: 12800 byte(s) leaked in 200 allocation(s). GREEN with the
// fix.
BEZEL_TEST(linkedlist_object_element_slot_10583,
           linkedlist_object_element_slot_insert_rows_take_a_reference_spec_28_9) {
    const std::string source = R"BZL(
module P;
import System;
import System.Collections;
public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      using var l: LinkedList<Object> := new LinkedList<Object>();
      do
        var f: () -> int := lambda() => 2;
        l.AddFirst(f);
      end;
      do
        var g: () -> int := lambda() => 3;
        var node := l.AddFirst(g);
        l.AddAfter(node, g);
      end;
      acc := acc + 1;
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
)BZL";
    auto r = runAotChecked(source);
    expectClean(r, 0, "200\n");
}

} // namespace
