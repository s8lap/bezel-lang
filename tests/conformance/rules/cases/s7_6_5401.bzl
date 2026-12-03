//! case: s7_6_5401
//! doc: spec
//! section: 7.6
//! title: a null function value invoked with `?(args)` evaluates no argument expression
//! rule: the function-valued operand is evaluated first, and when it is null the
//!   invocation does not occur and the argument expressions are not evaluated
//! cites: 7.5
//! expect: run
//! output: 0
//!   0
//! issue: 10262
//! notes: The function value `h` is null on every iteration, so the invocation does not
//!   occur and the argument expression `Tag(i)` is not evaluated: `Program.Calls` stays 0
//!   and `h?(...)` is null, so `?? 0` adds 0: output 0 and 0.
module P;
class Program
  public static Calls: int := 0;
  public static method Tag(i: int): string
    Program.Calls := Program.Calls + 1;
    return "q" + i.ToString();
  end Tag;
  public static method Main(): int
    var acc := 0;
    var h: ((string) -> int)? := null;
    for var i in 0..<200 do
      acc := acc + (h?(Tag(i)) ?? 0);
    end for;
    Console.WriteLine(Program.Calls);
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
