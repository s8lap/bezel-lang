//! case: s7_7_6102
//! doc: spec
//! section: 7.7
//! title: a ??= whose right operand throws leaves the null target null
//! rule: The compound form `??=` evaluates its right-hand side, and invokes the setter, only when
//!   the assignment occurs
//! cites: 6.6, 17.12
//! expect: run
//! output: caught
//!   null
//! notes: Pins #8594: the throwing right operand never produces a value to store.
module Conf;

public class BoomException: Exception
  public constructor(message: string) base(message);
  end constructor;
end BoomException;

public class Program
  public static method Main()
    var s: string? := null;
    try
      s ??= throw new BoomException("x");
    catch
      BoomException => Console.WriteLine("caught"),
    end try;
    Console.WriteLine(s ?? "null");
  end Main;
end Program;
