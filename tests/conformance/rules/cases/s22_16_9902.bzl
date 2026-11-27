//! case: s22_16_9902
//! doc: spec
//! section: 22.16
//! title: an `ensures` clause with a returned lambda that the loop path may not reach
//! rule: A lambda may reference variables from its enclosing scope.
//! cites: 22.16, 27.5, 28.9
//! expect: run
//! stdout: 1090
//! notes: Harvested from the #9609 review (r43-rev-m251-9609, probe p5_afterloop). A
//!   function with an `ensures` clause returns a lambda that captures a parameter; the contract
//!   runs in default mode (no checked-contracts flag). The clause does not change the value; the
//!   printed total and no crash are the oracle. n = 1 + (j mod 3). n = 1 never reaches i = 1, so k
//!   = 1 and `return lambda => k` after k += s.Length gives L+1; n >= 2 returns at i = 1 with k =
//!   1: L + 1. Each call is L+1: 890 + 200 = 1090.
module Conf;

public class Program
  public static method Use(s: string, n: int): () -> int
    ensures (s.Length > 0)
    var k := 0;
    for var i in 0 ..< n do
      if i = 1 then
        return lambda() => s.Length + k;
      end if;
      k := k + 1;
    end for;
    k := k + s.Length;
    return lambda() => k;
  end Use;
  public static method Main(): int
    var total := 0;
    for var j in 0 ..< 200 do
      var s := "zz" + j.ToString();
      var f := Use(s, 1 + (j - (j / 3) * 3));
      total := total + f();
    end for;
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
