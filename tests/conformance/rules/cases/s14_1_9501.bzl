//! case: s14_1_9501
//! doc: spec
//! section: 14.1
//! title: simultaneous substitution into a generic record's components
//!   constructs at swapped parameter names
//! rule: An **instantiation** of a generic declaration is the constructed
//!   type or constructed member obtained by substituting type arguments for
//!   its type parameters
//! cites: 14.1, 5.1, 9.1
//! expect: run
//! stdout: 1400
//! issue: 10489
//! notes: Harvested from the rev-m64 (s14_1_9101) review (corpus-candidates).
module Conf;
// trace: Rp<B, A> instantiated inside Sw<B, A> substitutes the record's A := B and B := A, so its components
//   are Bx<B> and Bx<A>, exactly the types of x and y. Per iteration: p.x.v = 2, p.y.v.Length = 2 ("ab"),
//   w.b.v.Length = 3 ("xyz"): 7; 200 iterations = 1400.

public record Bx<T>(v: T);
public record Rp<A, B>(x: Bx<A>, y: Bx<B>);
public record Rw<T>(b: Bx<T>);

public class Program
  public static method Sw<B, A>(x: Bx<B>, y: Bx<A>): Rp<B, A>
    return new Rp<B, A>(x, y);
  end Sw;
  public static method Wr<T>(b: Bx<T>): Rw<T>
    return new Rw<T>(b);
  end Wr;
  public static method Main(): int
    var t := 0;
    for var i in 0..<200 do
      var p := Sw<int, string>(new Bx<int>(2), new Bx<string>("ab"));
      t := t + p.x.v + p.y.v.Length;
      var w := Wr<string>(new Bx<string>("xyz"));
      t := t + w.b.v.Length;
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
