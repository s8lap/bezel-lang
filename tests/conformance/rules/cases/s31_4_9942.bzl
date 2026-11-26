//! case: s31_4_9942
//! doc: spec
//! section: 31.4
//! title: Exception.ToString renders every entry of the CauseChain
//! rule: every entry of the receiver's **`CauseChain`**, in that chain's order (outermost cause first)
//! cites: 31.4, 31.1
//! expect: run
//! output: 1 1 1
//! notes: Harvested from the F2 #3302 review (r43-rev-c90-f2-impl, ts2_chains). A two-level cause chain
//!   top -> mid -> root: the rendering of the top exception contains the Message of each cause entry
//!   ("mid-msg" and "root-msg") and its own ("top-msg"). The arrangement is implementation-defined, so
//!   only containment is asserted, never position. Prints 1 per containment.
module Conf;

public class Program
  private static method Build()
    using var r := new InvalidOperationException("root-msg");
    using var m := new FormatException("mid-msg", r);
    throw new OverflowException("top-msg", m);
  end Build;

  private static method Flag(b: bool): string => (if b then "1" else "0");

  private static method Report(t: Exception)
    var s := t.ToString();
    Console.WriteLine($"{Flag(s.Contains("top-msg"))} {Flag(s.Contains("mid-msg"))} {Flag(s.Contains("root-msg"))}");
  end Report;

  public static method Main()
    try
      Build();
    catch
      var t: Exception => Report(t)
    end try;
  end Main;
end Program;
