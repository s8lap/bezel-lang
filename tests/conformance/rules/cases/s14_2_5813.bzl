//! case: s14_2_5813
//! doc: spec
//! section: 14.2
//! title: Math.Clamp at an explicit Object type argument is rejected, Object conforms to no IComparable
//! rule: `where T: IFoo` admits exactly the substitutions for which T conforms to
//!   `IFoo` per the rule above.
//! cites: 14.2, 8.1, 2.2
//! expect: reject
//! diagnostic: constraint
//! notes: Clamp shares Min's bound `where T: IComparable<T>` (stdlib 2.2) and Object
//!   lists no interface (8.1), so <Object> fails 14.2. <Animal> in place of
//!   <Object> compiles (l2_2_5806 shows Clamp<Animal>).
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
    Console.WriteLine(Math.Clamp<Object>(d, e, d).ToString());
    return 0;
  end Main;
end Program;
