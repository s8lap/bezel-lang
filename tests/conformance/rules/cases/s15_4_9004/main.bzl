//! case: s15_4_9004
//! doc: spec
//! section: 15.4
//! title: an imported method's Set<int> parameter admits a collection literal
//! rule: `Set<T>` and `OwningSet<T>` (sets).
//! cites: 2.8.2
//! expect: run
//! output: 7
//! issue: 10821
//! notes: Harvested from rev-m125; two modules. §15.4 lists Set<T> among the targets that admit a
//!   collection literal, and §2.8.2 rule 2 makes the imported formal behave as a same-module one, so
//!   L9004.S([1]) is admitted and returns 7.
module App;
import Lib;

public class Program
  public static method Main()
    Console.WriteLine(L9004.S([1]));
  end Main;
end Program;
