//! case: s7_5_5401
//! doc: spec
//! section: 7.5
//! title: a null receiver of `?.` evaluates no argument expression
//! rule: The receiver is evaluated first; if it is null the access does not occur and
//!   nothing to its right in the chain is evaluated — no member is read, no call is
//!   performed, and the argument and index expressions of the skipped suffixes are not
//!   evaluated either.
//! cites: 7.1
//! expect: run
//! output: 0
//!   0
//! issue: 10256
//! notes: The receiver `p` is null on every iteration, so the access does not occur and
//!   the argument expression `Tag(i)` of the skipped call is not evaluated:
//!   `Program.Calls` stays 0 and each `p?.Consume(...)` is null, so `?? 0` adds 0: output
//!   0 and 0.
module P;
class Program
  public static Calls: int := 0;
  public method Consume(k: string): int
    return k.Length;
  end Consume;
  public static method Tag(i: int): string
    Program.Calls := Program.Calls + 1;
    return "q" + i.ToString();
  end Tag;
  public static method Main(): int
    var acc := 0;
    var p: Program? := null;
    for var i in 0..<200 do
      acc := acc + (p?.Consume(Tag(i)) ?? 0);
    end for;
    Console.WriteLine(Program.Calls);
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
