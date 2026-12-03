//! case: s7_5_5402
//! doc: spec
//! section: 7.5
//! title: a non-null receiver of `?.` evaluates the argument and performs the call
//! rule: The receiver is evaluated first; if it is null the access does not occur and
//!   nothing to its right in the chain is evaluated — no member is read, no call is
//!   performed, and the argument and index expressions of the skipped suffixes are not
//!   evaluated either.
//! cites: 7.1
//! expect: run
//! output: 200
//!   690
//! issue: 10256
//! notes: The admitting twin of s7_5_5401: the receiver is non-null, so the access occurs
//!   and `Tag(i)` is evaluated once per iteration (Calls = 200); Consume returns the
//!   length of "q" + i.ToString(): 10*2 + 90*3 + 100*4 = 690.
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
    var p: Program? := new Program();
    for var i in 0..<200 do
      acc := acc + (p?.Consume(Tag(i)) ?? 0);
    end for;
    Console.WriteLine(Program.Calls);
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
