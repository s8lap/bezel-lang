// fix #11612 (§12.9, v0.387): a `ref` parameter, and a `ref` slot of a function
// type, is an input and an output position at once, so a type parameter marked
// `in` or `out` may not appear there: "If this were admitted, an
// `ISwap<Animal>` could be used as an `ISwap<Dog>`, and `Swap` could store an
// `Animal` in the caller's `Dog` variable."
//
// Every row compiled before the fix. The admitting twins (an unmarked
// parameter, a `ref` parameter of another type) are the rule case s12_9_7953
// and the lane's corpus candidates.

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

// The issue's first program: it stored an `Animal` in a `Dog` variable.
BEZEL_TEST(variance_ref_position_11612, in_parameter_at_ref_parameter_12_9) {
    auto r = runAot(R"(
module M;
public class Animal
end Animal;
public class Dog: Animal
  private _n: int := 7;
  public method Bark(): int => _n;
end Dog;
public interface ISwap<in T>
  method Swap(ref x: T);
end ISwap;
public class K: ISwap<Animal>
  private owned _a: Animal := new Animal();
  public method Swap(ref x: Animal)
    x := _a;
  end Swap;
end K;
public class Program
  public static method Main()
    using var k := new K();
    var a: ISwap<Animal> := k;
    var h: ISwap<Dog> := a;
    using var d := new Dog();
    var r: Dog := d;
    h.Swap(ref r);
    Console.WriteLine(r.Bark());
  end Main;
end Program;
)");
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "but appears in an input and output (`ref` parameter) position in "
           "parameter `x` of method `Swap` (§12.9)"));
}

// The issue's second form: a `ref` slot of a function type.
BEZEL_TEST(variance_ref_position_11612, out_parameter_at_ref_slot_12_9) {
    auto r = runAot(R"(
module M;
public interface IEach<out T>
  method Each(scoped f: (ref T) -> ());
end IEach;
public class Program
  public static method Main()
  end Main;
end Program;
)");
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "type parameter `T` is covariant"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "in parameter `f` of method `Each`"));
}

// The position is composed: through an alias of the function type, and through
// a covariant wrapper at a `ref` parameter.
BEZEL_TEST(variance_ref_position_11612, composed_ref_positions_12_9) {
    auto alias = runAot(R"(
module M;
type Mut<T> := (ref T) -> ();
interface IEach<out T>
  method Each(scoped f: Mut<T>);
end IEach;
class Program
  public static method Main()
  end Main;
end Program;
)");
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(alias));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(alias, "in parameter `f` of method `Each`"));
    auto wrapped = runAot(R"(
module M;
interface IFill<in T>
  method Fill(ref xs: IEnumerable<T>);
end IFill;
class Program
  public static method Main()
  end Main;
end Program;
)");
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(wrapped));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        wrapped, "input and output (`ref` parameter) position (composed"));
}
