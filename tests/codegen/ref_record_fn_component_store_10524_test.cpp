// Codegen — issue #10524: a record's function-typed component passed `ref`
// beside a COPY of the record left the callee's store releasing the only
// reference the pair held — a heap-use-after-free.
//
// THE RULE.
//   §22.3 (v0.361), *`ref` local and field targets alias*: "A `ref` argument
//     naming a mutable local or writable field is a true alias: callee writes
//     are visible through the caller's location immediately" — the callee's
//     store replaces that location's value, releasing the value it displaces
//     (§28.9: a function value is released once, when its last holder lets
//     go).
//   §9.7 (v0.361), *Records and disposal*: "records support only copy
//     semantics", so a copy `var c := b;` is an INDEPENDENT value: a store
//     into one does not disturb the other.
//   §28.9 (v0.361), *Runtime-managed types*: a function value's closure object
//     is released exactly once, when its LAST holder lets go, and stays
//     callable while a holder holds it.
//
// THE DEFECT. The callee's store through the function-typed `ref` formal
// loaded the value the slot held, stored the new lambda and released the
// displaced value (`proto.ref.old`, the #9457 lowering) — correct for a slot
// that owns that reference. But the escape walk read the `ref` argument as a
// READ-OUT of the record's closure-bearing component and DECLINED the
// record's closure release for the whole family, so the component was a bare
// alias: the copy `var c := b;` took no reference of its own, and the
// callee's store released the ONE reference the pair held. The other record of
// the pair then read a freed cell.
//
// MEASURED on r30-c1 (the issue's base) with the issue's literal program
// verbatim (`scripts/agent_check.sh --probe --asan`): a heap-use-after-free —
// the closure freed by `bz_closure_release` (src/runtime/
// bezel_runtime_refcounting.cpp) and read again by `main`.
//
// THE FIX (caller side; LlvmBackend_Setup.cpp, the record escape walk's
// `walkCallArgs`). A `ref` argument that names a function-typed component of
// the tracked record (or of one of its copies) is a DISPLACEMENT, not a
// read-out: the callee's store replaces that location's value and releases the
// value it displaces, so the cell is not handed to anything that could outlive
// the record. The walk now exempts that access from the read-out that
// declines the closure release, so the record's component is a +1 slot
// (§28.9; §28.3.11 K8.1) and the copy takes a reference of its own — the
// callee's store then releases exactly the copy's own reference and the
// source's holder keeps its own. A copy that cannot hold a reference of its
// own still declines the release (a leak, never a free).
//
// THE ORACLE. `runAotChecked` (generated-code ASan + LSan): the program must
// compile, run to exit code 0 with NO sanitizer finding, and print the
// arithmetic it fixes (200 iterations, so LeakSanitizer fires). The loop
// amplifies: a one-shot release would hide under the sanitizer's noise.
//
// RED on the base: a heap-use-after-free (`bz_closure_release` frees the
// closure the source record's component still names).

#include <string>

#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAotChecked;

namespace {

// The program's stdout when it compiled, ran to exit code 0 and no sanitizer
// finding fired; a marker otherwise (a sanitizer abort produces no stdout, so
// it can never be mistaken for "printed the wrong value").
std::string runOut(const std::string& prog) {
    auto r = runAotChecked(prog);
    if (!r.ran) return "<did-not-run>";
    if (r.exitCode != 0) return "<exit " + std::to_string(r.exitCode) + ">";
    return r.stdoutText;
}

}  // namespace


// #10524: a record's function-typed component passed `ref` (`Mut(ref c.F)`)
// beside a copy of the record (`var c := b;`) — the callee's store released
// the cell the other record of the pair still named (§22.3 / §9.7 / §28.9,
// v0.361). The issue's literal repro, 200 iterations. Each iteration:
// `c.F(1)` = 6 (the lambda the callee stored) and `b.F(1)` = 2 (the lambda the
// source record still holds), so 8 per iteration, 1600 in total.
static const char* k_ref_record_fn_component_beside_a_copy_keeps_both_alive =
    R"BZL(
module P;
import System;

record B1
  public F: (int) -> int := lambda(x: int) => x + 1;
end B1;

public class Program
  public static method Mut(ref f: (int) -> int)
    f := lambda(x: int) => x + 5;
  end Mut;

  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      var b := new B1();
      b.F := lambda(x: int) => x + 1;
      var c := b;
      Mut(ref c.F);
      acc := acc + c.F(1) + b.F(1);
    end;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_ref_record_fn_component_store_10524,
           ref_record_fn_component_beside_a_copy_keeps_both_alive_spec_22_3_9_7_28_9_v0_361) {
    BEZEL_EXPECT_EQ(
        runOut(k_ref_record_fn_component_beside_a_copy_keeps_both_alive),
        "1600\n");
}
