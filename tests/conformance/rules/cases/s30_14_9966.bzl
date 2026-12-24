//! case: s30_14_9966
//! doc: spec
//! section: 30.14
//! title: the fault of a task dropped in a spawned domain does not reach the join
//! rule: its exception is swallowed, in a spawned domain as in any other (§30.10)
//! cites: 30.14, 30.10
//! expect: run
//! output: entry done
//!   main done
//! issue: 11337
module Conf;

import System.Threading;
import System.Threading.Tasks;

public class Program
  public static async method Fail(): Task
    await Task.Delay(1);
    throw new ArgumentException("dropped");
  end Fail;

  public static method Entry(): string
    using var t := Program.Fail();
    return "entry done";
  end Entry;

  public static async method Main(): Task
    using var j := Domain.Spawn(Program.Entry);
    Console.WriteLine(await j);
    await Task.Delay(20);
    Console.WriteLine("main done");
  end Main;
end Program;
