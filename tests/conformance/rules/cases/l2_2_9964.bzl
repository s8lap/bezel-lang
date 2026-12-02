//! case: l2_2_9964
//! doc: stdlib
//! section: 2.2
//! title: Math.Clamp over uint with low below high answers and does not over-reject
//! rule: Those three results answer the call only where `low` does not compare greater than `high`
//! cites: 2.2
//! expect: run
//! stdout: 5
//! issue: 10108
//! notes: Harvested from the #10108 review (rev-m67). Control against an unsigned over-rejection.
module Conf;
// trace: low = 1u, high = 4294967295u, so low does not compare greater than high; 5u is neither below low nor above high, so the result is value = 5.

public class Program
  public static method Main()
    Console.WriteLine(Math.Clamp(5u, 1u, 4294967295u));
  end Main;
end Program;
