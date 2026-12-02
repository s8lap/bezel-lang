//! case: l2_2_9965
//! doc: stdlib
//! section: 2.2
//! title: Math.Clamp over int with a negative low answers and does not over-reject
//! rule: Those three results answer the call only where `low` does not compare greater than `high`
//! cites: 2.2
//! expect: run
//! stdout: -3
//! issue: 10108
//! notes: Harvested from the #10108 review (rev-m67). Control against a magnitude (unsigned) compare of the bounds.
module Conf;
// trace: low = -3, high = 4, so low does not compare greater than high; -5 compares less than low, so the result is low = -3.

public class Program
  public static method Main()
    Console.WriteLine(Math.Clamp(-5, -3, 4));
  end Main;
end Program;
