//! case: s14_5_8928
//! doc: spec
//! section: 14.5
//! title: an empty collection literal at a bare type-parameter position bound to a collection type is
//!   admitted
//! rule: it is checked at the [§22.6](#sec-overloading) applicability check against the substituted
//!   signature, like any other argument, once the phases above have bound the type parameters its
//!   position names
//! cites: 14.5, 15.4, 22.6
//! expect: run
//! stdout: 0
//! notes: Harvested from rev-m62 (#10647): the literal contributes no binding and is checked against the
//!   substituted Array<int>.
module Conf;

public static class Q
  public static method F<T>(xs: Array<T>, p: T): T return p; end F;
end Q;

public class Program
  public static method Main(): int
    var xs: Array<Array<int>> := [[1, 2]];
    var a := Q.F(xs, []);
    Console.WriteLine(a.Count);
    return 0;
  end Main;
end Program;
