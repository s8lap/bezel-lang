//! case: s36_6_6401
//! doc: spec
//! section: 36.6
//! title: a reassigned parameter lends the argument that it was reassigned to
//! rule: a borrow whose source is a plain parameter that can contribute, or is reached through one
//! cites: 36.6, 9.7
//! expect: run
//! output: 2
//!   2
module Conf;

public class C
  public N: int;
  public constructor(n: int) N := n; end constructor;
end C;

public record R(V: C?);

public class Program
  static method Second(a: C, b: C): R
    a := b;
    return new R(a);
  end Second;

  static method Back(a: C, b: C): R
    var own := new C(9);
    a := own;
    a := b;
    return new R(a);
  end Back;

  public static method Main()
    using var x := new C(1);
    using var y := new C(2);
    Console.WriteLine(Second(x, y).V!.N);
    Console.WriteLine(Back(x, y).V!.N);
  end Main;
end Program;
