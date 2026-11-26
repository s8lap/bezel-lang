//! case: s9_5_9947
//! doc: spec
//! section: 9.5
//! title: a with replacement value of a narrower integer type is converted to the span's int component
//! rule: Syntax: `recordExpr with(Name := value, ...)`. The parentheses are part of the suffix — the assignment list reads as a named-argument list
//! cites: 9.5, 5.1, 22.5
//! expect: run
//! output: 200 5
//! notes: Harvested from the #9394 review (r43-rev-m165-9394, p09_byte_value). The list reads as a named-argument
//!   list (22.5), so a `byte` value converts to the `int` component by 5.1's implicit widening, keeping
//!   the value 200 (unsigned widening, not a sign-extended -56). The buffer holds 300 slots so the
//!   resulting span is in range.
module Conf;

public class Program
  public static method Main()
    using var b := new OwningBuffer<int>(300);
    var s := b.AsSpan();
    var n: byte := 200;
    var m: byte := 5;
    var t := s with(Length := n);
    var u := s with(Start := m);
    Console.WriteLine($"{t.Length} {u.Start}");
  end Main;
end Program;
