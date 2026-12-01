//! case: s22_3_9992
//! doc: spec
//! section: 22.3
//! title: a ref write in one override of an abstract method is visible to the closure the caller returns
//! rule: A `ref` argument naming a mutable local or writable field is a true alias: callee writes are visible through the caller's location immediately
//! cites: 22.3, 27.5, 28.9
//! expect: run
//! stdout: 1800
//! notes: Harvested from the #9778 review (r43-rev-c303-9778; producer candidate
//!   ref_abstract_one_override_writes). D.W assigns a new lambda through the ref formal, and the call is
//!   through the abstract type A, so the write may or may not run for a given implementer. The caller's
//!   w is the alias: after the call it holds D's lambda, which returns 9. Trace: Use returns w, f() = 9
//!   on each of the 200 iterations, 9 * 200 = 1800. A stdout row, not a leak row (a corpus run row
//!   cannot see a leak).
module Conf;

public abstract class A
  public abstract method W(ref f: () -> int): int;
end A;

public class C: A
  public override method W(ref f: () -> int): int
    return f();
  end W;
end C;

public class D: A
  public override method W(ref f: () -> int): int
    f := lambda() => 9;
    return f();
  end W;
end D;

public class Program
  public static method Use(n: int): () -> int
    var r := lambda() => n + 1;
    var w := lambda() => r() + 1;
    var c: A := new D();
    var a := c.W(ref w);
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
