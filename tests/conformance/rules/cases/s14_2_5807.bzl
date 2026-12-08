//! case: s14_2_5807
//! doc: spec
//! section: 14.2
//! title: a built-in generic type is admitted at an unbounded type parameter
//! rule: Any type, nullable or not. T is treated conservatively as possibly nullable.
//! cites: 14.2
//! expect: run
//! output: 1
//! notes: An unbounded T accepts any type (the `(none)` row), so Array<int> is
//!   admitted with nothing to violate.
module Conf;
public class Helpers
  public static method Loose<T>(): int
    return 1;
  end Loose;
end Helpers;
public class Program
  public static method Main(): int
    Console.WriteLine(Helpers.Loose<Array<int>>());
    return 0;
  end Main;
end Program;
