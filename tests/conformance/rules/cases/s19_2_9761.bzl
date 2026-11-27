//! case: s19_2_9761
//! doc: spec
//! section: 19.2
//! title: a case join of an array element and a fresh lambda, returned out of the method that owns
//!   the array
//! rule: In expression position, the ownership of the `case` result follows the arm-meet rule of
//! cites: 19.2, 28.3, 28.9
//! expect: run
//! stdout: 500
//! notes: Pins #9639 (fix 3f758fb80), reviewer probe p04. Every closure is a runtime-managed value
//!   released exactly once (28.9); the printed total is the arm selection hand-computed below.
module Conf;

public class Program
  public static method Mk(i: int): () -> int
    using var arr := new Array<() -> int>();
    arr.Add(lambda() => 2);
    return (case i mod 2 of 0 => arr[0], _ => lambda() => 3);
  end Mk;

  public static method Main()
    var acc := 0;
    for var i in 0 ..< 200 do
      var g := Mk(i);
      acc := acc + g();
    end for;
    Console.WriteLine(acc);
  end Main;
end Program;
