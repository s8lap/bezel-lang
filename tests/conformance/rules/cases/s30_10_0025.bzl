//! case: s30_10_0025
//! doc: spec
//! section: 30.10
//! title: a typed local holding the literal selects the borrowing WhenAll
//! rule: bind the literal to a local of the intended type first (`var all: Array<Task> := [t1, t2];`)
//! cites: 15.4, 22.6, 30.10
//! expect: run
//! stdout: 1
//!   200
//!   done
//! issue: 9432
module Conf;

public class Program
  public static async method SayAsync(ms: int): Task
    await Task.Delay(ms);
    Console.WriteLine(ms);
  end SayAsync;

  public static async method Main(): Task
    using var t1 := SayAsync(1);
    using var t2 := SayAsync(200);
    var all: Array<Task> := [t1, t2];
    await Task.WhenAll(all);
    Console.WriteLine("done");
  end Main;
end Program;
