//! case: s29_7_9958
//! doc: spec
//! section: 29.7
//! title: an async iterator with await using and a conditional yield break disposes at its end
//! rule: at scope end the generated code awaits `DisposeAsync()` under the ordinary async driver
//! cites: 29.7, 28.12, 30.7
//! expect: run
//! output: 1\ndisposed\nend
//! issue: 11080
module Conf;

import System;
import System.Collections.Generic;
import System.Threading.Tasks;

public class ARes: IAsyncDisposable
  public constructor() end constructor;
  public async method DisposeAsync(): Task
    await Task.Delay(0);
    Console.WriteLine("disposed");
  end DisposeAsync;
  destructor
  end destructor;
end ARes;
public class Program
  static async method Gen(n: int): IAsyncEnumerable<int>
    await using var r := new ARes();
    await Task.Delay(0);
    if n < 0 then yield break; end if;
    yield return n;
  end Gen;
  public static async method Main(): Task<int>
    await for var v in Program.Gen(1) do
      Console.WriteLine(v);
    end for;
    Console.WriteLine("end");
    return 0;
  end Main;
end Program;
