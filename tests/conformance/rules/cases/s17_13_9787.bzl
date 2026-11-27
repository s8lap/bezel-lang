//! case: s17_13_9787
//! doc: spec
//! section: 17.13
//! title: a function-typed local discarded and then added to an array is still callable through the
//!   array
//! rule: **Any other result makes the discard purely cosmetic.**
//! cites: 17.13, 28.9
//! expect: run
//! stdout: 20100
//! notes: Harvested from the #9538 review (r43-rev-c162-9538, probe s2/i_addf_disc). Each f is
//!   discarded and then added to keep; the second loop calls every stored value. keep[j](1) = 1 +
//!   j, summed over j in 0..199: 20100. Leak-only on base.
module Conf;

public class Program

  public static method Mk(k: int): (int) -> int => lambda(x: int) => x + k;

  public static method Main()
    var t := 0;
    using var keep := new Array<(int) -> int>();
    for var i in 0 ..< 200 do
      var f := Program.Mk(i);
      _ := f;
      keep.Add(f);
    end for;
    for var j in 0 ..< keep.Count do
      t := t + keep[j](1);
    end for;
    Console.WriteLine(t);
  end Main;
end Program;
