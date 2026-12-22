//! case: s27_5_9958
//! doc: spec
//! section: 27.5
//! title: each loop iteration of an async iterator gets its own captured function local
//! rule: each execution of its declaration binds a fresh variable, so a lambda formed after it captures that execution's variable
//! cites: 27.5, 30.7
//! expect: run
//! output: 1\n11\n11\n2\n12\n12\n3\n13\n13
module Conf;

import System;
import System.Collections.Generic;
import System.Threading.Tasks;

public class Program
  static method Mk(i: int): () -> int
    return lambda() => i + 1;
  end Mk;
  static async method Gen(): IAsyncEnumerable<int>
    for var i in 0..<3 do
      var f := Program.Mk(i);
      var g := lambda() => do f := Program.Mk(i + 10); return f(); end;
      yield return f();
      await Task.Delay(0);
      yield return g();
      yield return f();
    end for;
  end Gen;
  public static async method Main(): Task<int>
    await for var v in Program.Gen() do
      Console.WriteLine(v);
    end for;
    return 0;
  end Main;
end Program;
