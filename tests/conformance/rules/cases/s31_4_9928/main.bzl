//! case: s31_4_9928
//! doc: spec
//! section: 31.4
//! title: a record implementing an imported interface that extends IFailure is rejected
//! rule: Only an `Exception`-derived class: a record, an enum, a choice, or a class outside
//!   the `Exception` family that lists `IFailure`, or an interface extending it, is a
//!   compile error at the declaration.
//! cites: 31.4, 2.2
//! expect: reject
//! diagnostic: exception-derived class
//! issue: 8416
module App;

import Lib;

public record R(V: int): ITrans;

public class Program
  public static method Main()
  end Main;
end Program;
