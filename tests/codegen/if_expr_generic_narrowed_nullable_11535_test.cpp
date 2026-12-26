// fix #11535 (§7.4 / §20, v0.377): an `if` EXPRESSION over a `T?` that
// §7.4 has narrowed in the `then` branch, in a GENERIC body, emitted a join
// whose PHI mixed the {i8, value} NULLABLE CARRIER with the value.
//
// §7.4: the condition `n <> null` narrows `n` to `T` in the `then` branch,
// so that branch contributes `T` to §20's join and the if-expression's type
// is `T` — not `T?`. Codegen still loaded the whole carrier the binding
// holds, so the join's PHI carried a {i8, T} on one edge and a plain `T` on
// the other, and the module failed IR verification ("PHI node operands are
// not the same type as the result!").
//
// The rows are the issue's repro (a `string` parameter) and its `int` twin.
// The control is the same program with the type parameter written out: it
// compiles and runs on the unfixed compiler, so it shows the join is right
// where no type parameter is involved.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

// The program compiled, ran, printed `out` and exited with 0, and neither
// AddressSanitizer nor LeakSanitizer reported anything.
void printsCleanly(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

}  // namespace

// The issue's repro: the `then` branch is a binding §7.4 has narrowed, so
// the join's result type is `T` and the arm's value is `T`'s payload.
BEZEL_TEST(if_expr_generic_narrowed_nullable_11535,
           spec_7_4_narrowed_then_branch_in_generic_if_expression) {
    printsCleanly(runAotChecked(R"BZL(module M;
import System;
public class Program
  static method Pick<T>(n: T?, d: T): T
    return (if n <> null then n else d);
  end Pick;
  public static method Main(): int
    var a: string? := null;
    Console.WriteLine(Pick<string>(a, "z"));
    return 0;
  end Main;
end Program;
)BZL"),
                "z\n");
}

// §20: the join takes the narrowed arm's value on the non-null path and the
// plain value on the null path. Both paths reach the join as `T`.
BEZEL_TEST(if_expr_generic_narrowed_nullable_11535,
           spec_20_join_of_narrowed_and_plain_arm) {
    printsCleanly(runAotChecked(R"BZL(module M;
import System;
public class Program
  static method Pick<T>(n: T?, d: T): T
    return (if n <> null then n else d);
  end Pick;
  public static method Main(): int
    var a: int? := null;
    Console.WriteLine(Pick<int>(a, 7));
    var b: int? := 3;
    Console.WriteLine(Pick<int>(b, 7));
    return 0;
  end Main;
end Program;
)BZL"),
                "7\n3\n");
}

// The control: the same `if` expression over a CONCRETE `string?`. §7.4
// narrows it the same way, and the join is right on the unfixed compiler —
// so the defect needs the type parameter.
BEZEL_TEST(if_expr_generic_narrowed_nullable_11535,
           spec_7_4_concrete_nullable_twin_admits) {
    printsCleanly(runAotChecked(R"BZL(module M;
import System;
public class Program
  static method Pick(n: string?, d: string): string
    return (if n <> null then n else d);
  end Pick;
  public static method Main(): int
    var a: string? := null;
    Console.WriteLine(Pick(a, "z"));
    var b: string? := "y";
    Console.WriteLine(Pick(b, "z"));
    return 0;
  end Main;
end Program;
)BZL"),
                "z\ny\n");
}
