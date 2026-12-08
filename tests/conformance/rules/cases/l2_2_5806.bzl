//! case: l2_2_5806
//! doc: stdlib
//! section: 2.2
//! title: Math.Min, Max and Clamp at an explicit class type argument accept a derived operand
//! rule: `Clamp(value, low, high)` returns `low` when `value` compares less than
//!   `low`, `high` when it compares greater than `high`, and `value`
//!   otherwise.
//! cites: 2.2, 14.2, 14.5
//! expect: run
//! output: 1
//!   5
//!   3
//!   1
//! notes: Animal lists IComparable<Animal> (14.2 rule 1); a Dog inherits the
//!   conformance, and a Dog operand converts to the written Animal
//!   parameter. K: d = 3, e = 1, dg = 5. Min<Animal>(d, e): 3 <= 1 fails,
//!   e, K = 1. Max<Animal>(d, dg): 3 - 5 >= 0 fails, dg, K = 5.
//!   Clamp<Animal>(dg, e, d): low e (1) does not compare greater than high
//!   d (3); dg (5) compares greater than high, so d, K = 3. Min(d, e) with
//!   T inferred as Animal: K = 1.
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
    using var d := new Animal(3);
    using var e := new Animal(1);
    using var dg := new Dog(5);
    Console.WriteLine(Math.Min<Animal>(d, e).K.ToString());
    Console.WriteLine(Math.Max<Animal>(d, dg).K.ToString());
    Console.WriteLine(Math.Clamp<Animal>(dg, e, d).K.ToString());
    Console.WriteLine(Math.Min(d, e).K.ToString());
    return 0;
  end Main;
end Program;
