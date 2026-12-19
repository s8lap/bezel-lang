//! case: s22_6_9940
//! doc: spec
//! section: 22.6
//! title: an enum that lists IEnumerable<int> reaches an IEnumerable<int> parameter
//! rule: Applicability over the (substituted) signatures: parameter types under the implicit
//!   conversions (§5.1) and the `ref`/`out` modifiers
//! cites: 22.6, 5.1, 14.2, 10.5
//! expect: run
//! output: 2
//! issue: 10798
//! notes: Harvested from rev-m108. Accepting twin of s22_6_9935: enum E lists IEnumerable<int> and
//!   declares GetEnumerator (§14.2 rule 4); the enum is boxed at the call (§5.1).
module Conf;

public class Animal
  public Name: string;
  public constructor(n: string) Name := n; end constructor;
end Animal;

public enum E: IEnumerable<int>
  A, B;
  public method GetEnumerator(): owned IEnumerator<int>
    return new Array<int>(0).GetEnumerator();
  end GetEnumerator;
end E;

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
    var v: E := E.A;
    Console.WriteLine(Q.F(xs, v));
  end Main;
end Program;
