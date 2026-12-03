//! case: s28_3_10_5402
//! doc: spec
//! section: 28.3.10
//! title: a non-throwing callee called with a fresh string argument 200 times returns the lengths
//! rule: every owned value is disposed exactly once on every path
//! cites: 28.9, 4.6
//! expect: run
//! output: 690
//! issue: 9992
//! notes: Consume returns k.Length for k = "q" + i.ToString(): lengths 2 for i < 10, 3
//!   for i < 100, 4 for i < 200, so the sum is 10*2 + 90*3 + 100*4 = 690.
module P;
class Program
  public static method Consume(k: string): int
    return k.Length;
  end Consume;
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      acc := acc + Consume("q" + i.ToString());
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
