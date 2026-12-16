// Regression tests for issue #10761 — the sibling arms of #10620. An
// inline-array literal at a RETURN position, a FIELD initializer (instance and
// static) or an ARGUMENT position stored an integer->floating or
// float->double element's SOURCE bits (`return [5000000000L, 1L];` at a
// `[2]double` return type read 2.47e-314; `public data: [2]double :=
// [0.1f, 0.5f];` read 5.12e-315). Every arm kept an integer-only SExt/Trunc
// fallback; they now all call `coerceArrayElementToElementType`, the one
// helper the local-decl arm (#10620) and the heap literal paths use.
//
// Cite: spec §5.1 (implicit numeric conversion), §15.4 (per-element
// conversion to the target element type), §15.1 (inline arrays), v0.361.
// Related: #10620, #10535, #10570.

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

// RETURN position: long, float and int sources at a `[N]double` return type.
// FAIL-WITHOUT (base): 2.47e-314-class garbage.
BEZEL_TEST(inline_array_literal_arms_numeric_element_10761,
           return_position_converts_long_float_int_to_double_spec_5_1) {
    const JitResult r = runAotChecked(R"BZ(
module Repro;
public class Program
  public static method A(): [2]double
    return [5000000000L, 1L];
  end A;
  public static method B(): [2]double
    return [0.1f, 0.5f];
  end B;
  public static method C(i: int, l: long, f: float): [3]double
    return [i, l, f];
  end C;
  public static method Main(): int
    var a := A();
    var b := B();
    var c := C(7, 5000000000L, 0.5f);
    Console.WriteLine(a[0].ToString());
    Console.WriteLine(a[1].ToString());
    Console.WriteLine(b[0].ToString());
    Console.WriteLine(b[1].ToString());
    Console.WriteLine(c[0].ToString());
    Console.WriteLine(c[1].ToString());
    Console.WriteLine(c[2].ToString());
    return 0;
  end Main;
end Program;
)BZ");
    ranAndPrinted(r, "5e+09\n1\n0.10000000149011612\n0.5\n7\n5e+09\n0.5\n");
}

// FIELD initializer (instance and static): float, long and int sources.
// FAIL-WITHOUT (base): 5.12e-315-class garbage.
BEZEL_TEST(inline_array_literal_arms_numeric_element_10761,
           field_initializer_converts_float_long_int_to_double_spec_5_1) {
    const JitResult r = runAotChecked(R"BZ(
module Repro;
public class Box
  public data: [2]double := [0.1f, 0.5f];
  public data2: [2]double := [5000000000L, 1L];
  public data3: [2]float := [3, 4];
  public static shared: [2]double := [5000000000L, 7];
end Box;
public class Program
  public static method Main(): int
    var b := new Box();
    Console.WriteLine(b.data[0].ToString());
    Console.WriteLine(b.data[1].ToString());
    Console.WriteLine(b.data2[0].ToString());
    Console.WriteLine(b.data2[1].ToString());
    Console.WriteLine(b.data3[1].ToString());
    Console.WriteLine(Box.shared[0].ToString());
    Console.WriteLine(Box.shared[1].ToString());
    return 0;
  end Main;
end Program;
)BZ");
    ranAndPrinted(r, "0.10000000149011612\n0.5\n5e+09\n1\n4\n5e+09\n7\n");
}

// ARGUMENT position: a literal passed to a `[N]double` parameter.
BEZEL_TEST(inline_array_literal_arms_numeric_element_10761,
           argument_position_converts_long_float_to_double_spec_5_1) {
    const JitResult r = runAotChecked(R"BZ(
module Repro;
public class Program
  public static method Show(a: [2]double): int
    Console.WriteLine(a[0].ToString());
    Console.WriteLine(a[1].ToString());
    return 0;
  end Show;
  public static method Main(): int
    Show([5000000000L, 1L]);
    Show([0.1f, 0.5f]);
    return 0;
  end Main;
end Program;
)BZ");
    ranAndPrinted(r, "5e+09\n1\n0.10000000149011612\n0.5\n");
}

// OVER-REACH CONTROL (one of the two allowed): string elements at a return
// position and a field initializer are untouched by the numeric conversion,
// and nothing leaks over 200 iterations under the checked (ASan/LSan) oracle.
// Red under a plausible wrong fix that converts/reinterprets non-numeric
// elements.
BEZEL_TEST(inline_array_literal_arms_numeric_element_10761,
           string_elements_unchanged_return_and_field_200x_spec_28_3) {
    const JitResult r = runAotChecked(R"BZ(
module Repro;
public class Holder
  public names: [2]string := ["a", "b"];
end Holder;
public class Program
  public static method Mk(s: string): [2]string
    return [s, "z"];
  end Mk;
  public static method Main(): int
    var n: int := 0;
    for var i in 0..<200 do
      var h := new Holder();
      var m := Mk("q");
      n := n + h.names[0].Length + m[0].Length + m[1].Length;
    end for;
    Console.WriteLine(n);
    return 0;
  end Main;
end Program;
)BZ");
    ranAndPrinted(r, "600\n");
}
