//! case: s22_6_9936
//! doc: spec
//! section: 22.6
//! title: a class that lists IEnumerable<Animal> reaches an IEnumerable<Animal> parameter
//! rule: Applicability over the (substituted) signatures: parameter types under the implicit
//!   conversions (§5.1) and the `ref`/`out` modifiers
//! cites: 22.6, 5.1, 14.2
//! expect: run
//! output: 2
//! issue: 10798
//! notes: Harvested from rev-m108. Accepting twin of s22_6_9931: Box lists IEnumerable<Animal> (§14.2
//!   rule 1), so §5.1 admits the conversion, only F<T> accepts the first argument, and the call prints
//!   2.
module Conf;

public class Animal
  public Name: string;
  public constructor(n: string) Name := n; end constructor;
end Animal;

public class Box: IEnumerable<Animal>
  public constructor() end constructor;
  public method GetEnumerator(): owned IEnumerator<Animal>
    return new Array<Animal>(0).GetEnumerator();
  end GetEnumerator;
end Box;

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
    var v: Box := new Box();
    Console.WriteLine(Q.F(xs, v));
  end Main;
end Program;
