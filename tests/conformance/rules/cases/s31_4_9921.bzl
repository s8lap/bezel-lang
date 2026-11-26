//! case: s31_4_9921
//! doc: spec
//! section: 31.4
//! title: an abstract class under OperationCanceledException may not list IFailure
//! rule: And a class with `OperationCanceledException` in its base chain may not implement
//!   it: listing `IFailure`, or an interface extending it, on such a class is a compile
//!   error at the declaration, so cancellation is cancellation in every subclass.
//! cites: 31.4
//! expect: reject
//! diagnostic: base chain
//! issue: 8416
module Conf;

public abstract class Halt(message: string): OperationCanceledException(message), IFailure
end Halt;

public class Program
  public static method Main()
    Console.WriteLine("ok");
  end Main;
end Program;
