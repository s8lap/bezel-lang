//! case: s14_5_8924
//! doc: spec
//! section: 14.5
//! title: a bare null at a type-parameter position bound to a nullable class is admitted
//! rule: it is checked at the [§22.6](#sec-overloading) applicability check against the substituted
//!   signature, like any other argument, once the phases above have bound the type parameters its
//!   position names
//! cites: 14.5, 22.6, 7.1, 5.1
//! expect: run
//! stdout: True
//! notes: Harvested from rev-m62 (#10647): the admitting twin of the non-nullable rejection; T := Animal?
//!   so the null converts.
module Conf;

public class Animal
  public Name: string;
  public constructor(n: string) Name := n; end constructor;
end Animal;

public static class Q
  public static method F<T>(xs: Array<T>, p: T): T return p; end F;
end Q;

public class Program
  public static method Main(): int
    var xs: Array<Animal?> := [new Animal("a")];
    var a := Q.F(xs, null);
    Console.WriteLine(a is null);
    return 0;
  end Main;
end Program;
