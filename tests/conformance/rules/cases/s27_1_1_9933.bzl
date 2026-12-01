//! case: s27_1_1_9933
//! doc: spec
//! section: 27.1.1
//! title: a (int, int) -> int function value is not usable where (T) -> int is expected
//! rule: a value is never usable at a function type with a different number of parameter slots, whatever
//!   the slots' types
//! cites: 27.1.1, 14.5
//! expect: reject
//! diagnostic: parameter slots
//! issue: 9956
//! notes: §14.5 phase 1 unifies a function-typed parameter only against a function type of the same
//!   parameter count, so no T is bound and the call has no applicable candidate. Accepting twin:
//!   s14_5 case with a (T) -> T parameter. Harvested from the #9956 review (rev-c14-9956, moved gtest
//!   control).
module Conf;

public static class C
  public static method Take<T>(f: (T) -> int): int
    return 0;
  end Take;
end C;

public class Program
  public static method Main()
    var g: (int, int) -> int := lambda(a, b) => a + b;
    Console.WriteLine($"{C.Take(g)}");
  end Main;
end Program;
