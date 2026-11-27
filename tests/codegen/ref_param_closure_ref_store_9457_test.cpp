// Codegen — issue #9457: a callee that stores a BORROW of a source field
// into the CALLER's `ref` slot of function type left that slot naming a
// closure nobody owns — a heap-use-after-free.
//
// THE RULE.
//   §22.3 (v0.360), *`ref` local and field targets alias*:
//     "A `ref` argument naming a mutable local or writable field is a true
//     alias: callee writes are visible through the caller's location
//     immediately."
//   §28.3 (v0.360), *Function-typed holders*: a location reached through a
//     `ref` or `out` parameter is one of the holders of a function value.
//   §28.3.1 (v0.360) rule 5 *Atoms*:
//     "Reads of storage lend: a field, property, indexer, or slot read is a
//     borrow whose source is the storage's holder."
//   §28.9 (v0.360), *Runtime-managed types*: a function value is
//     runtime-managed, so every reference to one is given back exactly once.
//
// THE DEFECT. The callee's `x := src.F` through a function-typed `ref`
// parameter was a PLAIN store: it took NO reference of its own to the value
// it stored. The caller's slot therefore held a pointer it did not own, and
// the value's REAL owner — the source field's holder — freed the closure
// while the slot still named it. MEASURED on r30-c1 (074c06533) with the
// issue's literal program verbatim (`scripts/agent_check.sh --probe --asan`):
// a heap-use-after-free — the closure `Bump` allocated is freed by
// `bz_closure_release` (the source field's store releasing the value it
// displaces) while the caller's `ref` slot still names it, and `main` then
// reads the freed cell.
//
// THE FIX (callee side; LlvmBackend_Setup.cpp, `lowerClosureRefParamStore`).
// The closure twin of `lowerStringRefParamStore` (#2321), which the closure
// family was MISSING: a store through a function-typed `ref` parameter takes
// the aliased slot's OWN reference to the value it stores — load-old →
// retain-or-transfer-new → store-new → release-old — exactly as a direct
// `a.F := b.F` does (`lowerClosureFieldStore`) and as a local-slot
// reassignment does (`lowerClosureLocalReassign`). A +1 PRODUCER (a lambda,
// a method reference) is TRANSFERRED; a BORROW (a field read) is RETAINED,
// so the slot owns a reference of its own and the source's holder keeps its
// own.
//
// THE TWO DISCIPLINES NEVER BOTH FIRE. The caller-side transfer (#9249's
// `recordClosureFieldRefArg` / `finishClosureFieldRefArgs`) already gives a
// class-field slot its own reference — but only for a callee whose body is a
// run of `x := p.G` stores, and it runs AFTER the call, so it cannot save a
// borrow whose source the callee invalidates WHILE it runs (this issue's
// shape). The callee-side store therefore DECLINES for exactly the callees
// the caller-side transfer admits (`refClosureParamStoresOnlyArgFieldBorrows`
// — the transfer's own predicate), so one store is never counted twice.
//
// THE ROWS (oracle: `runAotChecked` — generated-code ASan + LSan on).
//   1. the issue's literal repro, verbatim: RED on r30-c1 (heap-use-after-
//      free, exit 1, no stdout); GREEN and leak-free with the fix.
//   2. the same store from a callee the caller-side transfer does NOT cover
//      (its body is not a run of `x := p.G` stores): RED on r30-c1 (the
//      over-release abort, exit 134); GREEN with the fix. This row is the
//      issue's shape minus the source replacement — the callee-side store is
//      what the whole fix is.
//   3. BOUNDARY CONTROL: the STRING twin of the same store (`ref s: string`,
//      #2321) — GREEN on r30-c1 and with the fix; it pins that the closure
//      family now behaves like the string family it was missing.
//   4. BOUNDARY CONTROL: the SUMMARISED callee (a body of nothing but
//      `x := p.G` stores) — GREEN on r30-c1 and with the fix; it pins that
//      the caller-side transfer still owns that shape (the callee-side store
//      stands down, so no reference is counted twice).
//
// The `out` spelling of the same store is NOT here: the `out` recipient's
// discharge (the caller's slot taking ownership of the value the callee
// stored) does not exist for function-typed values yet — that is #9111's
// family, and the `out` twin of this defect is filed with the campaign
// label.

#include <string>

#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAotChecked;

