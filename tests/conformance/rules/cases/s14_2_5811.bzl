//! case: s14_2_5811
//! doc: spec
//! section: 14.2
//! title: Math.Min at an explicit Object type argument is rejected, Object conforms to no IComparable
//! rule: `where T: IFoo` admits exactly the substitutions for which T conforms to
//!   `IFoo` per the rule above.
//! cites: 14.2, 8.1, 14.5, 2.2
//! expect: reject
//! diagnostic: constraint
//! notes: Math.Min's bound is `where T: IComparable<T>` (stdlib 2.2); Object (8.1)
//!   lists no interface, so no conformance rule of 14.2 admits it, and the
//!   written list <Object> binds T (14.5) with no inference. Animal
//!   operands convert to Object, so the bound is the one ground; <Animal>
//!   in place of <Object> compiles (l2_2_5806).
module Conf;
public class Animal: IComparable<Animal>
  public K: int;
  public constructor(k: int) this.K := k; end constructor;
  public method CompareTo(other: Animal): int => this.K - other.K;
end Animal;
public class Program
  public static method Main(): int
    using var d := new Animal(3);
    using var e := new Animal(1);
    Console.WriteLine(Math.Min<Object>(d, e).ToString());
    return 0;
  end Main;
end Program;
