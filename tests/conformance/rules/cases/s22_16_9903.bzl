//! case: s22_16_9903
//! doc: spec
//! section: 22.16
//! title: an `ensures` clause with two captured string parameters bound to one argument
//! rule: A lambda may reference variables from its enclosing scope.
//! cites: 22.16, 27.5, 28.9
//! expect: run
//! stdout: 1780
//! notes: Harvested from the #9609 review (r43-rev-m251-9609, probe p8_two). A function with
//!   an `ensures` clause returns a lambda that captures a parameter; the contract runs in default
//!   mode (no checked-contracts flag). The clause does not change the value; the printed total and
//!   no crash are the oracle. Use(s, s, 3) returns at i = 1: s.Length + t.Length = 2L: 1780.
module Conf;

public class Program
  public static method Use(s: string, t: string, n: int): () -> int
    ensures (true)
    for var i in 0 ..< n do
      if i = 1 then
        return lambda() => s.Length + t.Length;
      end if;
      if i = 5 then
        return lambda() => t.Length;
      end if;
    end for;
    return lambda() => 0;
  end Use;
  public static method Main(): int
    var total := 0;
    for var j in 0 ..< 200 do
      var s := "zz" + j.ToString();
      var f := Use(s, s, 3);
      total := total + f();
    end for;
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
