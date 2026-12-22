//! case: s31_1_9819
//! doc: spec
//! section: 31.1
//! title: a runtime exception rethrown out of its arm is readable in the outer arm that catches it
//! rule: disposes the exception after the matching catch arm completes
//! cites: 31.1, 31.2, 28.2
//! expect: run
//! flags: --checked-disposal
//! output: 0 first
//!   0 outer
//!   0 first
//!   0 outer
//! notes: Harvested from the #10003 review (probe rethrow_outer).
module Conf;

public class Program
  public static method Nre(): int
    var s: string? := null;
    return s!.Length;
  end Nre;
  public static method Main(): int
    for var i in 0..<2 do
      try
        try
          Console.WriteLine(Program.Nre());
        catch
          var e: Exception => do
            Console.WriteLine($"{e.CauseChain.Count} first");
            throw;
          end,
        end try;
      catch
        var o: NullReferenceException => Console.WriteLine($"{o.CauseChain.Count} outer"),
      end try;
    end for;
    return 0;
  end Main;
end Program;
