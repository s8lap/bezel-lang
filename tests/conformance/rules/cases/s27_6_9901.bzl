//! case: s27_6_9901
//! doc: spec
//! section: 27.6
//! title: a bound method reference over a choice passed through two by-value callees outlives the choice local
//! rule: the instance is captured at formation — by reference for class- or interface-typed receivers, by copy
//!   for value-shaped receivers — a record, an enum, a copyable choice,
//! cites: 27.6, 35.2
//! expect: run
//! stdout: 8690
//! notes: Harvested from the #9442 review (r43-rev-m177-9442, b06_param_pass_twice). Outer passes its by-value
//!   parameter to Inner, which returns v.Size; the reference is called after the do-block ended the local's
//!   scope. The reference holds a copy of the choice. Trace: each iteration adds len(Mk(i)) = 41 + d(i); over
//!   i = 0..199 that is 8690.
module Conf;

public choice Shape Circle(r: int), Named(n: string);
  public method Size(): int => (case this of Named(n) => n.Length, Circle(r) => r);
end Shape;

public class Program
  private static method Mk(i: int): string => "this-is-a-fairly-long-heap-string-number-" + i.ToString();

  private static method Inner(v: Shape): () -> int => v.Size;
  private static method Outer(v: Shape): () -> int => Inner(v);

  public static method Main()
    var total := 0;
    var i := 0;
    while i < 200 do
      var f: () -> int := lambda() => 0;
      do
        var s := Shape.Named(Mk(i));
        f := Outer(s);
      end;
      total := total + f();
      i := i + 1;
    end;
    Console.WriteLine(total);
  end Main;
end Program;
