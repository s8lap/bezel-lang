//! case: s28_9_9908
//! doc: spec
//! section: 28.9
//! title: a function value read out of a Task<Object> result stays callable after the task is disposed
//! rule: Function-typed fields, parameters, and locals are not subject to
//!   `owned` annotations and carry no disposal obligation
//! cites: 28.2, 30.5
//! expect: run
//! output: 6
//! issue: 9543
module Conf;

import System.Threading;

type Fn := () -> int;

public class Program
  static async method AD(k: int): Task<Object>
    await Task.Delay(1);
    return lambda() => k;
  end AD;

  public static async method Main(): Task<int>
    var t := 0;
    for var i in 0 ..< 3 do
      using var tk := Program.AD(i);
      var o := await tk;
      t := t + (o as Fn)!();
      tk.Dispose();
      t := t + (o as Fn)!();
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
