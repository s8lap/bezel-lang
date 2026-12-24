//! case: s30_10_0031
//! doc: spec
//! section: 30.10
//! title: WhenAny reports the index of a disposed input that settles first
//! rule: `Task.WhenAny` does not follow this rule: it reports the index of the first input to
//!   settle
//! cites: 30.10
//! expect: run
//! output: 1
//! issue: 11160
module Conf;

import System.Collections.Generic;
import System.Threading;
import System.Threading.Tasks;

public class Program
  public static async method Main(): Task
    var a := Task.Delay(2);
    using var b := Task.Delay(300);
    using var ts := new Array<Task>();
    ts.Add(b);
    ts.Add(a);
    using var any := Task.WhenAny(ts);
    a.Dispose();
    Console.WriteLine(await any);
  end Main;
end Program;
