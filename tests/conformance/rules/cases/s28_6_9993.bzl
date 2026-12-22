//! case: s28_6_9993
//! doc: spec
//! section: 28.6
//! title: the null-conditional Dispose spelling on a chain property read is rejected
//! rule: the `x?.Dispose()` / `x!.Dispose()` spellings
//! cites: 28.6, 7.5, 31.4
//! expect: reject
//! diagnostic: Dispose
//! issue: 8503
//! notes: Explicit disposal in every spelling requires a receiver the disposer owns; e?.CauseChain
//!   is a borrow of the exception.
module Conf;

public class Program
  public static method Main(): int
    using var cause := new Exception("cause");
    var e: Exception? := new Exception("y", cause);
    e?.CauseChain?.Dispose();
    Console.WriteLine("end");
    return 0;
  end Main;
end Program;
