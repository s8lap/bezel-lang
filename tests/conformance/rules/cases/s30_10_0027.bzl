//! case: s30_10_0027
//! doc: spec
//! section: 30.10
//! title: WhenAll raises InvalidOperationException for a settled input disposed before the aggregate settles
//! rule: At a borrowing `Task.WhenAll`, an input that is disposed before the aggregate has
//!   settled counts as a non-successful input, whether or not it had settled by then.
//! cites: 30.10, 30.5
//! expect: run
//! output: disposed input
//!   True
//! issue: 11160
module Conf;

import System.Collections.Generic;
import System.Threading;
import System.Threading.Tasks;

public class Work
  public static async method Late(n: int): Task<string>
    await Task.Delay(3);
    return $"late {n}";
  end Late;

  public static async method Fail(): Task<string>
    await Task.Delay(1);
    throw new ArgumentException("first");
  end Fail;
end Work;

public class Program
  public static async method Main(): Task
    var a := Task.FromResult("done");
    using var b := Work.Late(2);
    using var ts := new Array<Task<string>>();
    ts.Add(a);
    ts.Add(b);
    using var all := Task.WhenAll(ts);
    a.Dispose();
    try
      var rs := await all;
      Console.WriteLine(rs.Count);
    catch
      InvalidOperationException => Console.WriteLine("disposed input"),
      ArgumentException => Console.WriteLine("fault"),
    end try;
    Console.WriteLine(b.IsCompleted);
  end Main;
end Program;
