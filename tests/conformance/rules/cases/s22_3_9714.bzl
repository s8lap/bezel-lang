//! case: s22_3_9714
//! doc: spec
//! section: 22.3
//! title: a ref argument naming a by-value function parameter that the callee only
//!   reads shows its value
//! rule: A `ref` argument naming a mutable local or writable field is a true alias:
//!   callee writes are visible through the caller's location immediately
//! cites: 22.3
//! expect: run
//! output: 39
//! issue: 10425
//! notes: Harvested from the r47 rev-c-hB review (#10425, probe cc02, non-iterator
//!   spelling).
module Conf;
// trace: Run(k, i): Peek(ref f) reads f through the alias: 4; f() is 4; n is i: 8 + i; k() adds 4: 12 + i per iteration; i = 0, 1, 2 gives 12 + 13 + 14 = 39.
public class Program
  public static method Mk(n: int): () -> int
    return lambda() => n;
  end Mk;
  public static method Peek(ref g: () -> int): int
    return g();
  end Peek;
  public static method Run(f: () -> int, n: int): int
    return Peek(ref f) + f() + n;
  end Run;
  public static method Main()
    var total := 0;
    for var i in 0 ..< 3 do
      var k := Mk(4);
      total := total + Run(k, i);
      total := total + k();
    end for;
    Console.WriteLine(total);
  end Main;
end Program;
