//! case: s22_3_9795
//! doc: spec
//! section: 22.3
//! title: a function-typed out argument overwrites a local holding a field closure without touching the field
//! rule: on normal return the slot's value is copied to the caller's recipient
//! cites: 22.3, 28.9
//! expect: run
//! stdout: 2600
//! notes: Harvested from the #9551 review (r43-rev-c159-9551, probe q12). The local f (resp. g) starts
//!   as a copy of a.F; the out call replaces the LOCAL only, so a.F and b.F keep their values.
//!   Over-releases on the base.
module Conf;

public class Hold
  public F: () -> int;

  public constructor(n: int)
    this.F := lambda() => n;
  end constructor;
end Hold;

public class Program
  public static method Fresh(out x: () -> int)
    x := lambda() => 7;
  end Fresh;

  public static method Borrow(out x: () -> int, src: Hold)
    x := src.F;
  end Borrow;

  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      var a := new Hold(1);
      var b := new Hold(2);
      var f := a.F;
      Program.Fresh(out f);
      sum := sum + f() + a.F();
      var g := a.F;
      Program.Borrow(out g, b);
      sum := sum + g() + a.F() + b.F();
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
