//! case: s29_7_9990
//! doc: spec
//! section: 29.7
//! title: Dispose during a pending advance defers to it, runs the finally and settles false
//! rule: Such a disposal neither waits nor raises
//! cites: 29.7, 30.7, 28.12
//! expect: run
//! output: t=380 total=190
//! issue: 5900
//! notes: Trace: each Run adds 2n from the first element; the second advance is at Task.Delay when e is disposed, so it settles false after the finally adds n. Sum of 2n for n < 20 is 380, of n is 190.
module Conf;
import System;
import System.Collections.Generic;
import System.Threading;
import System.Threading.Tasks;
public class Lib
  public static Total: int := 0;
end Lib;
public class Program
  static async method Gen(n: int): IAsyncEnumerable<int>
    try
      yield return n + n;
      await Task.Delay(1);
      yield return n;
    finally
      Lib.Total := Lib.Total + n;
    end;
  end Gen;
  static async method Run(n: int): Task<int>
    var t := 0;
    using var s := Gen(n);
    using var e := s.GetAsyncEnumerator();
    if await e.MoveNextAsync() then t := t + e.Current; end if;
    var pending := e.MoveNextAsync();
    e.Dispose();
    var more := await pending;
    if more then t := t + 1000; end if;
    return t;
  end Run;
  public static async method Main(): Task<int>
    var t := 0;
    for var i in 0..<20 do t := t + await Run(i); end for;
    Console.WriteLine($"t={t} total={Lib.Total}");
    return 0;
  end Main;
end Program;
