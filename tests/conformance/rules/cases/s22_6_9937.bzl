//! case: s22_6_9937
//! doc: spec
//! section: 22.6
//! title: a class that inherits IEnumerable<Animal> from a base reaches an IEnumerable<Animal>
//!   parameter
//! rule: Applicability over the (substituted) signatures: parameter types under the implicit
//!   conversions (§5.1) and the `ref`/`out` modifiers
//! cites: 22.6, 5.1, 14.2
//! expect: run
//! output: 2
//! issue: 10798
//! notes: Harvested from rev-m108. §14.2 rule 1: a class that inherits from a class which conforms to I
//!   conforms to I; DerivedBox lists nothing itself, MidBox lists IEnumerable<Animal>.
module Conf;

public class Animal
  public Name: string;
  public constructor(n: string) Name := n; end constructor;
end Animal;

public class MidBox: IEnumerable<Animal>
  public constructor() end constructor;
  public method GetEnumerator(): owned IEnumerator<Animal>
    return new Array<Animal>(0).GetEnumerator();
  end GetEnumerator;
end MidBox;

public class DerivedBox: MidBox
  public constructor() end constructor;
end DerivedBox;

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
    var v: DerivedBox := new DerivedBox();
    Console.WriteLine(Q.F(xs, v));
  end Main;
end Program;
