//! case: s29_7_9959
//! doc: spec
//! section: 29.7
//! title: breaking out of an await for runs nested finally clauses of an async iterator inner first
//! rule: in reverse order of establishment, exactly as if the body had exited at the suspension point
//! cites: 29.7, 30.7
//! expect: run
//! output: 5\ninner 2\nouter 2\nend
module Conf;

import System;
import System.Collections.Generic;
import System.Threading.Tasks;

public class Program
  static method Mk(i: int): () -> int
    return lambda() => i + 1;
  end Mk;
  static async method Gen(): IAsyncEnumerable<int>
    var f := Program.Mk(1);
    try
      var g := Program.Mk(2);
      try
        yield return f() + g();
        await Task.Delay(0);
        yield return g();
      finally
        g := f;
        Console.WriteLine($"inner {g()}");
      end;
    finally
      Console.WriteLine($"outer {f()}");
    end;
  end Gen;
  public static async method Main(): Task<int>
    await for var v in Program.Gen() do
      Console.WriteLine(v);
      break;
    end for;
    Console.WriteLine("end");
    return 0;
  end Main;
end Program;
