//! case: s22_3_9996
//! doc: spec
//! section: 22.3
//! title: a ref argument to a virtual method whose own body only reads leaves the caller's closure unchanged
//! rule: A `ref` argument naming a mutable local or writable field is a true alias: callee writes are visible through the caller's location immediately
//! cites: 22.3, 27.5, 28.9
//! expect: run
//! stdout: 700
//! notes: Harvested from the #9778 review (r43-rev-c303-9778; producer candidate
//!   ref_virtual_base_reads_override_writes). Control: the receiver is a Base instance, so Base.V runs
//!   and only reads f; the writing override in Derived is not involved. No write, so w still holds
//!   its original lambda. Trace: w() = r() + 1 = (n + 1) + 1 = n + 2; n cycles 0..3, so 2 + 3 + 4 +
//!   5 = 14 per four iterations, 50 * 14 = 700.
module Conf;

public class Base
  public virtual method V(ref f: () -> int): int
    return f();
  end V;
end Base;

public class Derived: Base
  public override method V(ref f: () -> int): int
    f := lambda() => 9;
    return f();
  end V;
end Derived;

public class Program
  public static method Use(n: int): () -> int
    var r := lambda() => n + 1;
    var w := lambda() => r() + 1;
    var b: Base := new Base();
    var a := b.V(ref w);
    return w;
  end Use;

  public static method Main()
    var total := 0;
    for var j in 0 ..< 200 do
      var f := Use(j mod 4);
      total := total + f();
    end for;
    Console.WriteLine(total);
  end Main;
end Program;
