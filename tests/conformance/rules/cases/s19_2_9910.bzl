//! case: s19_2_9910
//! doc: spec
//! section: 19.2
//! title: a lambda over a case expression of array elements is returned and called after the array is cleared
//! rule: the only form an expression-position `case` admits (where the whole `case` produces a
//!   value)
//! cites: 19.2, 27.5, 28.9
//! expect: run
//! stdout: 700
//! notes: Harvested from the #9596 review (r43-rev-m254-9596, probe q14_escape_return (clean
//!   control)). A lambda captures a variable initialised from an expression-position `case` whose
//!   arms are function-typed values. Esc returns h, which captured g; arr is cleared before the
//!   return: 100*3 + 100*4 = 700. The printed total (no crash) is the oracle.
module Conf;

public class Program
  public static method Esc(i: int): (() -> int)?
    using var arr: Array<(() -> int)?> := new Array<(() -> int)?>();
    arr.Add(lambda() => 2);
    arr.Add(lambda() => 3);
    var g := (case i mod 2 of 0 => arr[0], _ => arr[1]);
    var h := lambda() => g!() + 1;
    arr.Clear();
    return h;
  end Esc;
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      var r := Esc(i);
      acc := acc + r!();
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
