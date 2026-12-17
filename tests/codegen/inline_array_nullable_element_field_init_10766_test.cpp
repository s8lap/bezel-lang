// Regression test for issue #10766 -- an INSTANCE field initializer whose
// inline array has NULLABLE elements (`public ns: [3]long? := [5, null, 7];`,
// `public ds: [2]double? := [5, 0.5f];`) stored the bare payload (or a null
// pointer) over the `{i8 hasValue, T}` element carrier: element 2 read 0 and
// the double elements read -1 (`?? -1`). The static-field and local-decl arms
// wrapped through `coerceToNullableSlot`; the instance arm now does too.
//
// Cite: spec section 5.1 (`S -> T -> T?`), 15.1 (inline arrays), 15.4, 7.2,
// v0.361. Related: #10621, #10620, #10761.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::checkedToolchainSkipped;
using bezel::test::runAotChecked;

BEZEL_TEST(inline_array_nullable_element_field_init_10766,
           instance_field_initializer_wraps_nullable_elements) {
    const JitResult r = runAotChecked(R"BZ(
module Repro;
public class Box
  public ns: [3]long? := [5, null, 7];
  public ds: [2]double? := [5, 0.5f];
end Box;
public class Program
  public static method Main(): int
    var b := new Box();
    Console.WriteLine(b.ns[0] ?? -1L);
    Console.WriteLine(b.ns[1] ?? -1L);
    Console.WriteLine(b.ns[2] ?? -1L);
    Console.WriteLine(b.ds[0] ?? -1.0);
    Console.WriteLine(b.ds[1] ?? -1.0);
    return 0;
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "5\n-1\n7\n5\n0.5\n");
}
