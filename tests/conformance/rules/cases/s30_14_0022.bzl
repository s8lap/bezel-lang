//! case: s30_14_0022
//! doc: spec
//! section: 30.14
//! title: a join's exception carries the original's type name in its CauseChain
//! rule: the entries the `(message, cause)` constructor would copy with the original as its cause — first the original's type name, message and stack-trace text, then the original's own `CauseChain`
//! cites: 30.14, 31.4
//! expect: run
//! stdout: 1
//!   True
//! issue: 8401
module Conf;

import System.Threading;

public class Program
  public static method Entry(): int
    var xs := new Array<int>(2, 0);
    return xs[5];
  end Entry;

  public static async method Main(): Task
    using var t := Domain.Spawn(Program.Entry);
    try
      var n := await t;
    catch
      var ex: DomainFaultedException => do
        Console.WriteLine(ex.CauseChain.Count);
        if ex.CauseChain.Count >= 1 then
          Console.WriteLine(ex.CauseChain[0].TypeName.EndsWith("IndexOutOfRangeException"));
        else
          Console.WriteLine("no snapshot");
        end if;
      end,
    end try;
  end Main;
end Program;
