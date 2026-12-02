//! case: l2_2_9962
//! doc: stdlib
//! section: 2.2
//! title: Math.Clamp over uint compares unsigned: low 4294967295u exceeds high 1u
//! rule: where it does (`low.CompareTo(high) > 0`), the call raises `ArgumentException` whatever `value` is
//! cites: 2.2
//! expect: run
//! stdout: threw
//! issue: 10108
//! notes: Harvested from the #10108 review (rev-m67). A signed compare would read 4294967295u as -1 and not raise.
module Conf;
// trace: low = 4294967295u, high = 1u; as uint values low.CompareTo(high) > 0, so the call raises ArgumentException; prints threw.

public class Program
  public static method Main()
    try
      _ := Math.Clamp(0u, 4294967295u, 1u);
      Console.WriteLine("no exception");
    catch
      ArgumentException => Console.WriteLine("threw")
    end try;
  end Main;
end Program;
