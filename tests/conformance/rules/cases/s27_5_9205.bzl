//! case: s27_5_9205
//! doc: spec
//! section: 27.5
//! title: a closure stored in a field still sees its captured local after a Dictionary<int, int> index read
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice versa.
//! cites: 27.5, 15.4
//! expect: run
//! output: 700
//!   15
//! notes: Harvested from the #9867 review (r43-rev-c283b-9867, probe
//!   e6e_dict_int_nocomparer_index_control). The probe printed only the total and so could only
//!   show the use-after-free under a sanitizer; the corpus run reads the field closure back
//!   after the loop (`b.F()`), which a stale environment would answer wrongly or crash on.
module Conf;
public class Box
  public F: () -> int := lambda() => 0;
  public Q: int := 0;
  public method Use(n: int, o: Box, d: Dictionary<int, int>): int
    var x := n;
    x := x + 1;
    F := lambda() => x + 10;
    x := x + d[0] - 1;
    x := x + 1;
    return x;
  end Use;
end Box;
public class Program
  public static method Main(): int
    var total := 0;
    var b := new Box();
    var c := new Box();
    var d := new Dictionary<int, int>();
    d[0] := 1;
    for var j in 0 ..< 200 do
      total := total + b.Use(j mod 4, c, d);
    end for;
    Console.WriteLine($"{total}");
    Console.WriteLine($"{b.F()}");
    return 0;
  end Main;
end Program;
