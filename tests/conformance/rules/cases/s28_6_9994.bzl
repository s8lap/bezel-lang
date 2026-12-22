//! case: s28_6_9994
//! doc: spec
//! section: 28.6
//! title: a built-in property read cannot be returned through an owned return type
//! rule: A borrow stored into an owned location — an `owned` field, an owning-collection slot, or
//!   an owned-state binding
//! cites: 28.6, 28.8, 31.4
//! expect: reject
//! diagnostic: borrow
//! issue: 10901
//! notes: The caller would dispose a value the exception still owns.
module Conf;

public class Sink
  public static method Take(e: Exception): owned Array<ExceptionInfo>
    return e.CauseChain;
  end Take;
end Sink;

public class Program
  public static method Main(): int
    using var cause := new Exception("cause");
    using var e := new Exception("y", cause);
    using var c := Sink.Take(e);
    Console.WriteLine(c.Count);
    return 0;
  end Main;
end Program;
