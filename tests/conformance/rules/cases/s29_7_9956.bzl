//! case: s29_7_9956
//! doc: spec
//! section: 29.7
//! title: an async iterator abandoned inside its own await for disposes the inner enumerator
//! rule: Runs the pending cleanup actions active at the point of suspension
//! cites: 29.7, 30.7
//! expect: run
//! output: 1\ninner finally\nend
//! issue: 11027
module Conf;

import System;
import System.Collections.Generic;
import System.Threading.Tasks;

public class Program
  static async method Inner(): IAsyncEnumerable<int>
    try
      yield return 1;
      yield return 2;
    finally
      Console.WriteLine("inner finally");
    end;
  end Inner;
  static async method Outer(): IAsyncEnumerable<int>
    await for var v in Program.Inner() do yield return v; end for;
  end Outer;
  public static async method Main(): Task<int>
    await for var v in Program.Outer() do
      Console.WriteLine(v);
      break;
    end for;
    Console.WriteLine("end");
    return 0;
  end Main;
end Program;
