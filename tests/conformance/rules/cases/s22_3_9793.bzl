//! case: s22_3_9793
//! doc: spec
//! section: 22.3
//! title: a function-typed out formal written repeatedly or per path copies out the last value written
//! rule: on normal return the slot's value is copied to the caller's recipient
//! cites: 22.3, 22.4, 28.9
//! expect: run
//! stdout: 2266
//! notes: Harvested from the #9551 review (r43-rev-c159-9551, probe q6a). Twice writes the slot three
//!   times; Paths writes it on both branches. Recipients: a field, an inline `out var`, and an
//!   initialised local. Over-releases on the base (the output differs from a clean run there).
module Conf;

public class Hold
  public F: () -> int;

  public constructor(n: int)
    this.F := lambda() => n;
  end constructor;
end Hold;

public class Program
  public static method Twice(out x: () -> int, src: Hold)
    x := src.F;
    x := lambda() => 5;
    x := src.F;
  end Twice;

  public static method Paths(out x: () -> int, src: Hold, c: bool)
    if c then
      x := src.F;
    else
      x := lambda() => 4;
    end if;
  end Paths;

  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      var a := new Hold(1);
      var b := new Hold(2);
      Program.Twice(out a.F, b);
      sum := sum + a.F();
      Program.Paths(out a.F, b, i mod 2 = 0);
      sum := sum + a.F();
      Program.Paths(out var f, b, i mod 2 = 1);
      sum := sum + f();
      var g: () -> int := lambda() => 0;
      Program.Paths(out g, b, i mod 3 = 0);
      sum := sum + g();
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
