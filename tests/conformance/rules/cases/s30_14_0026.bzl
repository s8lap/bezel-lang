//! case: s30_14_0026
//! doc: spec
//! section: 30.14
//! title: a nested join carries the inner join's snapshot after its own
//! rule: the entries the `(message, cause)` constructor would copy with the original as its cause — first the original's type name, message and stack-trace text, then the original's own `CauseChain`
//! cites: 30.14, 31.4
//! expect: run
//! stdout: 2
//!   True
//!   True
//! issue: 8401
module Conf;

import System.Threading;
import System.IO;

public class Program
  public static method Inner(): int
    throw new FileNotFoundException("app.toml");
  end Inner;
  public static async method Entry(): Task<int>
    using var t := Domain.Spawn(Program.Inner);
    return await t;
  end Entry;

  public static async method Main(): Task
    using var t := Domain.Spawn(Program.Entry);
    try
      var n := await t;
    catch
      var ex: DomainFaultedException => do
        Console.WriteLine(ex.CauseChain.Count);
        if ex.CauseChain.Count >= 2 then
          Console.WriteLine(ex.CauseChain[0].TypeName.EndsWith("DomainFailedException"));
          Console.WriteLine(ex.CauseChain[1].TypeName.EndsWith("FileNotFoundException"));
        else
          Console.WriteLine("no snapshot");
        end if;
      end,
    end try;
  end Main;
end Program;
