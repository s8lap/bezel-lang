//! case: s27_6_9944
//! doc: spec
//! section: 27.6
//! title: a bound method reference over this inside a choice method copies the choice
//! rule: the instance is captured at formation — by reference for class- or interface-typed receivers, by copy for value-shaped receivers — a record, an enum, a copyable choice,
//! cites: 27.6, 35.2
//! expect: run
//! output: 2090
//! notes: Harvested from the #9363 review (r43-rev-m168-9363, p07_self_method). Ref forms `this.Size` inside the
//!   choice's own method and returns it, so the reference outlives the receiver temporary. Trace per
//!   iteration i: Named("abc" + i) answers 3 + d (d the digit count of i), Circle(4) answers 4, Named("q")
//!   answers 1: 8 + d; the digit counts over 0..199 sum to 490, so 200 * 8 + 490 = 2090.
module Conf;

public choice Shape Circle(r: int), Named(n: string);
  public method Size(): int => (case this of Named(n) => n.Length, Circle(r) => r);
  public method Ref(): () -> int
    var f: () -> int := this.Size;
    return f;
  end Ref;
end Shape;

public class Program
  public static method Main()
    var i := 0;
    var t := 0;
    while i < 200 do
      var a := Shape.Named("abc" + i.ToString()).Ref();
      var b := Shape.Circle(4).Ref();
      var c := Shape.Named("q").Ref();
      t := t + a() + b() + c();
      i := i + 1;
    end;
    Console.WriteLine(t);
  end Main;
end Program;
