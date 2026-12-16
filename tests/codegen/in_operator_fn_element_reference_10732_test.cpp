// fix #10732 (§28.9 / §28.11, v0.361): the §17.5 `in` OPERATOR over a
// `LinkedList<Fn>` withheld the element's reference, so a function-typed
// element LEAKED — the operator twin of #10674.
//
// THE DEFECT. §28.11's element-slot policy classifies a slot by the
// collection's family and the element type's category; its *runtime-managed
// reference* row (a `string`, a function type, `Type` — §28.9) reads "shared
// references": the slot "stores the reference", `Remove` "removes the
// reference", and the collection's `Dispose()` gives the references back
// invisibly. §28.9 makes a function value runtime-managed "regardless of
// whether they capture", so a `LinkedList<F>`'s node slot holds a reference of
// the closure's own — the runtime stamp `bz_llist_fnval_pair` takes it at the
// store (`llist_node_alloc`) and `llist_unlink` gives it back.
//
// The GIVE-BACK is withheld while the list is LENT: `llist_unlink` gives the
// slot back by `dict_fnval_giveback(llist_is_lent(l), v)`, and a lent give-back
// KEEPS the cell's reference the value always had (a leak, never a release).
// The lend is recorded by `bz_llist_node_value_ptr` — the linked list's
// element-read entry point — and it is STICKY on the list header
// (`l->fn_lent`): "a plain copy of the value may be out".
//
// §17.5 says `x in collection` evaluates to `true` if `collection.Contains(x)`
// is true — but the compiler lowers the OPERATOR through its OWN node walk
// (`LlvmBackend_Exprs.cpp`, the `isLL` arm of the `in` lowering), not through
// a `Contains` call. That walk read the element through the LENDING entry
// point, so #10674's fix (the `Contains` / `Remove` METHOD arms) did not
// reach it: the `in` walk withheld the element's give-back FOREVER — the
// list's later `Clear()` found nothing to release and the closure leaked.
//
// THE FIX. The walk reads the element through the runtime's NO-LEND twin
// (`bz_llist_node_value_ptr_tracked` — the same twin `s.First!()`'s chain call
// already reads through, and the twin #10674's `Contains` / `Remove` fix and
// #10259's `Find` fix adopted) and takes the element's reference for the
// duration of the comparison: the "reference out" discipline of §28.11, the
// reader taking a reference of its own so the slot's reference may go back by
// the rule. §8.3's default for a function value is reference identity, so the
// compare is a pointer comparison and runs no user code.
//
// The same walk shape is the ARRAY-BACKED one (`Queue<Fn>` / `Stack<Fn>`,
// whose backing is the ordinary `bz_array_t`): its element-read entry point
// is `bz_array_ptr_at`, which records the same lend (`seq_lend(arr)`) on the
// array header. The `in` operator over those two kinds is fixed by the same
// mechanism, with the array's own no-lend twin `bz_array_ptr_at_tracked`.
//
// MEASURED on the base (r30-c1), the issue's own repro verbatim,
// `--sanitize=address`, 200 iterations:
//   "SUMMARY: AddressSanitizer: 15200 byte(s) leaked in 600 allocation(s)"
// (the closure cell, its capture cell and its env block, once per iteration).
// With the fix: no leak at all.
//
// ORACLE. `runAotChecked` — the checked AOT path with the AddressSanitizer
// pass over the GENERATED module and LeakSanitizer at exit (the lane
// contract's rule for disposal / ownership work). The row asserts the
// program's own stdout and exit code as well as the leak count, so a silent
// zero-fill cannot pass, and the program LOOPS 200 times (the issue's own
// repro) so a one-shot leak cannot hide under the sanitizer's noise.
//
// FAIL-WITHOUT / PASS-WITH. Every row is RED on the base (the leak) and
// GREEN with the fix.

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

