//! case: s14_5_8925
//! doc: spec
//! section: 14.5
//! title: a bare null placed before the argument that binds its type parameter is still checked once bound
//! rule: it is checked at the [§22.6](#sec-overloading) applicability check against the substituted
//!   signature, like any other argument, once the phases above have bound the type parameters its
//!   position names
//! cites: 14.5, 22.6, 7.1, 5.1
//! expect: reject
//! diagnostic: non-nullable
//! notes: Harvested from rev-m62 (#10647): the binding does not depend on argument order.
module Conf;

public class Animal
  public Name: string;
  public constructor(n: string) Name := n; end constructor;
end Animal;

public static class Q
  public static method F<T>(p: T, xs: Array<T>): T return p; end F;
end Q;

public class Program
  public static method Main(): int
    var xs: Array<Animal> := [new Animal("a")];
    var a := Q.F(null, xs);
    Console.WriteLine(a.Name);
    return 0;
  end Main;
end Program;
