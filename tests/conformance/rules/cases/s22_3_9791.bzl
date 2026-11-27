//! case: s22_3_9791
//! doc: spec
//! section: 22.3
//! title: a fresh closure copied out into an element of an Array of functions replaces that element
//! rule: on normal return the slot's value is copied to the caller's recipient
//! cites: 22.3, 28.9
//! expect: run
//! stdout: 1600
//! notes: Harvested from the #9551 review (r43-rev-c159-9551, probe q2). Each iteration builds [1, 2]
//!   closures, overwrites element 1 through out (7), and sums element 0 (1) and element 1 (7):
//!   200 * 8 = 1600. Leak-only on the base.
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
    for var i in 0 ..< 200 do
      var arr: Array<() -> int> := [lambda() => 1, lambda() => 2];
      Program.Fresh(out arr[1]);
      sum := sum + arr[0]() + arr[1]();
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
