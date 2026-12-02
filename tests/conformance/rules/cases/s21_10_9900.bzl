//! case: s21_10_9900
//! doc: spec
//! section: 21.10
//! title: a local record declared in a plain try body is admitted
//! rule: `LocalTypeDecl` is admitted wherever a `Statement` is: method, constructor, destructor,
//!   and accessor bodies, lambda `do`-bodies, `do … end` blocks, loop bodies, and
//!   statement-position arm bodies.
//! cites: 21.10
//! expect: run
//! output: 1
//! issue: 10121
//! notes: Harvested from rev-m87 (#10121) (h14). 
module Conf;
// trace: A try body is a statement list, so a LocalTypeDecl (A.6 Statement) is admitted; the body returns 1 without throwing, so Main prints 1. If the declaration were rejected the program would not compile.

public class Program
  private static method F(): int
    try
      record R(x: int);
      return 1;
    catch ArgumentException
      => return 0;
    end try;
    return 0;
  end F;

  public static method Main()
    Console.WriteLine($"{F()}");
  end Main;
end Program;
