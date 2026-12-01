//! case: s21_4_9920
//! doc: spec
//! section: 21.4
//! title: an unsigned nullable element lifted into a long? annotation keeps its unsigned value
//! rule: `S?` implicitly converts to `T?` whenever `S` implicitly converts to `T` — a present value
//!   converts by the underlying conversion, `null` converts to `null` (`int?` → `long?`)
//! cites: 21.4, 5.1
//! expect: run
//! output: 4000000000
//!   99
//! issue: 9988
//! notes: uint converts to long (5.1 table), so uint? converts to long?; the present value
//!   4000000000 is the unsigned value (a sign-extending lift would print -294967296).
module Conf;
// trace: elements 4000000000u, null (uint?); uint -> long preserves the value 4000000000 (5.1 table)
// trace: the lift gives 4000000000L, null; x ?? 99L prints 4000000000, 99

public class Program
  public static method Main()
    var a := new Array<uint?>();
    a.Add(4000000000u);
    a.Add(null);
    for var x: long? in a do
      Console.WriteLine(x ?? 99L);
    end;
  end Main;
end Program;