namespace {

// The program's stdout when it compiled, ran to exit code 0 and no memory
// error fired; a marker otherwise. The exit code is asserted too, because a
// program that aborted on the over-release guard — or died on the
// use-after-free — produces no stdout at all and would otherwise be
// indistinguishable from "printed the wrong value".
std::string runOut(const std::string& prog) {
    auto r = runAotChecked(prog);
    if (!r.ran) return "<did-not-run>";
    if (r.exitCode != 0) return "<exit " + std::to_string(r.exitCode) + ">";
    return r.stdoutText;
}

// The issue's repro, verbatim (issue #9457's own program).
const char* kIssueRepro = R"BZL(
module M;
import System;
public class Hold
  public F: () -> int;
  public constructor(n: int) F := lambda() => n; end constructor;
end Hold;
public class Program
  public static cnt: int;
  public static method Bump(h: Hold): bool
    cnt := cnt + 1;
    var n := cnt;
    h.F := lambda() => n + 100;
    return n mod 3 <> 0;
  end Bump;
  public static method Many(ref x: () -> int, src: Hold)
    while Bump(src) do x := src.F; end while;
  end Many;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      var a := new Hold(1); var b := new Hold(2);
      Many(ref a.F, b);
      sum := sum + a.F() + b.F();
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
)BZL";

// The SAME store, from a callee the caller-side transfer does not cover:
// its body reads the source field once into a local before the store, so it
// is not a run of `x := p.G` stores and the caller emits no transfer. The
// callee does NOT replace the source field — the borrow's owner is the
// source's holder, which releases the closure when the source object is
// disposed, while the caller's slot still names it.
const char* kNonReplacingCallee = R"BZL(
module M;
import System;
public class Hold
  public F: () -> int;
  public constructor(n: int) F := lambda() => n; end constructor;
end Hold;
public class Program
  public static method Put(ref x: () -> int, src: Hold)
    var t := src.F;
    x := src.F;
  end Put;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      var a := new Hold(1); var b := new Hold(2);
      Put(ref a.F, b);
      sum := sum + a.F() + b.F();
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
)BZL";

// BOUNDARY CONTROL: the STRING twin of the same store (#2321's
// `lowerStringRefParamStore`) — the closure family was MISSING its twin, so
// this row pins that the two now agree.
const char* kStringControl = R"BZL(
module M;
import System;
public class Program
  public static method Bump(ref s: string, t: string) s := s + t; end Bump;
  public static method Main(): int
    var n := 0;
    for var i in 0 ..< 200 do
      var s := "a";
      Bump(ref s, "b");
      n := n + s.Length;
    end for;
    Console.WriteLine(n);
    return 0;
  end Main;
end Program;
)BZL";

// BOUNDARY CONTROL: the SUMMARISED callee — the shape the CALLER-side
// transfer (#9249) owns. The callee-side store stands down for it, so the
// caller's slot still takes its reference exactly once (no leak, no
// over-release).
const char* kSummarisedCallee = R"BZL(
module M;
import System;
public class Hold
  public F: () -> int;
  public constructor(n: int) F := lambda() => n; end constructor;
end Hold;
public class Program
  public static method Copy(ref x: () -> int, src: Hold) x := src.F; end Copy;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      var a := new Hold(1); var b := new Hold(2);
      Copy(ref a.F, b);
      sum := sum + a.F() + b.F();
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
)BZL";

}  // namespace

// Issue #9457's own program. On r30-c1 it dies with a heap-use-after-free
// (the closure `Bump` allocated is freed by the source field's store while
// the caller's `ref` slot still names it) and prints nothing. With the fix
// the slot owns a reference of its own, the program prints its sum and is
// leak-free (each closure is released exactly once, §28.9).
BEZEL_TEST(codegen_ref_param_closure_ref_store_9457,
           issue_repro_ref_slot_store_keeps_the_borrow_alive_spec_22_3_28_3_28_9) {
    BEZEL_EXPECT_EQ(runOut(kIssueRepro), "160400\n");
}

// The same store from a callee the caller-side transfer does not cover: the
// caller's slot takes its own reference to the stored borrow, so the source
// holder's release cannot free the closure the slot still names.
BEZEL_TEST(codegen_ref_param_closure_ref_store_9457,
           non_replacing_callee_function_typed_ref_slot_store_closure_release_spec_22_3_28_9) {
    BEZEL_EXPECT_EQ(runOut(kNonReplacingCallee), "800\n");
}

// BOUNDARY CONTROL: the string twin of the same store (#2321) — unchanged.
BEZEL_TEST(codegen_ref_param_closure_ref_store_9457,
           string_typed_ref_slot_control_stays_leak_free_spec_22_3_28_9) {
    BEZEL_EXPECT_EQ(runOut(kStringControl), "400\n");
}

// BOUNDARY CONTROL: the summarised callee — the caller-side transfer (#9249)
// still owns that shape, so the callee-side store stands down and no
// reference is counted twice.
BEZEL_TEST(codegen_ref_param_closure_ref_store_9457,
           summarised_callee_ref_slot_control_keeps_the_caller_transfer_spec_22_3_28_9) {
    BEZEL_EXPECT_EQ(runOut(kSummarisedCallee), "800\n");
}
