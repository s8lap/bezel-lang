//! case: s22_6_9942
//! doc: spec
//! section: 22.6
//! title: a class that lists no interface reaches no IEnumerator<Animal> parameter
//! rule: If no candidate is applicable at all — no candidate is reachable: a conversion §5.1 does not
//!   admit as implicit
//! cites: 22.6, 5.1, 14.2
//! expect: reject
//! diagnostic: no overload of `F` is applicable to these arguments
//! issue: 10829
//! notes: Harvested from rev-m108. Same shape as s22_6_9931 at the IEnumerator<Animal> head: Animal
//!   lists no interface, so §5.1 admits no conversion to IEnumerator<Animal>. A known divergence at the
//!   time of harvest: the compiler still accepts this call (#10829).
module Conf;

public class Animal
  public Name: string;
  public constructor(n: string) Name := n; end constructor;
end Animal;

public static class Q
  public static method F(xs: Array<string>, p: IEnumerator<Animal>): int
    return 1;
  end F;
  public static method F<T>(xs: Array<T>, p: IEnumerator<Animal>): int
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
