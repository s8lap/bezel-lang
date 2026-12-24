//! case: s30_10_0030
//! doc: spec
//! section: 30.10
//! title: an owning WhenAll whose inputs all succeed delivers their values
//! rule: If every input succeeded it completes successfully (for the generic form, with the
//!   results in input order)
//! cites: 30.10
//! expect: run
//! output: late 4
//!   late 1
module Conf;

import System.Collections.Generic;
import System.Threading;
import System.Threading.Tasks;

public class Work
  public static async method Late(n: int): Task<string>
    await Task.Delay(n);
    return $"late {n}";
  end Late;
end Work;

public class Program
  public static async method Main(): Task
    var ts := new OwningArray<Task<string>>();
    ts.Add(Work.Late(4));
    ts.Add(Work.Late(1));
    using var all := Task.WhenAll(move ts);
    var rs := await all;
    Console.WriteLine(rs[0]);
    Console.WriteLine(rs[1]);
  end Main;
end Program;
