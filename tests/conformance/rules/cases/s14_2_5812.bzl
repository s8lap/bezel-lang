//! case: s14_2_5812
//! doc: spec
//! section: 14.2
//! title: Math.Max at an explicit nullable class type argument is rejected
//! rule: so a class or interface bound admits only non-nullable substitutions, as
//!   `where T: class` does
//! cites: 14.2, 7.1, 2.2
//! expect: reject
//! diagnostic: constraint
//! notes: `Animal?` is a distinct type from `Animal` (7.1) and `IComparable<T>` is an
//!   interface bound, so the written <Animal?> does not satisfy it. The
//!   result is bound to a local with no member access on the nullable, so
//!   the bound is the one ground; <Animal> in its place compiles
//!   (l2_2_5806).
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
    var r := Math.Max<Animal?>(d, e);
    return 0;
  end Main;
end Program;
