// Regression tests for #10624: the ITERATION read of a paired collection's
// `Object`-typed element slot took no reference of its own, so every read of a
// function value out of such a slot leaked the closure — the `LinkedList<Object>`
// for-in and the `Dictionary<string, Object>` `.Values` for-in.
//
// THE RULE.
//
//   §28.11 (v0.361), *Collection element ownership*, the element slot policy:
//   a runtime-managed reference's slot is a SHARED-REFERENCE slot, and the
//   row "indexer-get / default iteration" answers "reference out" — the
//   reader takes a reference of its own and releases it at its scope end, so
//   the slot's reference may go back while the reader still holds the value.
//
//   §28.9 (v0.361), "Runtime-managed types": a function value is
//   runtime-managed — "Runtime management governs the *function value
//   itself* — the heap-allocated closure object that backs it" — and its
//   reference must be discharged exactly once, by the holder that lets go.
//
// THE DEFECT (MEASURED on the base, r30-c1 @ 5ab619548, 200 iterations,
// `bezelc --sanitize=address`): the iteration read is a LEND — the runtime
// records the hand-out (`bz_llist_node_value_ptr` -> `llist_lend`; the
// dictionary's `.Values` snapshot reads the paired value column). At the
// container's disposal the give-back sees the lent container and WITHHOLDS
// the reference the value always had (§28.9's rule: a lent value keeps, at
// worst, a reference it kept before the slot was paired — a leak, never a
// use-after-free). So:
//
//   SUMMARY: AddressSanitizer: 12800 byte(s) leaked in 200 allocation(s).
//
// — the closure's 64-byte cell, once per iteration.
//
// #10584 fixed the TERMINAL reads of the same slots (the dictionary's
// `Object`-typed value indexer get, the array-backed family's `First` /
// `Last` / `ElementAt`, the linked list's `First` / `Last` property): the
// reader takes a reference of its own and confirms the read through its
// `_tracked` twin (no lend recorded). The ITERATION read is a different read
// path — the linked list's node walk and the dictionary's `.Values` snapshot —
// and had neither half.
//
// ORACLE. `runAotChecked` (the CHECKED oracle: generated-code AddressSanitizer
// AND LeakSanitizer), so a leak fails the row. The rows loop 200 times, so
// the leak cannot hide under the sanitizer's noise.
//
// per §28.9, §28.11 (v0.361)

#include <string>

#include "support/aot_support.hpp"   // runAotChecked
#include "test_harness.hpp"

using bezel::test::runAotChecked;

namespace {
// The program's stdout when it compiled, ran to exit code 0 and no sanitizer
// (ASan or LSan) fired; a marker otherwise, so a leak (which the checked
// harness reports as a sanitizer firing) can never compare equal to an
// expectation.
std::string runCheckedOut(const std::string& prog) {
    auto r = runAotChecked(prog);
    if (!r.ran) return "<did-not-run>";
    if (r.exitCode != 0) return "<exit " + std::to_string(r.exitCode) + ">";
    return r.stdoutText;
}
}  // namespace

// THE ISSUE'S FIRST REPRO, verbatim (200 iterations): the `LinkedList<Object>`
// for-in reads the closure out of the paired element slot.
//
// Pre-fix: "12800 byte(s) leaked in 200 allocation(s)"; with the fix: clean,
// "400" (200 iterations of a closure that returns 2).
BEZEL_TEST(collection_slot_iteration_reader_10624,
           linked_list_object_iteration_reader_spec_28_11) {
    BEZEL_EXPECT_EQ(runCheckedOut(R"BZL(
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
      for var e in l do
        acc := acc + (e as () -> int)!();
      end for;
    end for;
    Console.Write(acc);
    return 0;
  end Main;
end Program;
)BZL"),
                     "400");
}

// THE ISSUE'S SECOND REPRO, verbatim (200 iterations): the
// `Dictionary<string, Object>` `.Values` for-in reads the closure out of the
// paired VALUE column.
//
// Pre-fix: "12800 byte(s) leaked in 200 allocation(s)"; with the fix: clean,
// "400".
BEZEL_TEST(collection_slot_iteration_reader_10624,
           dictionary_values_object_iteration_reader_spec_28_11) {
    BEZEL_EXPECT_EQ(runCheckedOut(R"BZL(
module P;
import System;
import System.Collections;
public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      using var d: Dictionary<string, Object> := new Dictionary<string, Object>();
      do
        var f: () -> int := lambda() => 2;
        d.Add("k", f);
      end;
      for var e in d.Values do
        acc := acc + (e as () -> int)!();
      end for;
    end for;
    Console.Write(acc);
    return 0;
  end Main;
end Program;
)BZL"),
                     "400");
}

// THE BOUNDARY CONTROL (green on the base AND with the fix; red under a
// plausible WRONG fix — see the commit body): the ARRAY-backed family's
// `Object`-typed for-in, which the #9543 lane-C PIN already covers (the
// container is pinned while the loop runs, so every give-back during the loop
// is a lent one). It must stay clean — a fix that ALSO armed the reader's own
// reference there would retain the closure a second time and never give it
// back (a leak), which this row catches.
BEZEL_TEST(collection_slot_iteration_reader_10624,
           control_array_object_iteration_stays_clean_spec_28_11) {
    BEZEL_EXPECT_EQ(runCheckedOut(R"BZL(
module P;
import System;
public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      using var a: Array<Object> := new Array<Object>();
      do
        var f: () -> int := lambda() => 2;
        a.Add(f);
      end;
      for var e in a do
        acc := acc + (e as () -> int)!();
      end for;
    end for;
    Console.Write(acc);
    return 0;
  end Main;
end Program;
)BZL"),
                     "400");
}

// THE OTHER BOUNDARY CONTROL (green on the base AND with the fix; red under a
// plausible WRONG fix — see the commit body): an `Object`-typed slot whose
// occupant is NOT a function value. §28.11's shared-reference slot holds a
// class instance, a string or a box exactly as it holds a function value, and
// only a function value's object view holds a reference the reader can own —
// so the reader's own reference is taken through the RUNTIME's occupant test
// and every other occupant is left alone. A fix that released the occupant
// unconditionally would corrupt that occupant's own count, which this row
// catches.
BEZEL_TEST(collection_slot_iteration_reader_10624,
           control_non_function_occupant_iteration_stays_clean_spec_28_11) {
    BEZEL_EXPECT_EQ(runCheckedOut(R"BZL(
module P;
import System;
import System.Collections;
public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      using var l: LinkedList<Object> := new LinkedList<Object>();
      do
        var s: Object := "not-a-closure";
        l.AddLast(s);
      end;
      for var e in l do
        acc := acc + e.ToString().Length;
      end for;
    end for;
    Console.Write(acc);
    return 0;
  end Main;
end Program;
)BZL"),
                     "2600");
}
