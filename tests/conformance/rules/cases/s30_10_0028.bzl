//! case: s30_10_0028
//! doc: spec
//! section: 30.10
//! title: WhenAll raises the first non-successful input in input order, a fault before a disposed input
//! rule: Where it is the first in input order, the runtime raises a fresh
//!   `InvalidOperationException`
//! cites: 30.10
//! expect: run
//! output: fault
//!   True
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
    using var f := Work.Fail();
    var a := Work.Late(1);
    using var b := Work.Late(2);
    using var ts := new Array<Task<string>>();
    ts.Add(f);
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
