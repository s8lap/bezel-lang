//! case: s22_3_9997
//! doc: spec
//! section: 22.3
//! title: a ref argument to a virtual method that no override writes leaves the caller's closure unchanged
//! rule: A `ref` argument naming a mutable local or writable field is a true alias: callee writes are visible through the caller's location immediately
//! cites: 22.3, 27.5, 28.9
//! expect: run
//! stdout: 700
//! notes: Harvested from the #9778 review (r43-rev-c303-9778; producer candidate
//!   ref_virtual_every_override_reads). Control: the only override reads f, so no implementer writes
//!   through the ref. Trace: w is untouched; w() = n + 2 and the sum over n = j mod 4 is 700 (see
//!   s22_3_9996).
module Conf;

public class Base
  public virtual method V(ref f: () -> int): int
    return f();
  end V;
end Base;

public class Derived: Base
  public override method V(ref f: () -> int): int
    return f() + 0;
  end V;
end Derived;

public class Program
  public static method Use(n: int): () -> int
    var r := lambda() => n + 1;
    var w := lambda() => r() + 1;
    var b: Base := new Derived();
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
