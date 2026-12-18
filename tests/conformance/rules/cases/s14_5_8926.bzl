//! case: s14_5_8926
//! doc: spec
//! section: 14.5
//! title: the omitted null default of a type-parameter parameter is checked against the substituted
//!   type
//! rule: it is checked at the [§22.6](#sec-overloading) applicability check against the substituted
//!   signature, like any other argument, once the phases above have bound the type parameters its
//!   position names
//! cites: 14.5, 22.6, 7.1, 5.1
//! expect: reject
//! diagnostic: non-nullable
//! notes: Harvested from rev-m62 (#10647): the third kind of argument that bound nothing, the default of
//!   an omitted optional parameter.
module Conf;

public class Animal
  public Name: string;
  public constructor(n: string) Name := n; end constructor;
end Animal;

public static class Q
  public static method F<T>(xs: Array<T>, p: T := null): T return p; end F;
end Q;

public class Program
  public static method Main(): int
    var xs: Array<Animal> := [new Animal("a")];
    var a := Q.F(xs);
    Console.WriteLine(a.Name);
    return 0;
  end Main;
end Program;
