//! case: s21_4_9919
//! doc: spec
//! section: 21.4
//! title: an int? element is lifted into a double? annotation: a present value converts, null stays
//!   null
//! rule: `S?` implicitly converts to `T?` whenever `S` implicitly converts to `T` — a present value
//!   converts by the underlying conversion, `null` converts to `null` (`int?` → `long?`)
//! cites: 21.4, 5.1
//! expect: run
//! output: 1
//!   0.5
//!   -3
//! issue: 9988
//! notes: int converts to double (5.1 table), so int? converts to double? by the lifting rule; the
//!   present values print as the doubles 1 and -3 (stdlib 2.18 shortest rendering) and null selects
//!   the 0.5 fallback.
module Conf;
// trace: elements 1, null, -3 (int?); each lifts to double? by 5.1: 1.0, null, -3.0
// trace: x ?? 0.5 prints 1 (the shortest rendering of 1.0), 0.5, -3

public class Program
  public static method Main()
    var a := new Array<int?>();
    a.Add(1);
    a.Add(null);
    a.Add(-3);
    for var x: double? in a do
      Console.WriteLine(x ?? 0.5);
    end;
  end Main;
end Program;
