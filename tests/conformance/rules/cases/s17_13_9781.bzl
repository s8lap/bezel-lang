//! case: s17_13_9781
//! doc: spec
//! section: 17.13
//! title: discarding a string local declared outside a loop leaves it readable on every iteration
//! rule: **Any other result makes the discard purely cosmetic.**
//! cites: 17.13, 28.9
//! expect: run
//! stdout: 1000
//! notes: Harvested from the #9538 review (r43-rev-c162-9538, probe p1_outer_loop, string half). s is
//!   "abc12" (5 chars), declared before the loop and discarded at the top of each iteration, then
//!   read. 200 * 5 = 1000. Leak-only on base.
module Conf;

public class Program
  public static method Main()
    var n := 12;
    var s := "abc" + n.ToString();
    var t := 0;
    for var i in 0 ..< 200 do
      _ := s;
      t := t + s.Length;
    end for;
    Console.WriteLine(t);
  end Main;
end Program;
