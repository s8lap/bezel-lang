//! case: s30_10_0029
//! doc: spec
//! section: 30.10
//! title: an input disposed after the aggregate settled does not change its results
//! rule: The results of a `Task.WhenAll` aggregate that settled successfully are its own, and
//!   disposing an input afterwards does not change them.
//! cites: 30.10
//! expect: run
//! output: late 1
//!   late 2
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
    var a := Work.Late(1);
    using var b := Work.Late(2);
    using var ts := new Array<Task<string>>();
    ts.Add(a);
    ts.Add(b);
    using var all := Task.WhenAll(ts);
    var first := await all;
    a.Dispose();
    var rs := await all;
    Console.WriteLine(rs[0]);
    Console.WriteLine(rs[1]);
  end Main;
end Program;
