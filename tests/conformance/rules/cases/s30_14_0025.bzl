//! case: s30_14_0025
//! doc: spec
//! section: 30.14
//! title: a DomainFailedException carries the original's snapshot too
//! rule: the entries the `(message, cause)` constructor would copy with the original as its cause — first the original's type name, message and stack-trace text, then the original's own `CauseChain`
//! cites: 30.14, 31.4
//! expect: run
//! stdout: True
//!   app.toml
//! issue: 8401
module Conf;

import System.Threading;
import System.IO;

public class Program
  public static method Entry(): int
    throw new FileNotFoundException("app.toml");
  end Entry;

  public static async method Main(): Task
    using var t := Domain.Spawn(Program.Entry);
    try
      var n := await t;
    catch
      var f: IFailure => do
        if f.CauseChain.Count >= 1 then
          Console.WriteLine(f.CauseChain[0].TypeName.EndsWith("FileNotFoundException"));
          Console.WriteLine(f.CauseChain[0].Message);
        else
          Console.WriteLine("no snapshot");
        end if;
      end,
    end try;
  end Main;
end Program;
