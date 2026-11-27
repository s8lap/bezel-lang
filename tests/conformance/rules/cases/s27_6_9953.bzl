//! case: s27_6_9953
//! doc: spec
//! section: 27.6
//! title: a bound method reference over a generic class receiver captures the object and may be returned
//! rule: the instance is captured at formation — by reference for class- or interface-typed receivers
//! cites: 27.6, 14.1, 28.9
//! expect: run
//! stdout: 20590
//! notes: Harvested from the #9505 review (r43-rev-m243-9505, p5_class). The receiver is a generic class
//!   instance, captured by reference. `Mk(b)` returns a reference to its parameter's `Key`; `b` is still
//!   live in `Main` when it is called. Trace per iteration i: f() = i; n() is "n" plus the digits of i, so
//!   its length is 1 + digits(i). Sum of i over 0..199 = 19900; sum of (1 + digits) = 200 + (10 + 180 +
//!   300) = 690. Total 20590.
module Conf;

public class Box<T>(V: T, K: int)
  public method Key(): int => K;
  public method Name(): string => "n" + K.ToString();
end Box;

public class Program
  private static method Mk(o: Box<string>): () -> int
    var f: () -> int := o.Key;
    return f;
  end Mk;

  public static method Main()
    var total := 0;
    var i := 0;
    while i < 200 do
      var b := new Box<string>("v" + i.ToString(), i);
      var f := Program.Mk(b);
      var n: () -> string := b.Name;
      total := total + f() + n().Length;
      i := i + 1;
    end;
    Console.WriteLine(total);
  end Main;
end Program;