// THE ISSUE'S OWN REPRO (#10732), verbatim: a `LinkedList<Fn>` whose element
// is a CAPTURING closure, the §17.5 `in` operator over it, and the list's
// `Clear()` afterwards. The walk's element read used to withhold the
// element's give-back, so every iteration leaked the closure.
//
// The walk finds no match — the query is a FRESH closure and §8.3's default
// for a function value is reference identity, so the two cells differ — and
// the program prints 0. The leak does not depend on the match: the read that
// withholds the give-back happens on every element the walk visits.
//
// RED on the base: 15200 byte(s) leaked in 600 allocation(s). GREEN with the
// fix.
BEZEL_TEST(in_operator_linkedlist_fn_element_reference_10732,
           in_operator_over_a_linkedlist_fn_gives_the_function_element_s_reference_back_spec_28_9) {
    const std::string source = R"BZL(
module M;
import System;
type Fn := () -> int;
public class Program
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var l := new LinkedList<Fn>();
      l.AddLast(lambda() => i);
      var q := lambda() => i;
      var b := q in l;
      if b then t := t + 1; end if;
      l.Clear();
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";
    auto r = runAotChecked(source);
    expectClean(r, 0, "0\n");
}

// THE SAME SHAPE, a CAPTURE-FREE element: §28.9 makes a function value
// runtime-managed "regardless of whether they capture", so the capture-free
// lambda is the same §28.11 shared-reference slot and the same leak — the
// capture-bearing row above is not a special case of the capturing shape.
//
// RED on the base. GREEN with the fix.
BEZEL_TEST(in_operator_linkedlist_fn_capture_free_10732,
           in_operator_over_a_linkedlist_fn_capture_free_gives_the_function_element_s_reference_back_spec_28_9) {
    const std::string source = R"BZL(
module M;
import System;
type Fn := () -> int;
public class Program
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var l := new LinkedList<Fn>();
      l.AddLast(lambda() => 42);
      var q := lambda() => 42;
      var b := q in l;
      if b then t := t + 1; end if;
      l.Clear();
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";
    auto r = runAotChecked(source);
    expectClean(r, 0, "0\n");
}

// THE ARRAY-BACKED TWIN of the same walk: a `Queue<Fn>` (stdlib §4.11 —
// `bz_array_t`-backed), the §17.5 `in` operator over it, and the queue's
// `Clear()` afterwards. The array's element-read entry point is
// `bz_array_ptr_at`, which records the same lend (`seq_lend(arr)`) the linked
// list's does, so the give-back was withheld the same way.
//
// RED on the base. GREEN with the fix.
BEZEL_TEST(in_operator_queue_fn_element_reference_10732,
           in_operator_over_a_queue_fn_gives_the_function_element_s_reference_back_spec_28_9) {
    const std::string source = R"BZL(
module M;
import System;
type Fn := () -> int;
public class Program
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var q := new Queue<Fn>();
      q.Enqueue(lambda() => i);
      var c := lambda() => i;
      var b := c in q;
      if b then t := t + 1; end if;
      q.Clear();
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";
    auto r = runAotChecked(source);
    expectClean(r, 0, "0\n");
}

// THE ARRAY-BACKED TWIN, the LIFO kind: a `Stack<Fn>` (stdlib §4.11), the
// §17.5 `in` operator over it, and the stack's `Clear()` afterwards.
//
// RED on the base. GREEN with the fix.
BEZEL_TEST(in_operator_stack_fn_element_reference_10732,
           in_operator_over_a_stack_fn_gives_the_function_element_s_reference_back_spec_28_9) {
    const std::string source = R"BZL(
module M;
import System;
type Fn := () -> int;
public class Program
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var s := new Stack<Fn>();
      s.Push(lambda() => i);
      var c := lambda() => i;
      var b := c in s;
      if b then t := t + 1; end if;
      s.Clear();
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";
    auto r = runAotChecked(source);
    expectClean(r, 0, "0\n");
}

} // namespace
