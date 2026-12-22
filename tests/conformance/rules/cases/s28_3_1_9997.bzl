//! case: s28_3_1_9997
//! doc: spec
//! section: 28.3.1
//! title: a built-in property read cannot be the argument of an owned parameter
//! rule: Reads of storage lend: a field, property, indexer, or slot read is a borrow whose source
//!   is the storage's holder.
//! cites: 28.3.1, 28.8, 31.4
//! expect: reject
//! diagnostic: borrow
//! issue: 10901
module Conf;

public class Sink
  public static method Eat(owned a: Array<ExceptionInfo>): int
    return a.Count;
  end Eat;
end Sink;

public class Program
  public static method Main(): int
    using var cause := new Exception("cause");
    using var e := new Exception("y", cause);
    Console.WriteLine(Sink.Eat(e.CauseChain));
    return 0;
  end Main;
end Program;
