//! case: s37_3_7004
//! doc: spec
//! section: 37.3
//! title: an indexer read is a borrow, and awaiting it is admitted
//! rule: A getter is a borrow-producing position — properties and indexers do not
//!   carry `owned` ... so its return is always a borrow
//! cites: 37.3, 36.4, 30.5
//! expect: run
//! output: end
//! notes: The accepting twin of s37_3_7001: the same indexer read, awaited
//!   instead of disposed. A borrow is not a disposal, so the await is
//!   admitted and the program prints "end".
module Conf;
import System;
import System.Threading.Tasks;
public class Bx
  private owned _t: Task := Task.Delay(0);
  public property [i: int]: Task => this._t;
end Bx;
public class Program
  public static async method Main(): Task<int>
    using var b := new Bx();
    await b[0];
    Console.WriteLine("end");
    return 0;
  end Main;
end Program;
