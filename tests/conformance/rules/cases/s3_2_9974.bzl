//! case: s3_2_9974
//! doc: spec
//! section: 3.2
//! title: an inline array literal of two awaited values keeps both elements
//! rule: A value type is copied on assignment; each variable holds an independent
//!   value.
//! cites: 15.1, 30.1
//! expect: run
//! stdout: 7 8
//! issue: 11219
//! notes: issue 11219
module Conf;
import System;
import System.Threading.Tasks;
public class Program
  static async method D(k: int): Task<int>
    await Task.Delay(1);
    return k;
  end D;
  static async method Mk(k: int): Task<[2]int>
    return [await D(k), await D(k + 1)];
  end Mk;
  public static async method Main(): Task<int>
    var x := await Mk(7);
    Console.WriteLine($"{x[0]} {x[1]}");
    return 0;
  end Main;
end Program;
