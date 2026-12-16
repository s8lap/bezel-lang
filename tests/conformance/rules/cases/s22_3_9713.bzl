//! case: s22_3_9713
//! doc: spec
//! section: 22.3
//! title: a callee's local stored into a ref record formal's function-typed field is
//!   read by the caller
//! rule: A `ref` argument naming a mutable local or writable field is a true alias:
//!   callee writes are visible through the caller's location immediately
//! cites: 22.3, 9.4
//! expect: run
//! output: 36
//! issue: 10525
//! notes: Harvested from the r47 rev-c-hB review (#10525, probe issue repro 1).
module Conf;
// trace: Mut(ref b) aliases the caller's record; r.F := gl stores x + 5 into the caller's record; each iteration reads b.F(1) = 6 twice: 12; three iterations: 36.
public record B1
  public F: (int) -> int := lambda(x: int) => x + 1;
end B1;

public class Program
  public static method Mut(ref r: B1)
    var gl := lambda(x: int) => x + 5;
    r.F := gl;
  end Mut;
  public static method Main()
    var acc := 0;
    for var i in 0 ..< 3 do
      var b := new B1();
      Mut(ref b);
      acc := acc + b.F(1) + b.F(1);
    end for;
    Console.WriteLine(acc);
  end Main;
end Program;
