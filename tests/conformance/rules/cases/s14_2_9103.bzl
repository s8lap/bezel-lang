//! case: s14_2_9103
//! doc: spec
//! section: 14.2
//! title: a class whose generic base lists I<S> at the class itself satisfies the bound
//! rule: 1. T is a class that lists I (or any interface extending I) in its inheritance clause,
//!   that inherits from a class which conforms to I, or that conforms implicitly
//! cites: 14.2
//! expect: run
//! output: first=1 last=3 count=3 pay=20
//! notes: r49-10914 candidate inherited_at_own_type.
module Conf;
import System;
import System.Collections;
interface IKeyed
  method KeyOf(): int;
end IKeyed;
class GBase<T, S>: IComparable<S>, IKeyed where S: IKeyed
  public Payload: T;
  public Key: int := 0;
  public constructor(p: T, k: int) Payload := p; Key := k; end constructor;
  public method KeyOf(): int => Key;
  public method CompareTo(other: S): int
    return Key - other.KeyOf();
  end CompareTo;
end GBase;
class Derived<U>: GBase<U, Derived<U>>
  public constructor(p: U, k: int) base(p, k); end constructor;
end Derived;
class Program
  public static method Main(): int
    using var a := new Derived<long>(10L, 3);
    using var b := new Derived<long>(20L, 1);
    using var c := new Derived<long>(30L, 2);
    var d := new SortedDictionary<Derived<long>, int>();
    d.Add(a, 30); d.Add(b, 10); d.Add(c, 20);
    Console.WriteLine($"first={d.FirstKey.Key} last={d.LastKey.Key} count={d.Count} pay={d.FirstKey.Payload}");
    return 0;
  end Main;
end Program;
