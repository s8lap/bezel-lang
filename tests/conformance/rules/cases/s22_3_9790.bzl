//! case: s22_3_9790
//! doc: spec
//! section: 22.3
//! title: a fresh closure copied out into a function-typed field replaces the field's value on every call
//! rule: on normal return the slot's value is copied to the caller's recipient
//! cites: 22.3, 28.9
//! expect: run
//! stdout: 1400
//! notes: Harvested from the #9551 review (r43-rev-c159-9551, probe q1). 200 calls of Fresh(out a.F)
//!   on the same object, each reading a.F() afterwards: 200 * 7 = 1400. Leak-only on the base
//!   (the output is the same before the fix).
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

  public static method Main(): int
    var sum := 0;
    var a := new Hold(1);
    for var i in 0 ..< 200 do
      Program.Fresh(out a.F);
      sum := sum + a.F();
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
