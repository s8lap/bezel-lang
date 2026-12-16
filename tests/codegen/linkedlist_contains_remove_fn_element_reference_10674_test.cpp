// fix #10674 (§28.9 / §28.11, v0.361): `LinkedList<Fn>.Contains(item)` and
// `LinkedList<Fn>.Remove(item)` withheld the element's reference, so a
// function-typed element LEAKED.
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
// `Contains`'s walk and `Remove`'s walk each read the element through that
// entry point and never discharged the lend, so the element's give-back was
// withheld FOREVER: the list's later `Clear()` found nothing to release and
// the closure leaked. `Find`'s walk — the same walk, the sibling arm of
// `Emitter::tryLowerLinkedListInstanceCall` — was fixed by #10259 (commit
// 5ab619548); these two arms were not.
//
// THE FIX. Both walks read the element through the runtime's NO-LEND twin
// (`bz_llist_node_value_ptr_tracked` — the same twin `s.First!()`'s chain call
// already reads through, and the twin #10259's `Find` fix adopted) and take
// the element's reference for the duration of the comparison: the "reference
// out" discipline of §28.11, the reader taking a reference of its own so the
// slot's reference may go back by the rule. §8.3's default for a function
// value is reference identity, so the compare is a pointer comparison and runs
// no user code.
//
// MEASURED on the base (r30-c1 @ caba543b5), the issue's own repro verbatim,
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
// FAIL-WITHOUT / PASS-WITH. Both rows are RED on the base (the leak) and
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

// THE ISSUE'S OWN REPRO (#10674), verbatim: a `LinkedList<Fn>` whose element
// is a CAPTURING closure, a membership walk over it (`Contains`), and the
// list's `Clear()` afterwards. The walk's element read used to withhold the
// element's give-back, so every iteration leaked the closure.
//
// The walk finds no match — the query is a FRESH closure and §8.3's default
// for a function value is reference identity, so the two cells differ — and
// the program prints 0. The leak does not depend on the match: the read that
// withholds the give-back happens on every element the walk visits.
//
// RED on the base: 15200 byte(s) leaked in 600 allocation(s). GREEN with the
// fix.
BEZEL_TEST(linkedlist_contains_fn_element_reference_10674,
           linkedlist_contains_gives_the_function_element_s_reference_back_spec_28_9) {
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
      var b := l.Contains(lambda() => i);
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

// THE ISSUE'S OWN REPRO (#10674), the `Remove` arm: the same list, the same
// capturing element, and `l.Remove(lambda() => i)` — the walk that finds no
// match (the query is a FRESH closure, §8.3's reference identity) and the
// list's `Clear()` afterwards.
//
// `Remove`'s walk withheld the give-back of the element it read, so the
// closure leaked once per iteration. The element stays in the list (nothing
// matched), so `Clear()` is the give-back that the withheld lend had
// suppressed.
//
// RED on the base: 15200 byte(s) leaked in 600 allocation(s). GREEN with the
// fix.
BEZEL_TEST(linkedlist_remove_fn_element_reference_10674,
           linkedlist_remove_gives_the_function_element_s_reference_back_spec_28_9) {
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
      var b := l.Remove(lambda() => i);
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

} // namespace
