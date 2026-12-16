// Regression tests for issue #10620 — a LOCAL inline-array literal whose
// elements need a §5.1 integer->floating or float->double conversion stored
// each element's SOURCE bits into the `double` / `float` slot.
//
// THE ISSUE'S OWN REPRO (v0.361, §5.1 / §15.4 / §15.1):
//
//     var a: [2]double := [5000000000L, 1L];   // read back 2.470328229e-314
//     var b: [2]double := [0.1f, 0.5f];        // read back 6.9e-310
//
// MEASURED on the base (r30-c1, b2b4794f8): `[2]double := [i, l, f]` over an
// `int`, a `long` and a `float` read 2.47e-314 / -4.8e-195 / -2.6e-40-class
// garbage; `[2]float := [i, 3]` read 1e-44 / 4e-45 (the int bits).
//
// THE RULE. §15.4: each element of a collection literal is converted to the
// target element type before it is stored; §5.1 admits int->long, int->float,
// int->double, long->double and float->double implicitly. §15.1 gives the
// inline array `[N]T` that target.
//
// THE FIX (`lowerLocalDecl`'s inline-array literal arm): the element goes
// through `coerceArrayElementToElementType`, the ONE helper the heap
// collection literal paths already use (#10535 / #10570), instead of the
// integer-only SExt/Trunc fallback.
//
// Cite: spec §5.1, §15.4, §15.1, v0.361. Related: #10535, #10570, #10589.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::checkedToolchainSkipped;
using bezel::test::runAotChecked;

namespace {
void ranAndPrinted(const JitResult& r, const std::string& expected) {
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, expected);
}
}  // namespace

// THE ISSUE'S OWN REPRO, literal source elements: long and float literals at
// `[N]double`.
// FAIL-WITHOUT (base): 2.470328229e-314 / 6.949...e-310 garbage.
BEZEL_TEST(local_inline_array_literal_numeric_element_10620,
           issue_repro_double_array_from_long_and_float_literals_spec_5_1) {
    const JitResult r = runAotChecked(R"BZ(
module Repro;
public class Program
  public static method Main(): int
    var a: [2]double := [5000000000L, 1L];
    Console.WriteLine(a[0].ToString());
    Console.WriteLine(a[1].ToString());
    var b: [2]double := [0.1f, 0.5f];
    Console.WriteLine(b[0].ToString());
    Console.WriteLine(b[1].ToString());
    return 0;
  end Main;
end Program;
)BZ");
    ranAndPrinted(r,
                  "5e+09\n1\n0.10000000149011612\n0.5\n");
}

// Non-literal sources (an `int`, a `long`, a `float` local) at `[N]double`,
// and an `int` source at `[N]float`: the conversion is by the element's own
// type, not by a literal-folding rule.
// FAIL-WITHOUT (base): the source bits read back as a denormal / garbage.
BEZEL_TEST(local_inline_array_literal_numeric_element_10620,
           variable_int_long_float_sources_at_double_and_float_spec_5_1) {
    const JitResult r = runAotChecked(R"BZ(
module Repro;
public class Program
  public static method Main(): int
    var i: int := 7;
    var l: long := 5000000000L;
    var f: float := 0.5f;
    var c: [3]double := [i, l, f];
    Console.WriteLine(c[0].ToString());
    Console.WriteLine(c[1].ToString());
    Console.WriteLine(c[2].ToString());
    var d: [2]float := [i, 3];
    Console.WriteLine(d[0].ToString());
    Console.WriteLine(d[1].ToString());
    return 0;
  end Main;
end Program;
)BZ");
    ranAndPrinted(r, "7\n5e+09\n0.5\n7\n3\n");
}
