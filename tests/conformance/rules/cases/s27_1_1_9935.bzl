//! case: s27_1_1_9935
//! doc: spec
//! section: 27.1.1
//! title: a (string) -> int function value is not usable where (int) -> int is expected
//! rule: A function-typed value may be used where a different function type is expected under one narrow
//!   variance rule; everything else requires an exact match
//! cites: 27.1.1, 5.1
//! expect: reject
//! diagnostic: exact match
//! issue: 9956
//! notes: A non-generic slot: a string parameter slot against int has no variance relation. Harvested from
//!   the #9956 review (rev-c14-9956, moved gtest control).
module Conf;

public static class C
  public static method Use(cmp: (int) -> int): int
    return 0;
  end Use;
end C;

public class Program
  public static method Main()
    var f: (string) -> int := lambda(s) => 0;
    Console.WriteLine($"{C.Use(f)}");
  end Main;
end Program;
