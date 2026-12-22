//! case: s28_6_9992
//! doc: spec
//! section: 28.6
//! title: Dispose on a local bound from a built-in chain property read is rejected
//! rule: `Dispose()` or a direct `DisposeAsync()` call through a borrow is a compile error.
//! cites: 28.6, 31.4
//! expect: reject
//! diagnostic: borrow
//! issue: 7155
//! notes: c is a borrowed local, its value still owned by the exception.
module Conf;

public class Program
  public static method Main(): int
    using var cause := new Exception("cause");
    using var e := new Exception("y", cause);
    var c := e.CauseChain;
    c.Dispose();
    Console.WriteLine("end");
    return 0;
  end Main;
end Program;
