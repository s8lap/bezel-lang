//! case: s19_2_9909
//! doc: spec
//! section: 19.2
//! title: a case expression's captured function value survives overwriting and nulling the array slots
//! rule: the only form an expression-position `case` admits (where the whole `case` produces a
//!   value)
//! cites: 19.2, 27.5, 28.9
//! expect: run
//! stdout: 1400
//! notes: Harvested from the #9596 review (r43-rev-m254-9596, probe q09_mutate_after). A
//!   lambda captures a variable initialised from an expression-position `case` whose arms are
//!   function-typed values. g copied the lambda before arr[0] := lambda 50 and arr[1] := null; h()
//!   is called twice: even 3+3 = 6, odd 4+4 = 8: 100*6 + 100*8 = 1400. The printed total (no crash)
//!   is the oracle.
module Conf;

public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      using var arr: Array<(() -> int)?> := new Array<(() -> int)?>();
      arr.Add(lambda() => 2);
      arr.Add(lambda() => 3);
      var g := (case i mod 2 of 0 => arr[0], _ => arr[1]);
      var h := lambda() => g!() + 1;
      arr[0] := lambda() => 50;
      arr[1] := null;
      arr.Clear();
      acc := acc + h() + h();
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
