//! case: s30_14_0024
//! doc: spec
//! section: 30.14
//! title: a cancelled child's join exception names the cancellation in its CauseChain
//! rule: the entries the `(message, cause)` constructor would copy with the original as its cause — first the original's type name, message and stack-trace text, then the original's own `CauseChain`
//! cites: 30.14, 31.4
//! expect: run
//! stdout: True
//! issue: 8401
module Conf;

import System.Threading;

public class Program
  public static method Entry(): int
    throw new OperationCanceledException("stop");
  end Entry;

  public static async method Main(): Task
    using var t := Domain.Spawn(Program.Entry);
    try
      var n := await t;
    catch
      var ex: DomainFaultedException => do
        if ex.CauseChain.Count >= 1 then
          Console.WriteLine(ex.CauseChain[0].TypeName.EndsWith("OperationCanceledException"));
        else
          Console.WriteLine("no snapshot");
        end if;
      end,
    end try;
  end Main;
end Program;
