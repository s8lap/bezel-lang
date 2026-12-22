//! case: s28_3_5_9830
//! doc: spec
//! section: 28.3.5
//! title: a built-in property read cannot be returned through an owned return type
//! rule: Callee-side admission: every return path supplies a fresh or owned value
//! cites: 28.3.5, 28.8, 28.6, 31.4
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
