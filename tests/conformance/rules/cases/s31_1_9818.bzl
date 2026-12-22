//! case: s31_1_9818
//! doc: spec
//! section: 31.1
//! title: a runtime exception rethrown and caught inside its arm is still readable when the arm
//!   resumes
//! rule: its source is the runtime, and its lifetime is the arm body's.
//! cites: 31.1, 31.2, 28.2
//! expect: run
//! flags: --checked-disposal
//! output: 0 inner
//!   0 still
//!   0 inner
//!   0 still
//! notes: The outer arm body is still running after the inner arm ends, so e is still
//!   readable. Harvested
//!   from the #10003 review (probe nest_rethrow).
module Conf;

public class Program
  public static method Nre(): int
    var s: string? := null;
    return s!.Length;
  end Nre;
  public static method Main(): int
    for var i in 0..<2 do
      try
        Console.WriteLine(Program.Nre());
      catch
        var e: Exception => do
          try
            throw;
          catch
            var e2: Exception => Console.WriteLine($"{e2.CauseChain.Count} inner"),
          end try;
          Console.WriteLine($"{e.CauseChain.Count} still");
        end,
      end try;
    end for;
    return 0;
  end Main;
end Program;
