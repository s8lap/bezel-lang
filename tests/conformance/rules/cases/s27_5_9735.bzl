//! case: s27_5_9735
//! doc: spec
//! section: 27.5
//! title: an out write to a captured local is seen by the closures that capture it
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice
//!   versa.
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 200
//! notes: Harvested from the #9738 review (r43-rev-c237-9738, probe r22_out_write_two_lambdas;
//!   calls are sequenced as statements). Spec 22.3 copy-out writes the callee's value into the
//!   captured local on normal return.
module Conf;

public class Holder
  public a: () -> int := lambda() => 0;
  public b: () -> int := lambda() => 0;
end Holder;

public class Program
  public static method Fill(out x: string, n: int)
    x := "ccc" + n.ToString();
  end Fill;

  public static method Make(h: Holder, n: int)
    var s := "a" + n.ToString();
    h.a := lambda() => s.Length;
    h.b := lambda() => do s := s + "x"; return s.Length; end;
    Program.Fill(out s, n);
  end Make;

  public static method Main(): int
    var total := 0;
    var h := new Holder();
    for var i in 0 ..< 10 do
      Program.Make(h, i);
      total += h.a();
      total += h.b();
      total += h.a();
      h.a := lambda() => 1;
      total += h.b();
    end for;
    Console.WriteLine(total);
    return 0;
  end Main;
end Program;
