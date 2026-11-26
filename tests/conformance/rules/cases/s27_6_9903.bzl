//! case: s27_6_9903
//! doc: spec
//! section: 27.6
//! title: a conditional over two bound method references to a record's methods outlives the record local
//! rule: the instance is captured at formation — by reference for class- or interface-typed receivers, by copy
//!   for value-shaped receivers — a record, an enum, a copyable choice,
//! cites: 27.6, 9.1, 20
//! expect: run
//! stdout: 9088
//! notes: Harvested from the #9442 review (r43-rev-m177-9442, c02_conditional). The if-expression chooses between
//!   n.Desc and n.Other, both bound to a copy of the record. Trace per iteration i: for i <= 100, Other() is
//!   Name + "?" of length 42 + d(i); for i > 100 (i = 101..199, three digits), Desc() is Name + ":30" of
//!   length 44 + 3 = 47. Sum over i = 0..100 of (42 + d(i)) is 101 * 42 + 10 + 180 + 3 = 4435; over i =
//!   101..199 it is 99 * 47 = 4653. Total 4435 + 4653 = 9088.
module Conf;

public record N(Name: string, Age: int)
  public method Desc(): string => $"{Name}:{Age}";
  public method Other(): string => Name + "?";
end N;

public class Program
  private static method Mk(i: int): string => "this-is-a-fairly-long-heap-string-number-" + i.ToString();

  public static method Main()
    var total := 0;
    var i := 0;
    while i < 200 do
      var f: () -> string := lambda() => "";
      do
        var n := new N(Mk(i), 30);
        f := (if i > 100 then n.Desc else n.Other);
      end;
      total := total + f().Length;
      i := i + 1;
    end;
    Console.WriteLine(total);
  end Main;
end Program;
