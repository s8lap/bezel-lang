//! case: s7_6_5402
//! doc: spec
//! section: 7.6
//! title: a non-null function value invoked with `?(args)` evaluates the argument and performs the call
//! rule: the function-valued operand is evaluated first, and when it is null the
//!   invocation does not occur and the argument expressions are not evaluated
//! cites: 7.5
//! expect: run
//! output: 200
//!   690
//! issue: 10262
//! notes: The admitting twin of s7_6_5401: `h` is non-null, so `Tag(i)` is evaluated once
//!   per iteration (Calls = 200) and h returns the length of "q" + i.ToString(): 10*2 +
//!   90*3 + 100*4 = 690.
module P;
class Program
  public static Calls: int := 0;
  public static method Tag(i: int): string
    Program.Calls := Program.Calls + 1;
    return "q" + i.ToString();
  end Tag;
  public static method Main(): int
    var acc := 0;
    var h: ((string) -> int)? := lambda(s: string): int => s.Length;
    for var i in 0..<200 do
      acc := acc + (h?(Tag(i)) ?? 0);
    end for;
    Console.WriteLine(Program.Calls);
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
