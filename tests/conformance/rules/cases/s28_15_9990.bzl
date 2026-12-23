//! case: s28_15_9990
//! doc: spec
//! section: 28.15
//! title: a using var enumerator held across an await in an async iterator lives to scope end
//! rule: A local instance in an async body may be live across a suspension
//! cites: 28.15, 29.2, 29.7
//! expect: run
//! output: 1\n2\n100
//! issue: 8490
//! notes: Trace: e is owned by the frame; the loop yields 1 and 2, then 100, and e is disposed at scope end.
module Conf;
import System;
import System.Collections.Generic;
import System.Threading;
import System.Threading.Tasks;
public class Program
  static method Sub(n: int): IEnumerable<int>
    yield return n;
    yield return n + 1;
  end Sub;
  static async method Gen(n: int): IAsyncEnumerable<int>
    using var e := Sub(n).GetEnumerator();
    while e.MoveNext() do
      yield return e.Current;
      await Task.Delay(0);
    end while;
    yield return 100;
  end Gen;
  public static async method Main(): Task<int>
    await for var v in Gen(1) do Console.WriteLine(v); end for;
    return 0;
  end Main;
end Program;
