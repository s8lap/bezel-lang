//! case: s14_5_6411
//! doc: spec
//! section: 14.5
//! title: Math.Min and Max with the explicit list Animal admit Dog operands beside an Animal
//! rule: With an explicit list — `Pick<byte>(b, 250)` — the parameter type is `byte` and the literal constant-narrows at the argument conversion site as usual.
//! cites: 14.5, 14.2, 5.1
//! expect: run
//! stdout: 1 3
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
    using var a := new Animal(2);
    Console.WriteLine(Math.Min<Animal>(d, e).K.ToString() + " " + Math.Max<Animal>(d, a).K.ToString());
    return 0;
  end Main;
end Program;
