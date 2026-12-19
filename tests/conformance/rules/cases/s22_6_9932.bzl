//! case: s22_6_9932
//! doc: spec
//! section: 22.6
//! title: an Object-typed argument reaches no IEnumerable<int> parameter
//! rule: If no candidate is applicable at all — no candidate is reachable: a conversion §5.1 does not
//!   admit as implicit
//! cites: 22.6, 5.1, 8.1
//! expect: reject
//! diagnostic: no overload of `F` is applicable to these arguments
//! issue: 10798
//! notes: Harvested from rev-m108. Object is the root class and lists no interface (§8.1), so by §5.1
//!   (a type reaches an interface it implements or conforms to) an Object-typed value converts to no
//!   IEnumerable<int> parameter.
module Conf;

public class Animal
  public Name: string;
  public constructor(n: string) Name := n; end constructor;
end Animal;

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
    var v: Object := "s";
    Console.WriteLine(Q.F(xs, v));
  end Main;
end Program;
