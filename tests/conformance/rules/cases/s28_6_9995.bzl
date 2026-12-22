//! case: s28_6_9995
//! doc: spec
//! section: 28.6
//! title: a built-in property read cannot be stored into an owned field
//! rule: A borrow stored into an owned location — an `owned` field, an owning-collection slot, or
//!   an owned-state binding
//! cites: 28.6, 31.4
//! expect: reject
//! diagnostic: borrow
//! issue: 10901
module Conf;

public class Keep
  private owned _c: Array<ExceptionInfo>;
  public constructor(e: Exception)
    _c := e.CauseChain;
  end constructor;
  public property Count: int => _c.Count;
end Keep;

public class Program
  public static method Main(): int
    using var cause := new Exception("cause");
    using var e := new Exception("y", cause);
    using var k := new Keep(e);
    Console.WriteLine(k.Count);
    return 0;
  end Main;
end Program;
