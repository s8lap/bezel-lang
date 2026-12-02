//! case: s21_10_9902
//! doc: spec
//! section: 21.10
//! title: a local record inside a catch arm's do-end block is admitted and the arm runs
//! rule: `LocalTypeDecl` is admitted wherever a `Statement` is: method, constructor, destructor,
//!   and accessor bodies, lambda `do`-bodies, `do … end` blocks, loop bodies, and
//!   statement-position arm bodies.
//! cites: 21.10, 31.2
//! expect: run
//! output: 7
//! issue: 10121
//! notes: Harvested from rev-m87 (#10121) (h14). 
module Conf;
// trace: The try body throws ArgumentException, so the catch arm is taken; its do-end block admits a LocalTypeDecl (the declaration is unused); control falls out of the try and F returns 7, so Main prints 7.

public class Program
  private static method F(): int
    try
      throw new ArgumentException("boom");
    catch ArgumentException
      => do
           record R(x: int);
         end
    end try;
    return 7;
  end F;

  public static method Main()
    Console.WriteLine($"{F()}");
  end Main;
end Program;
