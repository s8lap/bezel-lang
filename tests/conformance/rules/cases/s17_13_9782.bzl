//! case: s17_13_9782
//! doc: spec
//! section: 17.13
//! title: a function-typed local discarded and then returned is still the returned value
//! rule: **Any other result makes the discard purely cosmetic.**
//! cites: 17.13, 28.9
//! expect: run
//! stdout: 20100
//! notes: Harvested from the #9538 review (r43-rev-c162-9538, probe p3_captured_nullable_return, Ret).
//!   Ret discards f and returns it; the caller calls the result. r(1) = 1 + i, summed over i in
//!   0..199: 200 + 19900 = 20100. Leak-only on base.
module Conf;

public class Program

  public static method Mk(k: int): (int) -> int => lambda(x: int) => x + k;

  public static method Ret(k: int): (int) -> int
    var f := Program.Mk(k);
    _ := f;
    return f;
  end Ret;

  public static method Main()
    var t := 0;
    for var i in 0 ..< 200 do
      var r := Program.Ret(i);
      t := t + r(1);
    end for;
    Console.WriteLine(t);
  end Main;
end Program;
