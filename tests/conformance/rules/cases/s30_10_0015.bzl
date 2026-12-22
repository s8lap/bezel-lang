//! case: s30_10_0015
//! doc: spec
//! section: 30.10
//! title: the owning value-result WhenAll delivers results in input order
//! rule: the value-result overload completes with the results in input order
//! cites: 30.10
//! expect: run
//! stdout: 60
//!   20
//!   40
//! issue: 7429
module Conf;

public class Program
  public static async method DoubleAsync(ms: int): Task<int>
    await Task.Delay(ms);
    return ms * 2;
  end DoubleAsync;

  public static async method Main(): Task
    var pending := new OwningArray<Task<int>>();
    pending.Add(DoubleAsync(30));
    pending.Add(DoubleAsync(10));
    pending.Add(DoubleAsync(20));
    using var all := Task.WhenAll(move pending);
    var results := await all;
    for var r in results do
      Console.WriteLine(r);
    end for;
  end Main;
end Program;
