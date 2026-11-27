//! case: s17_13_9786
//! doc: spec
//! section: 17.13
//! title: a function-typed local discarded after an alias was taken leaves the alias callable
//! rule: **Any other result makes the discard purely cosmetic.**
//! cites: 17.13, 28.9
//! expect: run
//! stdout: 20100
//! notes: Harvested from the #9538 review (r43-rev-c162-9538, probe s2/m_alias_disc). g aliases f2,
//!   then f2 is discarded and g is called. g(1) = 1 + i, summed over i in 0..199: 20100. Leak-only
//!   on base.
module Conf;

public class Program

  public static method Mk(k: int): (int) -> int => lambda(x: int) => x + k;

  public static method Main()
    var t := 0;
    for var i in 0 ..< 200 do
      var f2 := Program.Mk(i);
      var g := f2;
      _ := f2;
      t := t + g(1);
    end for;
    Console.WriteLine(t);
  end Main;
end Program;
