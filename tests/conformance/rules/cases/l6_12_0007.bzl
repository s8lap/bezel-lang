//! case: l6_12_0007
//! doc: stdlib
//! section: 6.12
//! title: a Parallel.Map fault carries the body fault's snapshot
//! rule: either one carrying that fault's snapshot in `CauseChain`
//! cites: 6.12, 30.14
//! expect: run
//! stdout: True
//!   bad item
//! issue: 8401
module Conf;

import System.Threading;

public class Program
  public static method Fail(x: int): int
    throw new InvalidOperationException("bad item");
  end Fail;

  public static async method Main(): Task
    try
      var r := await Parallel.Map(new Array<int>(4, 3), Program.Fail);
    catch
      var ex: DomainFaultedException => do
        if ex.CauseChain.Count >= 1 then
          Console.WriteLine(ex.CauseChain[0].TypeName.EndsWith("InvalidOperationException"));
          Console.WriteLine(ex.CauseChain[0].Message);
        else
          Console.WriteLine("no snapshot");
        end if;
      end,
    end try;
  end Main;
end Program;
