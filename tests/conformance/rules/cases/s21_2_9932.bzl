//! case: s21_2_9932
//! doc: spec
//! section: 21.2
//! title: bool conditions are admitted in an if, an if-expression, a coalesced nullable and a case guard
//! rule: The condition must be `bool`.
//! cites: 21.2, 4.1
//! expect: run
//! output: x
//!   z
//!   2
//! issue: 10026
//! notes: Harvested from the #10026 review (rev-m35, probe s21_2_admit_bool_every_position; the sole
//!   probe the review designates). Admitting twin of s21_2_9930 and s21_2_9931: a bool-returning call,
//!   a bool expression built with and/not/or in an if-expression, `z ?? false` for a bool?, and a
//!   `when` guard comparison are all bool-typed conditions.
module Conf;
// trace: b.Yes() is true so "x" prints. q: true and not true or true = (true and false) or true =
// trace: true, so q = 1. z is true, so (z ?? false) holds and "z" prints. k = 3 and the guard t > 1
// trace: holds, so r = 1; the last line prints q + r = 1 + 1 = 2

public class Box
  public method Yes(): bool
    return true;
  end Yes;
end Box;

public class Program
  public static method Main()
    var b := new Box();
    if b.Yes() then
      Console.WriteLine("x");
    end if;
    var q := (if b.Yes() and not b.Yes() or true then 1 else 2);
    var z: bool? := true;
    if (z ?? false) then
      Console.WriteLine("z");
    end if;
    var k := 3;
    var r := (case k of
      var t when t > 1 => 1,
      _ => 2
    );
    Console.WriteLine(q + r);
  end Main;
end Program;
