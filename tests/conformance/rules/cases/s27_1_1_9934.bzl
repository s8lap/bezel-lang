//! case: s27_1_1_9934
//! doc: spec
//! section: 27.1.1
//! title: an (int) -> string function value is not usable where (T) -> int is expected
//! rule: A function-typed value may be used where a different function type is expected under one narrow
//!   variance rule; everything else requires an exact match
//! cites: 27.1.1, 14.5
//! expect: reject
//! diagnostic: exact match
//! issue: 9956
//! notes: The parameter slot binds T := int; the return slot is a string against the substituted int,
//!   which is neither an exact match nor a reference-type covariance. Harvested from the #9956 review
//!   (rev-c14-9956, moved gtest control).
module Conf;

public static class C
  public static method Use<T>(f: (T) -> int): int
    return 0;
  end Use;
end C;

public class Program
  public static method Main()
    var f: (int) -> string := lambda(s) => "x";
    Console.WriteLine($"{C.Use(f)}");
  end Main;
end Program;
