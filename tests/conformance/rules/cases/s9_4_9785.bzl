//! case: s9_4_9785
//! doc: spec
//! section: 9.4
//! title: a pair of mutually recursive members that store this into a class field keep the live string
//! rule: its own bytes, the references it holds included
//! cites: 9.4, 28.9
//! expect: run
//! stdout: 211
//! notes: Harvested from the #9618 review (r43-rev-c163-9618, probe r07b_mutual_recursion_stores). A(3,
//!   h) runs A(3), B(2), A(2), B(1), A(1), B(0), A(0), which returns K = 1; B stores this into
//!   h.Kept at each of its three activations. 200 * 1 = 200, plus Kept!.V.Length = 11
//!   ("abcdefgh199"): 211. Leak-only on base.
module Conf;

public class Holder
  public Kept: Box? := null;
end Holder;

public record Box(V: string, K: int)
  public method A(n: int, h: Holder): int
    if n = 0 then
      return K;
    end if;
    return this.B(n - 1, h);
  end A;

  public method B(n: int, h: Holder): int
    h.Kept := this;
    return this.A(n, h);
  end B;
end Box;

public class Program
  public static method Main()
    using var h := new Holder();
    var total := 0;
    for var i in 0 ..< 200 do
      var s := "abcdefgh" + i.ToString();
      var b := new Box(s, 1);
      total := total + b.A(3, h);
    end for;
    total := total + h.Kept!.V.Length;
    Console.WriteLine(total);
  end Main;
end Program;
