//! case: s14_5_6409
//! doc: spec
//! section: 14.5
//! title: Math.Min<Animal> over an Animal and a type parameter constrained to Animal compiles and runs
//! rule: With an explicit list — `Pick<byte>(b, 250)` — the parameter type is `byte` and the literal constant-narrows at the argument conversion site as usual.
//! cites: 14.5, 5.1, 14.2
//! expect: run
//! stdout: 3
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
  public static method Lo<U>(a: Animal, u: U): int where U: Animal => Math.Min<Animal>(a, u).K;

  public static method Main(): int
    using var d := new Dog(3);
    using var a := new Animal(5);
    Console.WriteLine(Lo<Dog>(a, d).ToString());
    return 0;
  end Main;
end Program;
