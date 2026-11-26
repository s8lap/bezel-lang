//! case: s27_6_9900
//! doc: spec
//! section: 27.6
//! title: a bound method reference over a choice local or by-value parameter is returned and outlives it
//! rule: the instance is captured at formation — by reference for class- or interface-typed receivers, by copy
//!   for value-shaped receivers — a record, an enum, a copyable choice,
//! cites: 27.6, 35.2
//! expect: run
//! stdout: 17394
//! notes: Harvested from the #9442 review (r43-rev-m177-9442, a03_return_mref). Get forms s.Size over a local
//!   choice and returns it; Pass forms s.Size over a by-value parameter and returns it, and the caller then
//!   reassigns its own variable. Both references hold COPIES taken at formation. Trace per iteration i: Get's
//!   reference answers len(Mk(i)) = 41 + d(i) (41 is the length of the fixed prefix, d the digit count);
//!   Pass's answers len(Mk(i + 7)) = 41 + d(i + 7) (the reassignment to Circle(2) changes nothing). Summed
//!   over i = 0..199 that is 17394.
module Conf;

public choice Shape Circle(r: int), Named(n: string);
  public method Size(): int => (case this of Named(n) => n.Length, Circle(r) => r);
end Shape;

public class Program
  private static method Mk(i: int): string => "this-is-a-fairly-long-heap-string-number-" + i.ToString();

  private static method Get(i: int): () -> int
    var s := Shape.Named(Mk(i));
    return s.Size;
  end Get;

  private static method Pass(s: Shape): () -> int
    return s.Size;
  end Pass;

  public static method Main()
    var total := 0;
    var i := 0;
    while i < 200 do
      var f := Get(i);
      total := total + f();
      var s := Shape.Named(Mk(i + 7));
      var g := Pass(s);
      s := Shape.Circle(2);
      total := total + g();
      i := i + 1;
    end;
    Console.WriteLine(total);
  end Main;
end Program;
