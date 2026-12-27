//! case: s39_2_6419
//! doc: spec
//! section: 39.2
//! title: a holder that has another value by then does not keep the replaced owner borrowed
//! rule: A borrow is live at a consume site when some path from the site reaches a later use
//!   of it
//! cites: 29.2, 35.5, 39.2
//! expect: run
//! output: 9
//!   4
//!   7
//!   5
module Conf;

public class R
  public N: int;
  public constructor(n: int) N := n; end constructor;
  destructor N := -99; end destructor;
end R;

public choice P
  One(owned V: R),
  Nil;
end P;

public class Program
  static method Best(other: R): int
    var items: [2 owned]R := [new R(1), new R(2)];
    var best: R := other;
    for var item in items do
      if item.N > 1 then
        best := other;
        items := [new R(3), new R(4)];
        break;
      end;
      best := item;
    end;
    return best.N;
  end Best;

  static method Leave(): int
    var items: [2 owned]R := [new R(1), new R(2)];
    for var item in items do
      var n := item.N;
      items := [new R(3), new R(4)];
      return items[0].N + n;
    end;
    return 0;
  end Leave;

  static method Closure(): int
    var sum := 0;
    var q := P.One(new R(2));
    case q of
      One(var v) => do
        var f := lambda(): int => v.N;
        sum := sum + f();
        f := lambda(): int => 5;
        q := P.Nil;
        sum := sum + f();
      end,
      Nil => ()
    end case;
    return sum;
  end Closure;

  static method Again(): int
    var sum := 0;
    var q := P.One(new R(4));
    var f := lambda(): int => 0;
    for var i in 0..<2 do
      case q of
        One(var v) => do
          f := lambda(): int => v.N;
          sum := sum + f();
          q := P.One(new R(1));
        end,
        Nil => ()
      end case;
    end;
    return sum;
  end Again;

  public static method Main()
    using var other := new R(9);
    Console.WriteLine(Best(other));
    Console.WriteLine(Leave());
    Console.WriteLine(Closure());
    Console.WriteLine(Again());
  end Main;
end Program;
