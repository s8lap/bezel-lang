//! case: s27_5_9959
//! doc: spec
//! section: 27.5
//! title: function locals captured in an async iterator stay shared across await and yield
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice versa
//! cites: 27.5, 30.7
//! expect: run
//! output: 3\n102\n101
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
    var g := f;
    f := lambda() => g() + 1;
    yield return f();
    g := Program.Mk(100);
    await Task.Delay(0);
    yield return f();
    f := g;
    yield return f();
  end Gen;
  public static async method Main(): Task<int>
    await for var v in Program.Gen() do
      Console.WriteLine(v);
    end for;
    return 0;
  end Main;
end Program;
