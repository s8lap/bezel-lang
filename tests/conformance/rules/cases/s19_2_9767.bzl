//! case: s19_2_9767
//! doc: spec
//! section: 19.2
//! title: a case whose arms are all fresh lambdas, one capturing a parameter, is returned from a
//!   method
//! rule: In expression position, the ownership of the `case` result follows the arm-meet rule of
//! cites: 19.2, 28.3, 28.9
//! expect: run
//! stdout: 10300
//! notes: Pins #9639 (fix 3f758fb80), reviewer probe p31. Every closure is a runtime-managed value
//!   released exactly once (28.9); the printed total is the arm selection hand-computed below.
module Conf;

public class Holder
  public method Get(c: int, k: int): (int) -> int
    return (case k of 0 => lambda(x: int) => x + c, _ => lambda(x: int) => x + 2);
  end Get;
end Holder;

public class Program
  public static method Main()
    var t := 0;
    for var i in 0 ..< 200 do
      using var h := new Holder();
      var g: (int) -> int := h.Get(i, i mod 2);
      t := t + g(1);
    end for;
    Console.WriteLine(t);
  end Main;
end Program;
