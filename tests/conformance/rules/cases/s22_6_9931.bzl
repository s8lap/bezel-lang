//! case: s22_6_9931
//! doc: spec
//! section: 22.6
//! title: a user class that lists no interface reaches no IEnumerable<Animal> parameter
//! rule: If no candidate is applicable at all — no candidate is reachable: a conversion §5.1 does not
//!   admit as implicit
//! cites: 22.6, 5.1, 14.2
//! expect: reject
//! diagnostic: no overload of `F` is applicable to these arguments
//! issue: 10798
//! notes: Harvested from rev-m108 (the #10798 review). Deciding sentences: §5.1 reaches an interface
//!   from a class only "by declaration or inheritance" and §14.2 rule 1 decides conformance from the
//!   class's own inheritance clause; Animal lists no interface, so the second argument converts to no
//!   candidate's parameter. Twin: s22_6_9936.
module Conf;

public class Animal
  public Name: string;
  public constructor(n: string) Name := n; end constructor;
end Animal;

// Two overloads: only the generic one can take the first argument, so the second
// argument alone decides whether any candidate applies (§22.6 stage 3).
public static class Q
  public static method F(xs: Array<string>, p: IEnumerable<Animal>): int
    return 1;
  end F;
  public static method F<T>(xs: Array<T>, p: IEnumerable<Animal>): int
    return 2;
  end F;
end Q;

public class Program
  public static method Main()
    var xs: Array<Animal> := [new Animal("a")];
    var v: Animal := new Animal("b");
    Console.WriteLine(Q.F(xs, v));
  end Main;
end Program;
