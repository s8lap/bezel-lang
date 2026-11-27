//! case: s22_3_9794
//! doc: spec
//! section: 22.3
//! title: a generic callee's function-typed out formals copy out the same values as a non-generic one
//! rule: on normal return the slot's value is copied to the caller's recipient
//! cites: 22.3, 14.1, 28.9
//! expect: run
//! stdout: 3600
//! notes: Harvested from the #9551 review (r43-rev-c159-9551, probe q9). GBorrow copies out the
//!   source's closure and then replaces the source's own; GFresh builds a closure over its
//!   argument. Over-releases on the base.
module Conf;

public class Hold
  public F: () -> int;

  public constructor(n: int)
    this.F := lambda() => n;
  end constructor;
end Hold;

public class Program
  public static method GBorrow<T>(out x: () -> int, src: Hold, t: T)
    x := src.F;
    src.F := lambda() => 9;
  end GBorrow;

  public static method GFresh<T>(out x: () -> T, t: T)
    x := lambda() => t;
  end GFresh;

  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      var a := new Hold(1);
      var b := new Hold(2);
      Program.GBorrow(out a.F, b, 5);
      sum := sum + a.F() + b.F();
      Program.GFresh(out var f, 3);
      sum := sum + f();
      Program.GFresh(out a.F, 4);
      sum := sum + a.F();
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
