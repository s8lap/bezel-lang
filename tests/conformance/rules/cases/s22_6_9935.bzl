//! case: s22_6_9935
//! doc: spec
//! section: 22.6
//! title: an enum that lists no interface reaches no IEnumerable<int> parameter
//! rule: If no candidate is applicable at all — no candidate is reachable: a conversion §5.1 does not
//!   admit as implicit
//! cites: 22.6, 5.1, 14.2, 10.5
//! expect: reject
//! diagnostic: no overload of `F` is applicable to these arguments
//! issue: 10798
//! notes: Harvested from rev-m108. §14.2 rule 4: an enum conforms to an interface only by listing it;
//!   Color lists none. Twin: s22_6_9940.
module Conf;

public class Animal
  public Name: string;
  public constructor(n: string) Name := n; end constructor;
end Animal;

public enum Color
  Red, Green;
end Color;

// Two overloads: only the generic one can take the first argument, so the second
// argument alone decides whether any candidate applies (§22.6 stage 3).
public static class Q
  public static method F(xs: Array<string>, p: IEnumerable<int>): int
    return 1;
  end F;
  public static method F<T>(xs: Array<T>, p: IEnumerable<int>): int
    return 2;
  end F;
end Q;

public class Program
  public static method Main()
    var xs: Array<Animal> := [new Animal("a")];
    var v: Color := Color.Red;
    Console.WriteLine(Q.F(xs, v));
  end Main;
end Program;
