//! case: s31_4_9943
//! doc: spec
//! section: 31.4
//! title: Exception.ToString renders every entry of the SupersededChain
//! rule: and every entry of its **`SupersededChain`**, in that chain's order (earliest-superseded first), beside the causes rather than merged with them
//! cites: 31.4, 31.1
//! expect: run
//! output: 1 1
//! notes: Harvested from the F2 #3302 review (r43-rev-c90-f2-impl, ts2_chains). A `when` filter whose
//!   evaluation throws supersedes the exception being matched (31.1), so the later exception carries the
//!   first on its SupersededChain: the outer catch's rendering contains the superseding Message
//!   ("sup-second") and the superseded one ("sup-first"). Only containment is asserted (arrangement is
//!   implementation-defined).
module Conf;

public class Program
  private static method Explode(): bool
    throw new FormatException("sup-second");
  end Explode;

  private static method Flag(b: bool): string => (if b then "1" else "0");

  private static method Report(outer: Exception)
    var s := outer.ToString();
    Console.WriteLine($"{Flag(s.Contains("sup-second"))} {Flag(s.Contains("sup-first"))}");
  end Report;

  public static method Main()
    try
      try
        throw new InvalidOperationException("sup-first");
      catch
        var inner: InvalidOperationException when Explode() => Console.WriteLine("unreached")
      end try;
    catch
      var outer: Exception => Report(outer)
    end try;
  end Main;
end Program;
