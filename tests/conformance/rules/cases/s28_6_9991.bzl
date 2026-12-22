//! case: s28_6_9991
//! doc: spec
//! section: 28.6
//! title: Dispose on a built-in chain property read is rejected
//! rule: `Dispose()` or a direct `DisposeAsync()` call through a borrow is a compile error.
//! cites: 28.6, 31.4
//! expect: reject
//! diagnostic: borrow
//! notes: CauseChain is a property read, so a borrow of the exception. Accepting twin: the next
//!   using var case. Harvested from the #10013 review.
module Conf;

public class Program
  public static method Main(): int
    using var cause := new Exception("cause");
    using var e := new Exception("y", cause);
    e.CauseChain.Dispose();
    Console.WriteLine(e.CauseChain.Count);
    return 0;
  end Main;
end Program;
