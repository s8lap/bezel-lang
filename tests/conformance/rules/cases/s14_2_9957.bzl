//! case: s14_2_9957
//! doc: spec
//! section: 14.2
//! title: a class whose generic base binds another instantiation of itself fails IComparable of its own type
//! rule: `where T: IFoo` admits exactly the substitutions for which T conforms to `IFoo` per the rule above
//! cites: 14.2, 5.1
//! expect: reject
//! diagnostic: requires `where T: IComparable<T>`
//! issue: 10008
//! notes: Harvested by R44 h09 from the m32a review probe; verdict traced from the cited sentence.
module Conf;
// trace: B<T>: IComparable<T>; C<U>: B<C<string>> makes C<int> conform (rule 1, inherited) to IComparable<C<string>> only. Math.Min<T>(a: T, b: T): T where T: IComparable<T> (stdlib 2.2) at T = C<int> needs IComparable<C<int>>, which C<int> does not list or inherit; IComparable is distinct per type argument. The constraint is unsatisfied.

public class B<T>: IComparable<T>
  public K: int;
  public method CompareTo(other: T): int => this.K;
end B;
public class C<U>: B<C<string>>
  public V: U;
  public constructor(k: int, v: U) this.K := k; this.V := v; end constructor;
end C;
public class Program
  public static method Main(): int
    using var x := new C<int>(3, 5);
    using var y := new C<int>(1, 6);
    Console.WriteLine(Math.Min(x, y).K.ToString());
    return 0;
  end Main;
end Program;
