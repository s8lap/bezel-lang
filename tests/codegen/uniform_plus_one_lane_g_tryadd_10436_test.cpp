// #10436 (#9543 lane G): a closure passed to `Dictionary<int, Object>.TryAdd`
// on a PRESENT key leaks the Object-scan keep's reference.
//
// THE RULE. §28.9 (v0.361), *Runtime-managed types*: a function value is runtime-managed, so its
// closure object is released exactly once when its last holder lets go and stays callable while a
// holder holds it. stdlib §4.8 (v0.361), `Dictionary<K, V>.TryAdd(key: K, value: V): bool`
// (the "Try shape" of the collection surface): "false and no mutation if the key is present" — the
// table is left untouched, so the value is NOT TAKEN and stays the caller's. A built-in
// collection's `Object` VALUE slot is never COMPARED — only the KEY is probed — so a value that is
// not taken must leave no reference of its own behind.
//
// THE ORACLE. `runAotChecked` (generated-code ASan + LSan): a row passes iff the program runs to
// exit code 0 with no sanitizer finding and prints the hand-derived total. Each loop runs 200
// times so a per-call leak fires (LSan's *reachable at exit* noise needs the amplification).
//
// Both rows are RED on r30-c1 without the fix (LeakSanitizer, 600 allocations) and GREEN with it.

#include <string>

#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAotChecked;

namespace {

// The program's stdout when it compiled, ran to exit code 0 and no memory error fired; a
// marker otherwise (a sanitizer abort produces no stdout).
std::string runOut(const std::string& prog) {
    auto r = runAotChecked(prog);
    if (!r.ran) return "<did-not-run>";
    if (r.exitCode != 0) return "<exit " + std::to_string(r.exitCode) + ">";
    return r.stdoutText;
}

}  // namespace

// The issue's own repro (#10436): a closure LOCAL the body reassigns is passed as the `Object`
// VALUE of `Dictionary<int, Object>.TryAdd` for a key that is already present, so `TryAdd` returns
// false and stores nothing. Before the fix the call site kept a reference of its own for the
// scanned argument — a reference the store would have handed to the slot — and with no store
// nothing gave it back: one closure leaked per call (600 allocations over 200 calls).
// Total: sum over i<200 of 5 (the value already in the table) + 0 (TryAdd returned false) + 7
// (the reassignment's value) = 200 * 12 = 2400.
static const char* k_tryadd_reassigned_closure_local_to_an_object_dictionary_value_on_a_present_key =
    R"BZL(
module M;
import System;
type Fn := () -> int;
public class Program
  public static method Mk(n: int): Fn return lambda() => n; end Mk;
  public static method Main(): int
    var total := 0;
    for var i in 0 ..< 200 do
      var f := Mk(i);
      var d := new Dictionary<int, Object>();
      d.Add(1, Mk(5));
      var c := d.TryAdd(1, f);
      f := Mk(7);
      total := total + (d[1] as Fn)!() + (if c then 100 else 0) + f();
    end for;
    Console.WriteLine(total); return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_g_tryadd_10436,
           reassigned_closure_local_tryadded_to_an_object_dictionary_value_on_a_present_key_is_released_once_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(
        runOut(k_tryadd_reassigned_closure_local_to_an_object_dictionary_value_on_a_present_key),
        "2400\n");
}

// The producer twin of the row above: the value is a FRESH producer (`Mk(i)`, a statement temp)
// rather than a local, so the reference that leaked was the producer's own — the scan keep stole
// the temp, and with no store nothing gave the producer's reference back either. A fix that
// released only a LOCAL's reference would leave this row red.
// Total: sum over i<200 of 5 (the value already in the table) + 0 (TryAdd returned false)
// = 200 * 5 = 1000.
static const char* k_tryadd_fresh_closure_producer_to_an_object_dictionary_value_on_a_present_key =
    R"BZL(
module M;
import System;
type Fn := () -> int;
public class Program
  public static method Mk(n: int): Fn return lambda() => n; end Mk;
  public static method Main(): int
    var total := 0;
    for var i in 0 ..< 200 do
      var d := new Dictionary<int, Object>();
      d.Add(1, Mk(5));
      var c := d.TryAdd(1, Mk(i));
      total := total + (d[1] as Fn)!() + (if c then 100 else 0);
    end for;
    Console.WriteLine(total); return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_g_tryadd_10436,
           fresh_closure_producer_tryadded_to_an_object_dictionary_value_on_a_present_key_is_released_once_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(
        runOut(k_tryadd_fresh_closure_producer_to_an_object_dictionary_value_on_a_present_key),
        "1000\n");
}
