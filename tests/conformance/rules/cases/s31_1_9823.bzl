//! case: s31_1_9823
//! doc: spec
//! section: 31.1
//! title: a CauseChain borrowed from the catch binding cannot be stored in a field
//! rule: its source is the runtime, and its lifetime is the arm body's.
//! cites: 31.1, 28.3
//! expect: reject
//! diagnostic: arm
//! issue: 8727
module Conf;

public class Holder
  public Chain: Array<ExceptionInfo>? := null;
end Holder;

public class Program
  public static method Main(): int
    var h := new Holder();
    try
      using var a := new InvalidOperationException("inner");
      throw new InvalidOperationException("outer", a);
    catch
      var e: InvalidOperationException => do h.Chain := e.CauseChain; end,
    end try;
    Console.WriteLine(h.Chain!.Count);
    return 0;
  end Main;
end Program;
