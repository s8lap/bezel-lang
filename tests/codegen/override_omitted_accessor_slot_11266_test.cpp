// Vtable slots of an accessor that an override leaves out: fix #11266 (§12.1,
// v0.376). "An accessor that the override's declaration cannot see, such as a
// base class's `private set`, is no override target, by the visibility rule
// below: the override omits it, and the base class's own code continues to reach
// the base accessor." So the slot holds the accessor of the most-derived
// declaration that HAS it, for an indexer as for a property, and in the vtable
// of an instantiation as in the shared one.

#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAot;

// Resolved by the indexer alone, the setter's slot was null: SIGSEGV.
BEZEL_TEST(override_omitted_accessor_slot_11266,
           indexer_private_set_reaches_base_setter_spec_12_1) {
    auto r = runAot(R"BZ(
module M;
public class Row
  protected _v: int := 1;
  public virtual property [i: int]: int
    get => _v;
    private set => _v := value;
  end;
  public method Put(v: int)
    this[0] := v;
  end Put;
end Row;
public class Scaled: Row
  public override property [i: int]: int get => _v * 10; end;
end Scaled;
public class Program
  public static method Main()
    using var s := new Scaled();
    var r: Row := s;
    r.Put(4);
    Console.WriteLine($"{r[0]}");
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("40\n"));
}

// The vtable of `Scaled<string>` kept the setter compiled for the placeholder
// layout: the store missed the field, and the old value was read back.
BEZEL_TEST(override_omitted_accessor_slot_11266,
           generic_private_set_is_specialized_spec_12_1) {
    auto r = runAot(R"BZ(
module M;
public class Cell<T>
  protected _v: T;
  public constructor(v: T)
    _v := v;
  end constructor;
  public virtual property P: T
    get => _v;
    private set => _v := value;
  end P;
  public method Put(v: T)
    P := v;
  end Put;
end Cell;
public class Echo<T>: Cell<T>
  public constructor(v: T)
    base(v);
  end constructor;
  public override property P: T get => _v; end P;
end Echo;
public class Program
  public static method Main()
    using var e := new Echo<string>($"old {0}");
    var c: Cell<string> := e;
    for var i in 0..3 do c.Put($"new {i}"); end;
    Console.WriteLine($"{c.P}");
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("new 3\n"));
}
