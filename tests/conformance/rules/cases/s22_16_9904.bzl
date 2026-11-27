//! case: s22_16_9904
//! doc: spec
//! section: 22.16
//! title: an instance method with `ensures` and a class invariant returns a lambda capturing its parameter
//! rule: A lambda may reference variables from its enclosing scope.
//! cites: 22.16, 27.5, 28.9
//! expect: run
//! stdout: 890
//! notes: Harvested from the #9609 review (r43-rev-m251-9609, probe p13_inst_inv). A
//!   function with an `ensures` clause returns a lambda that captures a parameter; the contract
//!   runs in default mode (no checked-contracts flag). The clause does not change the value; the
//!   printed total and no crash are the oracle. Count is incremented to 1 and the invariant and
//!   ensures (Count >= 0) hold; f() = s.Length: 890.
module Conf;

public class Box
  public Count: int := 0;
  invariant(Count >= 0);
  public method Use(s: string, n: int): () -> int
    ensures (Count >= 0)
    for var i in 0 ..< n do
      if i = 1 then
        Count := Count + 1;
        return lambda() => s.Length;
      end if;
    end for;
    return lambda() => 0;
  end Use;
end Box;
public class Program
  public static method Main(): int
    var total := 0;
    for var j in 0 ..< 200 do
      var s := "zz" + j.ToString();
      var b := new Box();
      var f := b.Use(s, 3);
      total := total + f();
    end for;
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
