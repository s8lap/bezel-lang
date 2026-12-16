// Regression test for issue #10656 — a record's function-typed component
// passed `out` beside a copy of the record: the callee's store released the
// cell the other record still named (heap-use-after-free).
//
// THE RULE. §22.3 (v0.361), *Parameter modifiers*: an `out` argument names an
// assignable location, and "the callee must assign every `out` parameter on
// every normal-completion (return) path"; the store replaces the location's
// value. §9.7 (v0.361): "records support only copy semantics", so `var c :=
// b;` is an independent value. §28.9 (v0.361), *Runtime-managed types*: a
// function value is released once, when its last holder lets go.
//
// THE DEFECT. The record escape walk read `Mut(out c.F)` as a READ-OUT of the
// copy's closure-bearing component and declined the family's closure
// release, so the copy took no reference of its own; the callee's `out` store
// (load-old, store-new, release-old) then released the one reference the pair
// held. MEASURED on r30-c1: a heap-use-after-free in `main`. The `ref`
// spelling of the same shape is #10524's, fixed by counting the argument as a
// DISPLACEMENT; the fix extends that arm to `out`.
//
// ORACLE. `runAotChecked` (generated-code ASan + LSan), 200 iterations: the
// row asserts the exact output and that nothing leaked, so neither the
// use-after-free nor a trade of it for a leak can pass.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAotChecked;

// The issue's repro, verbatim: each iteration `c.F(1)` = 6 (the callee's
// lambda) and `b.F(1)` = 2 (the source keeps its own), 200 x 8 = 1600.
BEZEL_TEST(record_fn_component_out_arg_10656,
           out_argument_naming_a_copys_fn_component_releases_only_the_copys_reference_spec_22_3_9_7_28_9) {
    const std::string src =
        "module P; "
        "import System; "
        "record B1 "
        "  public F: (int) -> int := lambda(x: int) => x + 1; "
        "end B1; "
        "public class Program "
        "  public static method Mut(out f: (int) -> int) "
        "    f := lambda(x: int) => x + 5; "
        "  end Mut; "
        "  public static method Main(): int "
        "    var acc := 0; "
        "    for var i in 0..<200 do "
        "      var b := new B1(); "
        "      b.F := lambda(x: int) => x + 1; "
        "      var c := b; "
        "      Mut(out c.F); "
        "      acc := acc + c.F(1) + b.F(1); "
        "    end; "
        "    Console.WriteLine(acc); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAotChecked(src);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "1600\n");
}
