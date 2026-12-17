// Regression tests for issue #10765 -- the inline-array literal arms #10761 did
// not reach. A literal assigned (`F := [..]`, `obj.Prop := [..]`,
// `this.Prop := [..]`, `x := [..]`), spliced into a record construction or a
// `with`, handed to a user `FromCollectionLiteral(ReadOnlyArraySpan<double>)`,
// or a SCALAR stored into an element (`x[0] := 5000000000L`) kept the source
// bits at a `double` element (2.47e-314-class output; the user factory read 8
// bytes from a 4-byte slot: ASan stack-buffer-overflow in `bz_array_add`).
// Every arm now calls `coerceArrayElementToElementType`, the one helper.
//
// Cite: spec section 5.1 (implicit numeric conversion), 15.4 (per-element
// conversion to the target element type), 15.4.1, 15.1, v0.361.
// Related: #10620, #10761.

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

BEZEL_TEST(inline_array_literal_remaining_arms_10765,
           assignment_statements_and_element_store_convert_to_double) {
    const JitResult r = runAotChecked(R"BZ(
module Repro;
public class Box
  public F: [2]double;
  public property Prop: [2]double;
  public constructor() F := [0.0, 0.0]; Prop := [0.0, 0.0]; end constructor;
  public method SetP() Prop := [5000000000L, 1L]; end SetP;
  public method SetF() F := [5000000000L, 1L]; end SetF;
  public method SetThisP() this.Prop := [5000000000L, 1L]; end SetThisP;
end Box;
public class Program
  public static method Main(): int
    var b := new Box();
    b.SetP();   Console.WriteLine("SetP " + b.Prop[0].ToString());
    b.SetF();   Console.WriteLine("SetF " + b.F[0].ToString());
    b.SetThisP(); Console.WriteLine("this.P " + b.Prop[0].ToString());
    b.F := [5000000000L, 1L]; Console.WriteLine("b.F " + b.F[0].ToString());
    var x: [2]double := [0.0, 0.0];
    x := [5000000000L, 1L]; Console.WriteLine("local " + x[0].ToString());
    x[0] := 5000000000L; Console.WriteLine("elem " + x[0].ToString());
    b.Prop := [5000000000L, 1L]; Console.WriteLine("b.Prop " + b.Prop[0].ToString());
    return 0;
  end Main;
end Program;
)BZ");
    ranAndPrinted(r, "SetP 5e+09\nSetF 5e+09\nthis.P 5e+09\nb.F 5e+09\nlocal 5e+09\nelem 5e+09\nb.Prop 5e+09\n");
}

BEZEL_TEST(inline_array_literal_remaining_arms_10765,
           record_construction_converts_to_double) {
    const JitResult r = runAotChecked(R"BZ(
module Repro;
public class Holder
  public d: [2]double;
  public constructor(x: [2]double) d := x; end constructor;
end Holder;
public record Rec2(A: [2]double);
public class Program
  public static method Main(): int
    var r := new Rec2([5000000000L, 1L]);
    Console.WriteLine(r.A[0].ToString());
    Console.WriteLine(r.A[1].ToString());
    var r2 := new Rec2([0.1f, 0.5f]);
    Console.WriteLine(r2.A[0].ToString());
    var r4 := new Rec2([3, 4]);
    Console.WriteLine(r4.A[1].ToString());
    return 0;
  end Main;
end Program;
)BZ");
    ranAndPrinted(r, "5e+09\n1\n0.10000000149011612\n4\n");
}

BEZEL_TEST(inline_array_literal_remaining_arms_10765,
           with_replacement_converts_to_double) {
    const JitResult r = runAotChecked(R"BZ(
module Repro;
public record Rec2(A: [2]double, N: int);
public class Program
  public static method Main(): int
    var r := new Rec2([1.0, 2.0], 1);
    var w := r with (A := [5000000000L, 1L]);
    Console.WriteLine(w.A[0].ToString());
    Console.WriteLine(w.A[1].ToString());
    var w2 := r with (A := [0.1f, 0.5f]);
    Console.WriteLine(w2.A[0].ToString());
    var w3 := r with (A := [3, 4]);
    Console.WriteLine(w3.A[1].ToString());
    return 0;
  end Main;
end Program;
)BZ");
    ranAndPrinted(r, "5e+09\n1\n0.10000000149011612\n4\n");
}

BEZEL_TEST(inline_array_literal_remaining_arms_10765,
           user_from_collection_literal_span_element_converts) {
    const JitResult r = runAotChecked(R"BZ(
module Repro;
public class Bag
  public D: double;
  public static method FromCollectionLiteral(items: ReadOnlyArraySpan<double>): owned Bag
    return new Bag(items[0], items[1]);
  end FromCollectionLiteral;
  public constructor(a: double, b: double) D := a + b * 1000.0; end constructor;
end Bag;
public class Program
  public static method Main(): int
    using var b: Bag := [5000000000L, 1L];
    Console.WriteLine(b.D.ToString());
    using var c: Bag := [0.5f, 1];
    Console.WriteLine(c.D.ToString());
    using var d: Bag := [3, 4];
    Console.WriteLine(d.D.ToString());
    return 0;
  end Main;
end Program;
)BZ");
    ranAndPrinted(r, "5000001000\n1000.5\n4003\n");
}

// Pins the #10761 property-setter and omitted-default-argument arms.
BEZEL_TEST(inline_array_literal_remaining_arms_10765,
           block_property_setter_and_default_argument_convert_to_double) {
    const JitResult r = runAotChecked(R"BZ(
module Repro;
public class Box
  private _a: [2]double;
  public property A: [2]double
    get => _a;
    set => do _a := value; end;
  end A;
  public constructor() _a := [0.0, 0.0]; end constructor;
  public static method Def(d: [2]double := [5000000000L, 1L]): double return d[0] + d[1]; end Def;
end Box;
public class Program
  public static method Main(): int
    var b := new Box();
    b.A := [5000000000L, 1L];
    Console.WriteLine(b.A[0].ToString());
    Console.WriteLine(b.A[1].ToString());
    b.A := [0.1f, 3];
    Console.WriteLine(b.A[0].ToString());
    Console.WriteLine(b.A[1].ToString());
    Console.WriteLine(Box.Def().ToString());
    return 0;
  end Main;
end Program;
)BZ");
    ranAndPrinted(r, "5e+09\n1\n0.10000000149011612\n3\n5000000001\n");
}
