//! case: s17_13_9780
//! doc: spec
//! section: 17.13
//! title: discarding a function-typed local declared outside a loop leaves it callable on every
//!   iteration
//! rule: **Any other result makes the discard purely cosmetic.**
//! cites: 17.13, 28.9
//! expect: run
//! stdout: 20300
//! notes: Harvested from the #9538 review (r43-rev-c162-9538, probe p1_outer_loop, function half). f is
//!   declared before the loop and discarded at the top of each iteration; a discard of a
//!   function-typed value does nothing beyond the warning suppression, so f is still callable.
//!   f(i) = i + 2, summed over i in 0..199: 19900 + 400 = 20300. Leak-only on base.
module Conf;

public class Program

  public static method Mk(k: int): (int) -> int => lambda(x: int) => x + k;

  public static method Main()
    var t := 0;
    var f := Program.Mk(2);
    for var i in 0 ..< 200 do
      _ := f;
      t := t + f(i);
    end for;
    Console.WriteLine(t);
  end Main;
end Program;
