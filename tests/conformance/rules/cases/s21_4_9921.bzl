//! case: s21_4_9921
//! doc: spec
//! section: 21.4
//! title: a bare int element is admitted into a double? annotation by the two composed conversions
//! rule: `S` converts to `T?` via `S → T → T?`, so an `int` is admissible where a `long?` is
//!   expected
//! cites: 21.4, 5.1
//! expect: run
//! output: 3
//!   4
//! issue: 9988
//! notes: Admitting twin of the nullable-lift cases: the element is non-nullable int, which reaches
//!   double? through int -> double -> double? (5.1 composition), so the loop is admitted and prints
//!   the doubles 3 and 4.
module Conf;
// trace: elements 3, 4 (int); int -> double -> double? (5.1): 3.0, 4.0 print as 3 and 4

public class Program
  public static method Main()
    var a := new Array<int>();
    a.Add(3);
    a.Add(4);
    for var x: double? in a do
      Console.WriteLine(x ?? 0.5);
    end;
  end Main;
end Program;
