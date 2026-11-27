//! case: s22_4_9790
//! doc: spec
//! section: 22.4
//! title: a discarded function-typed out argument takes nothing even if the callee replaces its source
//! rule: write `out _`, which already means exactly this
//! cites: 22.4, 17.13, 22.3, 28.9
//! expect: run
//! stdout: 1800
//! notes: Harvested from the #9551 review (r43-rev-c159-9551, probe q4). Borrow and BorrowRep copy a
//!   closure out to `out _`, which binds nothing; BorrowRep then replaces b.F with the 9-closure.
//!   Base-green control (clean on both arms); it guards a fix that gives the discard a reference
//!   of its own.
module Conf;

public class Hold
  public F: () -> int;

  public constructor(n: int)
    this.F := lambda() => n;
  end constructor;
end Hold;

public class Program
  public static method Borrow(out x: () -> int, src: Hold)
    x := src.F;
  end Borrow;

  public static method BorrowRep(out x: () -> int, src: Hold)
    x := src.F;
    src.F := lambda() => 9;
  end BorrowRep;

  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      var b := new Hold(2);
      Program.Borrow(out _, b);
      Program.BorrowRep(out _, b);
      sum := sum + b.F();
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
