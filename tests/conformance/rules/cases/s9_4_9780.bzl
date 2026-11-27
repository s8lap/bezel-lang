//! case: s9_4_9780
//! doc: spec
//! section: 9.4
//! title: a member storing a closure over a bare receiver component into a class field leaves it
//!   callable
//! rule: captures the fixed receiver value by copy, taken at the closure's formation into its heap
//!   capture cell
//! cites: 9.4, 27.5, 28.9
//! expect: run
//! stdout: 211
//! notes: Harvested from the #9618 review (r43-rev-c163-9618, probe
//!   r10_member_stores_lambda_into_field). The lambda in Reg names V through a bare member read,
//!   so it captures the fixed receiver value by copy; it is stored into the class field F and
//!   outlives the call and the loop iteration's local b. Reg returns K = 1 each time: 200. The
//!   kept closure is the last one, whose V is "abcdefgh199" (11 chars): 200 + 11 = 211. Leak-only
//!   on base.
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
  public static method Main()
    using var h := new FHolder();
    var total := 0;
    for var i in 0 ..< 200 do
      var s := "abcdefgh" + i.ToString();
      var b := new Box(s, 1);
      total := total + b.Reg(h);
    end for;
    total := total + h.F();
    Console.WriteLine(total);
  end Main;
end Program;
