// #10932 (§12.5, v0.368): "`abstract` on a member declares it without a body;
// every concrete subclass must override it", and an override matches by the
// whole signature (§12.1). The check compared parameter COUNTS, so an override
// of one of two abstract overloads stood for both, and calling the other jumped
// through a null slot.
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

bool hasErrorContaining(const JitResult& r, const std::string& needle) {
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.severity == bezel::Severity::Error &&
            d.message.find(needle) != std::string::npos)
            return true;
    return false;
}

}  // namespace

// The issue repro.
BEZEL_TEST(abstract_overload_same_count_10932, overload_left_in_an_abstract_intermediate_class_spec_12_5) {
    auto r = runAot(R"(
module M;
import System;
import System.Collections;
import System.Collections.Generic;
public abstract class A
  public abstract method F(x: int): int;
  public abstract method F(s: string): int;
  public method Use(): int => this.F("a");
end A;
public abstract class N: A
  public override method F(x: int): int => 2;
end N;
public class C: N
end C;
public class Program
  public static method Main(): int
    using var c := new C(); Console.WriteLine($"{c.Use()}");
    return 0;
  end Main;
end Program;
)");
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(hasErrorContaining(
        r, "concrete class `C` does not implement inherited abstract member `F(string)`"));
}

// §12.1: "Parameter modifiers that must match: `ref`, `out`, `owned`, `scoped`".
BEZEL_TEST(abstract_overload_same_count_10932, overload_that_differs_by_a_ref_modifier_spec_12_1) {
    auto r = runAot(R"(
module M;
import System;
import System.Collections;
import System.Collections.Generic;
public abstract class A
  public abstract method F(x: int): int;
  public abstract method F(ref x: int): int;
  public method Use(): int => this.F(1);
end A;
public class C: A
  public override method F(x: int): int => 2;
end C;
public class Program
  public static method Main(): int
    using var c := new C(); Console.WriteLine($"{c.Use()}");
    return 0;
  end Main;
end Program;
)");
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(hasErrorContaining(
        r, "concrete class `C` does not implement inherited abstract member `F(ref int)`"));
}

// §12.1: "An override declares exactly as many type parameters of its own as
// the overridden member".
BEZEL_TEST(abstract_overload_same_count_10932, overload_that_differs_by_its_own_type_parameters_spec_12_1) {
    auto r = runAot(R"(
module M;
import System;
import System.Collections;
import System.Collections.Generic;
public abstract class A
  public abstract method F(x: int): int;
  public abstract method F<X>(x: int): int;
  public method Use(): int => 0;
end A;
public class C: A
  public override method F(x: int): int => 2;
end C;
public class Program
  public static method Main(): int
    using var c := new C(); Console.WriteLine($"{c.Use()}");
    return 0;
  end Main;
end Program;
)");
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(hasErrorContaining(
        r, "concrete class `C` does not implement inherited abstract member `F<X>(int)`"));
}

// The base's `F(x: T)` is `F(x: int)` at `A<int>`; `F(x: string)` is left.
BEZEL_TEST(abstract_overload_same_count_10932, overload_read_at_the_base_clause_spec_12_1) {
    auto r = runAot(R"(
module M;
import System;
import System.Collections;
import System.Collections.Generic;
public abstract class A<T>
  public abstract method F(x: T): int;
  public abstract method F(x: string): int;
  public method Use(t: T): int => this.F("a");
end A;
public class C: A<int>
  public override method F(x: int): int => 2;
end C;
public class Program
  public static method Main(): int
    using var c := new C(); Console.WriteLine($"{c.Use(4)}");
    return 0;
  end Main;
end Program;
)");
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(hasErrorContaining(
        r, "concrete class `C` does not implement inherited abstract member `F(string)`"));
}

// §12.1: an override that matches one member exactly and another only through
// the `T`-to-`T?` widening "overrides the exact one alone".
BEZEL_TEST(abstract_overload_same_count_10932, exact_match_leaves_the_widened_slot_spec_12_1) {
    auto r = runAot(R"(
module M;
import System;
import System.Collections;
import System.Collections.Generic;
public class Dog
end Dog;
public abstract class A
  public abstract method F(x: Dog): int;
  public abstract method F(x: Dog?): int;
  public method Use(): int => this.F(new Dog());
end A;
public class C: A
  public override method F(x: Dog?): int => 2;
end C;
public class Program
  public static method Main(): int
    using var c := new C(); Console.WriteLine($"{c.Use()}");
    return 0;
  end Main;
end Program;
)");
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(hasErrorContaining(
        r, "concrete class `C` does not implement inherited abstract member `F(Dog)`"));
}

// The same through a class that sees its base's private members (§11.6).
BEZEL_TEST(abstract_overload_same_count_10932, private_overload_of_an_enclosing_base_spec_12_5) {
    auto r = runAot(R"(
module M;
import System;
import System.Collections;
import System.Collections.Generic;
public abstract class A
  private abstract method F(x: int): int;
  private abstract method F(s: string): int;
  public method Use(): int => this.F("a");
  public abstract class N: A
    private override method F(x: int): int => 2;
  end N;
end A;
public class C: A.N
end C;
public class Program
  public static method Main(): int
    using var c := new C(); Console.WriteLine($"{c.Use()}");
    return 0;
  end Main;
end Program;
)");
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(hasErrorContaining(
        r, "`A`'s `F` is `private`, so `C` cannot see it or override it"));
}
