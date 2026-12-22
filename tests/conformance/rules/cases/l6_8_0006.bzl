//! case: l6_8_0006
//! doc: stdlib
//! section: 6.8
//! title: the first CauseChain entry of a join's exception holds the copied message and trace
//! rule: its first entry holds the original's `TypeName`, `Message` and `StackTrace`
//! cites: 6.8, 30.14
//! expect: run
//! stdout: True
//! issue: 8401
module Conf;

import System.Threading;

public class Program
  public static method Entry(): int
    throw new InvalidOperationException("boom");
  end Entry;

  public static async method Main(): Task
    using var t := Domain.Spawn(Program.Entry);
    try
      var n := await t;
    catch
      var ex: DomainFaultedException => do
        Console.WriteLine(ex.CauseChain.Count = 1 and ex.CauseChain[0].StackTrace = ex.FaultStackTrace and ex.CauseChain[0].Message = ex.Message);
      end,
    end try;
  end Main;
end Program;
