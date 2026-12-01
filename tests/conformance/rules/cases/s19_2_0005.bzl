//! case: s19_2_0005
//! doc: spec
//! section: 19.2
//! title: a catch arm whose statement body ends in a semicolon is admitted and returns
//! rule: The statement's terminating `;` ends the arm body, and the arm separator `,` follows.
//! cites: 19.2, 31.2, A.6
//! expect: run
//! stdout: 7 5
//! notes: Admitting twin of s19_2_0004, from the same #9953/#9958 review. Trace. F(7): `7 / 1` is 7
//!   and returns. F(0): `7 / 0` raises DivideByZeroException (6.1: division raises it when the right
//!   operand is zero; the zero is a runtime value, not a constant), an Exception, so the catch arm
//!   `=> return 5;` runs and returns 5. Line: `7 5`.
module Conf;

public class Program
  private static method F(n: int): int
    try
      return 7 / n;
    catch Exception => return 5;
    end try;
    return 0;
  end F;

  public static method Main()
    Console.WriteLine($"{F(1)} {F(0)}");
  end Main;
end Program;
