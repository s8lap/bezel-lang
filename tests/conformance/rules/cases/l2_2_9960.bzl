//! case: l2_2_9960
//! doc: stdlib
//! section: 2.2
//! title: Math.Clamp over double raises ArgumentException when low compares greater than high
//! rule: where it does (`low.CompareTo(high) > 0`), the call raises `ArgumentException` whatever `value` is
//! cites: 2.2
//! expect: run
//! stdout: threw
//! issue: 10108
//! notes: Harvested from the #10108 review (rev-m67). The twin of l2_2_0002 at double.
module Conf;
// trace: low = 10.0, high = 1.0, so low.CompareTo(high) > 0 and the call raises ArgumentException whatever value (5.0) is; the catch arm prints threw.

public class Program
  public static method Main()
    try
      _ := Math.Clamp(5.0, 10.0, 1.0);
      Console.WriteLine("no exception");
    catch
      ArgumentException => Console.WriteLine("threw")
    end try;
  end Main;
end Program;
