//! case: s27_5_9988
//! doc: spec
//! section: 27.5
//! title: a captured await-for record of four fields keeps its value across an await
//! rule: Modifications to a captured variable inside the lambda are visible
//!   outside, and vice versa.
//! cites: 27.5, 30.7
//! expect: run
//! output: 20562
//! notes: Trace: each element adds n*100+k*10+7, k+1 and the tag length (2, or 3 for n >= 10); over n < 12 that is 19800+684+78.
module Conf;
import System;
import System.Collections.Generic;
import System.Threading;
import System.Threading.Tasks;
public record I5(A: long, B: long, C: long, N: int);
public class C
  static async method Gn(s: int): IAsyncEnumerable<I5>
    for var k in 0..<3 do
      await Task.Delay(0);
      yield return new I5(s, k, 7L, k + 1);
    end for;
  end Gn;
  static async method Sum(n: int): Task<long>
    var t := 0L;
    var tag := "g" + n.ToString();
    await for var v in Gn(n) do
      var f := lambda(): long => v.A * 100L + v.B * 10L + v.C;
      await Task.Delay(0);
      t := t + f() + v.N + tag.Length;
    end for;
    return t;
  end Sum;
  public static async method Main(): Task<int>
    var total := 0L;
    for var i in 0..<12 do total := total + await Sum(i); end for;
    Console.WriteLine(total);
    return 0;
  end Main;
end C;
