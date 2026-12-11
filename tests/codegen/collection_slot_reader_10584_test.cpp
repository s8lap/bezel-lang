// fix #10584 (§28.9 / §28.11, v0.361): the READER of a paired collection's
// `Object`-typed element slot took no reference of its own: the read is a
// LEND, so the container's disposal keeps the slot's reference and the
// closure leaks (64 B per read).
//
// THE DEFECT. §28.11's element-slot policy makes a slot that holds a
// runtime-managed reference a shared-reference slot: the indexer-get is a
// "reference out" — the reader takes a reference of its own and releases it at
// its scope end, so the slot's reference may go back while the reader still
// holds the value. §28.9 (v0.361): a function value is runtime-managed, so it
// must stay callable for as long as the reader holds it — and its reference
// must be discharged exactly once.
//
// The readers of the PAIRED slots did not do that. The read of a paired slot
// records a LEND (`bz_array_get` -> `seq_lend`, `bz_dict_try_get_*` ->
// `dict_lend_vals`, `bz_llist_node_value_ptr` -> `llist_lend`): the
// container has handed a copy out. At the container's disposal the give-back
// sees the lent container and WITHHOLDS the reference the value always had
// (§28.9's rule: a lent value keeps, at worst, a reference it kept before the
// slot was paired — a leak, never a use-after-free). So every read of a
// function value out of a paired slot leaked the closure.
//
// MEASURED on the base (r30-c1), the issue's own repros verbatim,
// `--sanitize=address`, 200 iterations:
//   * the `Set<Object>` element read: prints `400`, then
//     "SUMMARY: AddressSanitizer: 12800 byte(s) leaked in 200 allocation(s)";
//   * the `Dictionary<Object, Object>` VALUE read: the same;
//   * the FUNCTION-TYPED dictionary value slot (`Dictionary<string, () -> int>`)
//     leaks identically — the dictionary's "reference out" row is not
//     function-value-specific.
//
// THE FIX. The reader of a paired `Object`-typed slot takes a reference of its
// own (the runtime's occupant test, `bz_obj_fnval_retain`: an `Object` slot
// may hold a class instance, a string or a box, and only a function value's
// object view holds a reference the slot can pair) and releases it at its
// scope end (the pin, the #9061 mechanism), and the read is CONFIRMED through
// its `_tracked` twin (`confirmFnSlotReadTaken`: `bz_array_get_tracked`,
// `bz_dict_try_get_gen_tracked` / `bz_dict_try_get_str_tracked`,
// `bz_llist_node_value_ptr_tracked`), which records NO lend. The slot's
// reference then goes back by the rule, and the reader's own reference keeps
// the value callable for as long as the reader holds it.
//
// The array-backed family's INDEXER GET (`var o := a[0];`) is #10546's row
// (the `Array` / `Set` slot's reader) and is NOT touched here; the terminal
// reads this commit covers are the ones #10546 leaves uncovered
// (`First` / `Last` / `ElementAt`), together with the dictionary's value
// reads and the linked list's node read.
//
// ORACLE. `runAotChecked` — the checked AOT path with the AddressSanitizer
// pass over the GENERATED module and LeakSanitizer at exit (the lane
// contract's rule for disposal / ownership work). Every row asserts the
// program's own stdout and exit code as well as the leak count, so a silent
// zero-fill cannot pass, and the program LOOPS 200 times (the issue's own
// repro) so a leak cannot hide under the sanitizer's noise.
//
// FAIL-WITHOUT / PASS-WITH. Every row below is RED on the base (the leak) and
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

// THE ISSUE'S OWN REPRO 1 (the `Set<Object>` element read): the read of a
// paired `Object`-typed element slot is a "reference out" — the reader takes a
// reference of its own and the slot's reference goes back by the rule.
//
// RED on the base: 12800 byte(s) leaked in 200 allocation(s). GREEN with the
// fix.
BEZEL_TEST(collection_slot_reader_10584,
           set_object_element_read_takes_a_reference_of_its_own_spec_28_9) {
    const std::string source = R"BZL(
module P;
import System;
import System.Collections;
public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      using var s: Set<Object> := new Set<Object>();
      do
        var f: () -> int := lambda() => 2;
        s.Add(f);
      end;
      var o := s.First();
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

// THE ISSUE'S OWN REPRO 2 (the `Dictionary<Object, Object>` VALUE read): the
// dictionary's `Object`-typed VALUE slot is a shared-reference slot too, and
// its reader is a "reference out" in the same sense.
//
// RED on the base: 12800 byte(s) leaked in 200 allocation(s). GREEN with the
// fix.
BEZEL_TEST(collection_slot_reader_10584,
           dictionary_object_value_read_takes_a_reference_of_its_own_spec_28_9) {
    const std::string source = R"BZL(
module P;
import System;
import System.Collections;
public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      using var d: Dictionary<Object, Object> := new Dictionary<Object, Object>();
      do
        var f: () -> int := lambda() => 2;
        d.Add("k", f);
      end;
      var o := d["k"];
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

// THE FUNCTION-TYPED dictionary value slot: the issue's own note — "the same
// shape leaks for the FUNCTION-TYPED dictionary value slot ... so the
// dictionary's 'reference out' row is not function-value-specific. A fix
// should cover both."
//
// RED on the base: 12800 byte(s) leaked in 200 allocation(s). GREEN with the
// fix.
BEZEL_TEST(collection_slot_reader_10584,
           dictionary_function_value_read_takes_a_reference_of_its_own_spec_28_9) {
    const std::string source = R"BZL(
module P;
import System;
import System.Collections;
public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      using var d: Dictionary<string, () -> int> := new Dictionary<string, () -> int>();
      do
        var f: () -> int := lambda() => 2;
        d.Add("k", f);
      end;
      var o := d["k"];
      acc := acc + o!();
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
)BZL";
    auto r = runAotChecked(source);
    expectClean(r, 0, "400\n");
}

// THE LINKED LIST twin of the first row: the node-backed family's
// `Object`-typed element slot (#10583 pairs it) is a shared-reference slot too,
// and its reader (`l.First`) is a "reference out" in the same sense.
//
// RED on the base: 12800 byte(s) leaked in 200 allocation(s). GREEN with the
// fix.
BEZEL_TEST(collection_slot_reader_10584,
           linkedlist_object_element_read_takes_a_reference_of_its_own_spec_28_9) {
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
      var o := l.First;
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

} // namespace
