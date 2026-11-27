//! case: s9_4_9781
//! doc: spec
//! section: 9.4
//! title: a callee member-calling its record parameter whose member stores a closure keeps it callable
//! rule: captures the fixed receiver value by copy, taken at the closure's formation into its heap
//!   capture cell
//! cites: 9.4, 27.5, 28.9
//! expect: run
//! stdout: 211
//! notes: Harvested from the #9618 review (r43-rev-c163-9618, probe
//!   r26_param_callee_member_stores_lambda). The parameter spelling of s9_4_9780: Use receives the
//!   record by value and calls b.Reg(h). Same arithmetic: 200 * K + the last kept closure's
//!   V.Length = 200 + 11 = 211. Leak-only on base.
module Conf;

public class FHolder
  public F: () -> int := lambda() => 0;
end FHolder;

public record Box(V: string, K: int)
  public method Reg(h: FHolder): int
    h.F := lambda() => V.Length;
    return K;
  end Reg;
end Box;

public class Program
  public static method Use(b: Box, h: FHolder): int => b.Reg(h);

  public static method Main()
    using var h := new FHolder();
    var total := 0;
    for var i in 0 ..< 200 do
      var s := "abcdefgh" + i.ToString();
      var b := new Box(s, 1);
      total := total + Program.Use(b, h);
    end for;
    total := total + h.F();
    Console.WriteLine(total);
  end Main;
end Program;
