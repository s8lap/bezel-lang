// #9543 design note step P0.1 (§28.9, §28.11, v0.361): a function value
// stored at an `Object` element slot is forwarded ONCE.
//
// THE RULE. §28.9 (v0.361) puts function values in the runtime-managed tier:
// "the type's lifetime is managed by the runtime without user involvement".
// §28.11's element-slot policy gives a runtime-managed reference the same rule
// in every collection family: the slot stores the reference, a removal removes
// it, and the collection gives it back invisibly. So a fresh lambda stored
// into an `Array<Object>`, a `Dictionary<Object, V>` key or a
// `LinkedList<Object>` stays callable after it is read back out and the
// container is cleared.
//
// THE DEFECT PINNED. The store of a fresh function value at an `Object`
// element slot is consumed twice by the lowering: the `Object`-position keep
// (keepFnValueAtObjectScan) forwards the producer's statement temp, and then
// the store hand-off (emitSeqObjFnStoreHandoff, emitDictObjFnStoreHandoff,
// emitLlistObjFnStoreHandoff) forwards the same temp again. The run-time
// effect is benign (the second forward is a second null store into the same
// slot, and the hand-off adopts the reference the keep holds), but it is two
// consumers of one +1. From step P0.1 the forward-at-most-once invariant
// (design note 2.4, invariant 4) is checked at emission time, and it reports
// this as an internal error: the program no longer compiles. The fix makes the
// hand-off TAKE OVER the reference the keep already holds instead of
// forwarding the temp again.
//
// RED on the P0.1 vocabulary commit without the fix: each program is refused
// with "internal: managed-value invariant violated: a cleanup is forwarded
// twice". (On `r30-c1` before P0.1 there is no check. The Array and the
// Dictionary rows are clean under ASan there, so they are `runAotChecked`
// rows. Every `LinkedList<Object>` store of a fresh lambda leaks the closure
// on that base, the #9543 class this step does not change, so that row is a
// `runAot` row that pins the compile and the output.) Each row exercises one
// of the three hand-offs; reverting that hand-off's take-over turns its row red.
//
// Expected output, from the programs' own arithmetic: T(k) returns k (Array,
// LinkedList) or 1 + k (Dictionary: its Count is 1); the sum over k = 0..199
// is 19900, or 19900 + 200 = 20100.

#include <string>

#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

template <typename R>
std::string outOf(const R& r) {
    if (!r.ran) return "<did-not-run>";
    if (r.exitCode != 0) return "<exit " + std::to_string(r.exitCode) + ">";
    return r.stdoutText;
}

}  // namespace

// The rule corpus case s28_9_5402: `Array<Object>.Add` of a fresh lambda.
BEZEL_TEST(codegen_managed_value_forward_once_9543, ArrayOfObjectAddOfFreshLambdaIsForwardedOnce) {
    const char* prog = R"BZL(
module M;
import System;
type Fn := () -> int;
public class Program
  static method T(k: int): int
    var s: Array<Object> := new Array<Object>();
    s.Add(lambda() => k);
    var g := s.First();
    s.Clear();
    return (g as Fn)!();
  end T;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      t := t + Program.T(i);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";
    BEZEL_EXPECT_EQ(outOf(runAotChecked(prog)), "19900\n");
}

BEZEL_TEST(codegen_managed_value_forward_once_9543, DictionaryObjectKeyAddOfFreshLambdaIsForwardedOnce) {
    const char* prog = R"BZL(
module M;
import System;
type Fn := () -> int;
public class Program
  static method T(k: int): int
    var d: Dictionary<Object, int> := new Dictionary<Object, int>();
    d.Add(lambda() => k, 7);
    return d.Count + k;
  end T;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      t := t + Program.T(i);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";
    BEZEL_EXPECT_EQ(outOf(runAotChecked(prog)), "20100\n");
}

BEZEL_TEST(codegen_managed_value_forward_once_9543, LinkedListOfObjectAddLastOfFreshLambdaIsForwardedOnce) {
    const char* prog = R"BZL(
module M;
import System;
type Fn := () -> int;
public class Program
  static method T(k: int): int
    var s: LinkedList<Object> := new LinkedList<Object>();
    _ := s.AddLast(lambda() => k);
    var g := s.First!;
    s.Clear();
    return (g as Fn)!();
  end T;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      t := t + Program.T(i);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";
    BEZEL_EXPECT_EQ(outOf(runAot(prog)), "19900\n");
}

// The second double forward the P0.1 check found: a block-bodied method whose
// declared return type is `Object` returns a fresh function value. The
// `return` forwards the producer's statement temp to the caller (the return
// slot holds +1), and the `Object`-return keep (mintDynFnvalReturnRef ->
// keepFnValueAtObjectReturn) forwards the same temp again: two consumers of
// one +1 (at run time a second null store into the temp's slot). The keep
// now sees that the return slot already holds the reference. The caller's
// `?? "r"` at `Object` is what makes `Pick` a non-minting method, so its
// return goes through the keep (the shape of
// function_value_at_object_spec_12_7_5978's `Co`). RED on the P0.1 commits
// without this fix: "internal: managed-value invariant violated: a cleanup is
// forwarded twice". The program leaks the closure on `r30-c1` (15200 B in 600
// allocations over 200 calls, the #9543 class this step does not change), so
// this is a `runAot` row that pins the compile and the output: Co(i) applied
// to 1 is 1 + i, and the sum over i = 0..199 is 200 + 19900 = 20100.
BEZEL_TEST(codegen_managed_value_forward_once_9543, ObjectReturnOfFreshLambdaIsForwardedOnce) {
    const char* prog = R"BZL(
module M;
import System;
type Fn := (int) -> int;
public class Program
  static method Pick(k: int): Object
    return lambda(x: int) => x + k;
  end Pick;
  static method Co(k: int): Object => Program.Pick(k) ?? "r";
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      t := t + (Program.Co(i) as Fn)!(1);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";
    BEZEL_EXPECT_EQ(outOf(runAot(prog)), "20100\n");
}
