//! case: l2_2_9963
//! doc: stdlib
//! section: 2.2
//! title: Math.Clamp admits low equal to high and returns that bound
//! rule: Those three results answer the call only where `low` does not compare greater than `high`
//! cites: 2.2
//! expect: run
//! stdout: 7
//! issue: 10108
//! notes: Harvested from the #10108 review (rev-m67). The boundary control: the raise is strict.
module Conf;
// trace: low = high = 7, so low.CompareTo(high) = 0 is not greater than 0 and the call answers; 1 compares less than low, so the result is low = 7.

public class Program
  public static method Main()
    Console.WriteLine(Math.Clamp(1, 7, 7));
  end Main;
end Program;
