//! case: s28_3_10_5401
//! doc: spec
//! section: 28.3.10
//! title: three throwing calls whose arguments are fresh strings each unwind and are caught
//! rule: Owned locals and owned parameters that are live when an exception propagates out
//!   of their enclosing block are disposed implicitly during stack unwinding
//! cites: 28.9, 4.6
//! expect: run
//! output: 600
//! issue: 9992
//! notes: Each of the 200 iterations runs three try blocks, and every one throws
//!   InvalidOperationException from a callee (StoreList after it stored its argument, Bad
//!   twice with a nested producer argument and with named arguments), so each catch adds
//!   1: 3 * 200 = 600. The string arguments are runtime-managed (§28.9) and the unwind
//!   releases them; the count is the same under any correct unwind, and a double release
//!   or a lost catch changes it or crashes.
module P;
class Program
  public owned Items: Stack<string>;
  public Name: string;
  public constructor() this.Items := new Stack<string>(); this.Name := "i"; end constructor;
  public method StoreList(k: string): int
    this.Items.Push(k);
    this.Name := k;
    throw new InvalidOperationException("x");
  end StoreList;
  public static method Id(s: string): string return s; end Id;
  public static method Bad(k: string, n: int): int
    throw new InvalidOperationException("x");
  end Bad;
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      try
        using var h := new Program();
        acc := acc + h.StoreList("q" + i.ToString());
      catch
        InvalidOperationException => do acc := acc + 1; end,
      end try;
      try
        acc := acc + Bad(Id("n" + i.ToString()), 1);
      catch
        InvalidOperationException => do acc := acc + 1; end,
      end try;
      try
        acc := acc + Bad(n := 2, k := "z" + i.ToString());
      catch
        InvalidOperationException => do acc := acc + 1; end,
      end try;
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
