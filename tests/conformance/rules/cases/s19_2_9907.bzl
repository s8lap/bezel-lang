//! case: s19_2_9907
//! doc: spec
//! section: 19.2
//! title: a case expression mixing an array element and a local as arms, captured by a lambda
//! rule: the only form an expression-position `case` admits (where the whole `case` produces a
//!   value)
//! cites: 19.2, 27.5, 28.9
//! expect: run
//! stdout: 900
//! notes: Harvested from the #9596 review (r43-rev-m254-9596, probe q05_mixed_elem_local). A
//!   lambda captures a variable initialised from an expression-position `case` whose arms are
//!   function-typed values. Even i selects arr[0] (2 -> 3), odd i selects a (5 -> 6): 100*3 + 100*6
//!   = 900. The printed total (no crash) is the oracle.
module Conf;

public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      using var arr: Array<(() -> int)?> := new Array<(() -> int)?>();
      arr.Add(lambda() => 2);
      arr.Add(lambda() => 3);
      var a: (() -> int)? := lambda() => 5;
      var g := (case i mod 2 of 0 => arr[0], _ => a);
      var h := lambda() => g!() + 1;
      arr.Clear();
      acc := acc + h();
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
