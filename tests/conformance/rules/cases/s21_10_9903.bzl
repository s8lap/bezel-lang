//! case: s21_10_9903
//! doc: spec
//! section: 21.10
//! title: a local record as the whole body of a catch arm is admitted
//! rule: `LocalTypeDecl` is admitted wherever a `Statement` is: method, constructor, destructor,
//!   and accessor bodies, lambda `do`-bodies, `do … end` blocks, loop bodies, and
//!   statement-position arm bodies.
//! cites: 21.10, 31.2
//! expect: run
//! output: 7
//! issue: 10121
//! notes: Harvested from rev-m87 (#10121) (h14). 
module Conf;
// trace: A catch arm body uses the shape of a case arm body (§31.2.2) and a statement-position arm body admits a LocalTypeDecl (A.7 ArmBody Statement). The try throws, the arm is taken, F returns 7, Main prints 7.

public class Program
  private static method F(): int
    try
      throw new ArgumentException("boom");
    catch ArgumentException
      => record R(x: int);
    end try;
    return 7;
  end F;

  public static method Main()
    Console.WriteLine($"{F()}");
  end Main;
end Program;
