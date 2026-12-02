//! case: s14_2_8121
//! doc: spec
//! section: 14.2
//! title: Math.Min<Dog> is refused when only the base class Animal lists IComparable<Animal>
//! rule: **T is a class** that lists I (or any interface extending I) in its inheritance clause, that inherits from a class which conforms to I
//! cites: 14.2, 14.5
//! expect: reject
//! diagnostic: constraint
//! issue: 10171
module Conf;

public class Animal: IComparable<Animal>
  public K: int;
  public constructor(k: int) this.K := k; end constructor;
  public method CompareTo(other: Animal): int => this.K - other.K;
end Animal;

public class Dog: Animal
  public constructor(k: int) base(k); end constructor;
end Dog;

public class Program
  public static method Main(): int
    using var d := new Dog(3);
    using var e := new Dog(1);
    Console.WriteLine(Math.Min<Dog>(d, e).K.ToString());
    return 0;
  end Main;
end Program;
