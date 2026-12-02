//! case: l2_2_9961
//! doc: stdlib
//! section: 2.2
//! title: Math.Clamp over string raises ArgumentException when low compares greater than high
//! rule: where it does (`low.CompareTo(high) > 0`), the call raises `ArgumentException` whatever `value` is
//! cites: 2.2
//! expect: run
//! stdout: threw
//! issue: 10108
//! notes: Harvested from the #10108 review (rev-m67).
module Conf;
// trace: low = "z", high = "a"; "z".CompareTo("a") > 0 (ordinal), so the call raises ArgumentException; prints threw.

public class Program
  public static method Main()
    try
      _ := Math.Clamp("m", "z", "a");
      Console.WriteLine("no exception");
    catch
      ArgumentException => Console.WriteLine("threw")
    end try;
  end Main;
end Program;
