//! case: s31_4_9926
//! doc: spec
//! section: 31.4
//! title: a class under an imported OperationCanceledException subclass may not list IFailure
//! rule: And a class with `OperationCanceledException` in its base chain may not implement
//!   it: listing `IFailure`, or an interface extending it, on such a class is a compile
//!   error at the declaration, so cancellation is cancellation in every subclass.
//! cites: 31.4, 2.2
//! expect: reject
//! diagnostic: base chain
//! issue: 8416
module App;

import Lib;

public class Child(message: string): Halt(message), IFailure
end Child;

public class Program
  public static method Main()
  end Main;
end Program;
