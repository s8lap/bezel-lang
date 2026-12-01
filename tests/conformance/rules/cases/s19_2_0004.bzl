//! case: s19_2_0004
//! doc: spec
//! section: 19.2
//! title: a catch arm whose statement body lacks its terminating semicolon is rejected
//! rule: The statement's terminating `;` ends the arm body, and the arm separator `,` follows.
//! cites: 19.2, 31.2, A.6
//! expect: reject
//! diagnostic: expected
//! notes: Harvested from the #9953/#9958 review (rev-m01-9953, probe c_reject_catch_arm_missing_semicolon,
//!   rewritten with a legal catch pattern: the probe wrote `catch e: Exception`, which is not a
//!   CatchPattern, the binding spelling being `var e: Exception`). 31.2: the catch block's arms mirror
//!   `case` arms, and A.6 ArmBody admits a Statement "in a catch arm" whose terminating `;` ends the arm
//!   body. `return 5` with no `;` is the single error ground; the twin with `return 5;` is s19_2_0005.
module Conf;

public class Program
  private static method F(n: int): int
    try
      return 7 / n;
    catch Exception => return 5
    end try;
    return 0;
  end F;

  public static method Main()
    Console.WriteLine($"{F(1)} {F(0)}");
  end Main;
end Program;
