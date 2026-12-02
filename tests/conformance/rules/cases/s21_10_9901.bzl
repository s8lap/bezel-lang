//! case: s21_10_9901
//! doc: spec
//! section: 21.10
//! title: a local record declared in a while body is admitted
//! rule: `LocalTypeDecl` is admitted wherever a `Statement` is: method, constructor, destructor,
//!   and accessor bodies, lambda `do`-bodies, `do … end` blocks, loop bodies, and
//!   statement-position arm bodies.
//! cites: 21.10
//! expect: run
//! output: 1
//! issue: 10121
//! notes: Harvested from rev-m87 (#10121) (h14). 
module Conf;
// trace: Loop bodies admit a LocalTypeDecl; the loop runs once (total 0 -> 1), F returns 1, Main prints 1.

public class Program
  private static method F(): int
    var total := 0;
    while total < 1 do
      record R(x: int);
      total := total + 1;
    end;
    return total;
  end F;

  public static method Main()
    Console.WriteLine($"{F()}");
  end Main;
end Program;
