//! case: s7_7_6103
//! doc: spec
//! section: 7.7
//! title: a ??= over a non-null target never evaluates a throwing right operand
//! rule: The compound form `??=` evaluates its right-hand side, and invokes the setter, only when
//!   the assignment occurs
//! cites: 6.6, 17.12
//! expect: run
//! stdout: v
//! notes: Admitting twin of the null-target ??= throw case (#8594).
module Conf;

public class BoomException: Exception
  public constructor(message: string) base(message);
  end constructor;
end BoomException;

public class Program
  public static method Main()
    var s: string? := "v";
    s ??= throw new BoomException("x");
    Console.WriteLine(s ?? "null");
  end Main;
end Program;
