//! case: s15_4_7806
//! doc: spec
//! section: 15.4
//! title: an empty collection literal at a type-parameter position bound to a non-collection class is
//!   rejected
//! rule: and is rejected when no target type is determinable
//! cites: 15.4, 14.5
//! expect: reject
//! diagnostic: cannot target
//! notes: Harvested from rev-m62 (#10647): the substituted type Animal is no collection target.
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
    var xs: Array<Animal> := [new Animal("a")];
    var a := Q.F(xs, []);
    Console.WriteLine(a.Name);
    return 0;
  end Main;
end Program;
