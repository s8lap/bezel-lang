//! case: s22_16_9900
//! doc: spec
//! section: 22.16
//! title: a function with `ensures(true)` returns a lambda from inside a loop that reads its parameter
//! rule: A lambda may reference variables from its enclosing scope.
//! cites: 22.16, 27.5, 28.9
//! expect: run
//! stdout: 890
//! notes: Harvested from the #9609 review (r43-rev-m251-9609, probe p1_issue (the issue
//!   repro)). A function with an `ensures` clause returns a lambda that captures a parameter; the
//!   contract runs in default mode (no checked-contracts flag). The clause does not change the
//!   value; the printed total and no crash are the oracle. As the #9556 shape p1 with `ensures
//!   (true)`: 890.
module Conf;

public class Program
  public static method Use(s: string, n: int): () -> int
    ensures (true)
    for var i in 0 ..< n do
      if i = 1 then
        return lambda() => s.Length;
      end if;
    end for;
    return lambda() => 0;
  end Use;
  public static method Main(): int
    var total := 0;
    for var j in 0 ..< 200 do
      var s := "zz" + j.ToString();
      var f := Use(s, 3);
      total := total + f();
    end for;
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
