//! case: s30_14_0023
//! doc: spec
//! section: 30.14
//! title: the original's own causes follow its entry in the join exception's CauseChain
//! rule: the entries the `(message, cause)` constructor would copy with the original as its cause — first the original's type name, message and stack-trace text, then the original's own `CauseChain`
//! cites: 30.14, 31.4
//! expect: run
//! stdout: 2
//!   bad config
//!   True
//! issue: 8401
module Conf;

import System.Threading;

public class Program
  public static method Entry(): int
    try
      return int.Parse("x");
    catch
      var e: FormatException => throw new InvalidOperationException("bad config", e),
    end try;
  end Entry;

  public static async method Main(): Task
    using var t := Domain.Spawn(Program.Entry);
    try
      var n := await t;
    catch
      var ex: DomainFaultedException => do
        Console.WriteLine(ex.CauseChain.Count);
        if ex.CauseChain.Count >= 2 then
          Console.WriteLine(ex.CauseChain[0].Message);
          Console.WriteLine(ex.CauseChain[1].TypeName.EndsWith("FormatException"));
        else
          Console.WriteLine("no snapshot");
        end if;
      end,
    end try;
  end Main;
end Program;
