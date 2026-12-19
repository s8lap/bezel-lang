//! case: s22_6_9941
//! doc: spec
//! section: 22.6
//! title: an Array<Animal> reaches an IEnumerable<Animal> parameter
//! rule: Applicability over the (substituted) signatures: parameter types under the implicit
//!   conversions (§5.1) and the `ref`/`out` modifiers
//! cites: 22.6, 5.1, 14.2, 4.4
//! expect: run
//! output: 2
//! issue: 10798
//! notes: Harvested from rev-m108. Array<T> is a class listing IList<T>, which extends IEnumerable<T>
//!   (stdlib §4.1, §4.4), so §14.2 rule 1 and §5.1 admit the conversion; the twin of the user-class
//!   cases.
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
    var v: Array<Animal> := [new Animal("c")];
    Console.WriteLine(Q.F(xs, v));
  end Main;
end Program;
