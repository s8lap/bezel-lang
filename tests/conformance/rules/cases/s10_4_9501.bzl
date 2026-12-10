//! case: s10_4_9501
//! doc: spec
//! section: 10.4
//! title: FromUnderlyingOrNull through a type name, alias, nested enum and
//!   the enum body
//! rule: `FromUnderlyingOrNull` returns the declared constant whose
//!   underlying value equals `value`, or `null` when there is none.
//! cites: 10.4, 10.3
//! expect: run
//! output: True
//!   True
//!   True
//!   True
//!   True
//!   True
//! notes: Harvested from the rev-m69 review (corpus-candidates). The two
//!   instance-receiver reject candidates are not harvested: no spec sentence
//!   states the instance-receiver rejection, so its verdict is not decided by
//!   a quoted sentence.
module Conf;
// trace: Color: Red = 0, Green = 1 (10.1). FromUnderlyingOrNull(1) = Green, True; through the alias AC (0) =
//   Red, True; Outer.Inner (X = 5, Y = 6) (6) = Y, True; Color.Next(0) = FromUnderlyingOrNull(1) = Green,
//   True; (7) names no constant, null, True; for i = 99, 99 mod 3 = 0 gives Red, True. Six lines.

enum Color
  Red, Green;
  public static method Next(n: int): Color? => Color.FromUnderlyingOrNull(n + 1);
end Color;

type AC := Color;

class Outer
  public enum Inner
    X := 5, Y := 6;
  end Inner;
end Outer;

public class Program
  public static method Main()
    Console.WriteLine(Color.FromUnderlyingOrNull(1) = Color.Green);
    Console.WriteLine(AC.FromUnderlyingOrNull(0) = Color.Red);
    Console.WriteLine(Outer.Inner.FromUnderlyingOrNull(6) = Outer.Inner.Y);
    Console.WriteLine(Color.Next(0) = Color.Green);
    Console.WriteLine(Color.FromUnderlyingOrNull(7) = null);
    for var i in 0..99 do
      var q := Color.FromUnderlyingOrNull(i mod 3);
      if i = 99 then Console.WriteLine(q = Color.Red); end;
    end;
  end Main;
end Program;
