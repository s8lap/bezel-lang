// #6701 (§12.1, v0.368): "an override matches against the nearest overridden
// declaration". Where a base class declares two virtual overloads of one name
// and one parameter count, and the class between overrides one of them, a
// further class may override the other. The override was compared with the
// nearest class's member of that name and count, whatever its signature, and
// refused.
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAotChecked;

// The issue's shape. (Its own `Array<int>` beside
// `Array<string>` still meets a refusal at the call, #6701.)
BEZEL_TEST(override_overload_across_levels_6701, other_overload_overridden_below_the_first_spec_12_1) {
    auto r = runAotChecked(R"(
module M;
class B
  public virtual method F(x: Array<int>): int => 1;
  public virtual method F(x: Array<string>): int => 2;
end B;
class D: B
  public override method F(x: Array<string>): int => 12;
end D;
class G: D
  public override method F(x: Array<int>): int => 21;
end G;
class P
  public static method Main(): int
    using var r := new G();
    using var a := new Array<string>();
    using var e := new Array<int>();
    Console.WriteLine(r.F(a));
    Console.WriteLine(r.F(e));
    return 0;
  end Main;
end P;
)");
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "12\n21\n");
}

// §12.5: "An abstract class need not override every abstract member of its
// base", so the two members may be supplied by two classes. The base's `T` is
// read through both base clauses.
BEZEL_TEST(override_overload_across_levels_6701, abstract_overloads_split_over_two_classes_spec_12_5) {
    auto r = runAotChecked(R"(
module M;
public abstract class A<T>
  public abstract method F(x: T): int;
  public abstract method F(x: string): int;
  public method Use(t: T): int => this.F("a") * 10 + this.F(t);
end A;
public abstract class N<U>: A<Array<U>>
  public override method F(x: Array<U>): int => x.Count;
end N;
public class C: N<int>
  public override method F(x: string): int => 3;
end C;
class P
  public static method Main(): int
    using var c := new C();
    using var a: Array<int> := [7, 8];
    Console.WriteLine(c.Use(a));
    return 0;
  end Main;
end P;
)");
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "32\n");
}
