// fix #10546 (§28.9 / §28.11, v0.361): a function value stored into an
// `Object`-typed COLLECTION element slot (`Stack<Object>` / `Queue<Object>` /
// `Array<Object>`) took no reference of its own, so the slot ALIASED the
// closure cell: the direct store leaked the closure (64 B per store) and the
// store through a generic method's `Object` slot freed the closure while the
// collection still held it (heap-use-after-free).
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
// box or a function value), so the pairing is the runtime stamp
// (`bz_seq_objfn_pair`, the occupant test `bz_obj_is_fnval`) the `Array<Object>`
// / `Set<Object>` slots already use — and the `Stack<Object>` / `Queue<Object>`
// slots did not.
//
// MEASURED on the base (r30-c1), the issue's own repros verbatim,
// `--sanitize=address`, 200 iterations:
//   * the direct store: "SUMMARY: AddressSanitizer: 12800 byte(s) leaked in
//     200 allocation(s)" (64 B per store);
//   * the generic store: "ERROR: AddressSanitizer: heap-use-after-free ...
//     READ of size 8" in `main`.
//
// THE FIX. The `Object`-typed element slot of a stamped container is a
// shared-reference slot: the store takes a reference of its own (the
// occupant-tested take), the removal and the container's free give it back,
// and the READER of the slot (`var o := st.Pop();`, `var o := a[0];`) takes a
// reference of its own and releases it at its scope end (the pin,
// `armObjectCollReadPin`) — the slot's own reference may then go back while
// the reader still holds the value.
//
// ORACLE. `runAotChecked` — the checked AOT path with the AddressSanitizer
// pass over the GENERATED module and LeakSanitizer at exit (the lane
// contract's rule for disposal / ownership work). Every row asserts the
// program's own stdout and exit code as well as the leak count, so a silent
// zero-fill cannot pass, and the program LOOPS 200 times (the issue's own
// repro) so neither the use-after-free nor a leak can hide under the
// sanitizer's noise.
//
// FAIL-WITHOUT / PASS-WITH. Every row below is RED on the base (the leak or
// the heap-use-after-free) and GREEN with the fix.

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

// THE ISSUE'S OWN REPRO (the direct store): a `Stack<Object>` element slot
// takes the function value the local holds and gives it back at the stack's
// disposal; the reader that pops it keeps the value until its own scope end.
//
// RED on the base: 12800 byte(s) leaked in 200 allocation(s). GREEN with the
// fix.
BEZEL_TEST(object_collection_fnvalue_slot_10546,
           stack_object_element_slot_holds_the_stored_function_value_spec_28_9) {
    const std::string source = R"BZL(
module P;
import System;
import System.Collections;
public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      using var st: Stack<Object> := new Stack<Object>();
      do
        var f: () -> int := lambda() => 2;
        st.Push(f);
      end;
      var o := st.Pop();
      acc := acc + (o as () -> int)!();
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
)BZL";
    auto r = runAotChecked(source);
    expectClean(r, 0, "400\n");
}

// THE ISSUE'S OWN REPRO (the generic store): the same slot, but the store
// happens in a GENERIC method's body, where the element type is the type
// parameter `T` and the source's static type is erased. The slot must still
// take a reference of its own: before the fix the store took nothing and the
// producer's own scope-end release freed the closure under the slot (the
// heap-use-after-free the issue measured).
//
// RED on the base: heap-use-after-free in `main`. GREEN with the fix.
BEZEL_TEST(object_collection_fnvalue_slot_10546,
           generic_object_element_slot_holds_the_stored_function_value_spec_28_9) {
    const std::string source = R"BZL(
module P;
import System;
import System.Collections;
public class G
  public static method PushIt<T>(st: Stack<T>, x: T)
    st.Push(x);
  end PushIt;
end G;
public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      using var st: Stack<Object> := new Stack<Object>();
      do
        var f: () -> int := lambda() => 2;
        G.PushIt<Object>(st, f);
      end;
      var o := st.Pop();
      acc := acc + (o as () -> int)!();
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
)BZL";
    auto r = runAotChecked(source);
    expectClean(r, 0, "400\n");
}

// THE STORE WITHOUT A READER: the slot holds the function value until the
// container's disposal gives the reference back. Nothing reads the value, so
// the slot's reference is the only one the closure has.
//
// RED on the base: the closure leaks (the slot held an alias — the store took
// a reference nobody gives back). GREEN with the fix.
BEZEL_TEST(object_collection_fnvalue_slot_10546,
           direct_object_element_slot_gives_the_reference_back_at_disposal_spec_28_9) {
    const std::string source = R"BZL(
module P;
import System;
import System.Collections;
public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      using var st: Stack<Object> := new Stack<Object>();
      do
        var f: () -> int := lambda() => 2;
        st.Push(f);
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

// THE QUEUE TWIN of the first row: `Enqueue` / `Dequeue` are the same
// shared-reference slot in the FIFO family.
//
// RED on the base: the closure leaks. GREEN with the fix.
BEZEL_TEST(object_collection_fnvalue_slot_10546,
           queue_object_element_slot_holds_the_stored_function_value_spec_28_9) {
    const std::string source = R"BZL(
module P;
import System;
import System.Collections;
public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      using var q: Queue<Object> := new Queue<Object>();
      do
        var f: () -> int := lambda() => 2;
        q.Enqueue(f);
      end;
      var o := q.Dequeue();
      acc := acc + (o as () -> int)!();
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
)BZL";
    auto r = runAotChecked(source);
    expectClean(r, 0, "400\n");
}

// THE ARRAY TWIN of the first row: the indexer get is a "reference out" — the
// reader takes a reference of its own and the slot's reference goes back when
// the container's free gives it back.
//
// RED on the base: the closure leaks. GREEN with the fix.
BEZEL_TEST(object_collection_fnvalue_slot_10546,
           array_object_element_slot_holds_the_stored_function_value_spec_28_9) {
    const std::string source = R"BZL(
module P;
import System;
import System.Collections;
public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      using var a: Array<Object> := new Array<Object>();
      do
        var f: () -> int := lambda() => 2;
        a.Add(f);
      end;
      var o := a[0];
      acc := acc + (o as () -> int)!();
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
)BZL";
    auto r = runAotChecked(source);
    expectClean(r, 0, "400\n");
}

}  // namespace
