//! case: l5_9988
//! doc: stdlib
//! section: 5
//! title: OrderBy refuses a generic key class whose virtual CompareTo takes int
//! rule: public method OrderBy<TKey>(key: (T) -> TKey): IOrderedEnumerable<T> where
//!   TKey: IComparable<TKey>;
//! cites: 5, 2.8, 14.2
//! expect: reject
//! diagnostic: IComparable<
//! issue: 10936
//! notes: Trace: K<string> conforms to IComparable<int> only; a virtual member does not change the conformance.
module Conf;
import System;
import System.Collections.Generic;

public class K<T>: IComparable<int>
  public X: T; public V: int;
  public constructor(x: T, v: int) this.X := x; this.V := v; end constructor;
  public virtual method CompareTo(other: int): int => this.V - other;
end K;
public class Program
  public static method Main(): int
    using var a := new K<string>("a", 3); using var b := new K<string>("b", 1);
    var arr := new Array<K<string>>(); arr.Add(a); arr.Add(b);
    for var e in arr.OrderBy(lambda(q) => q) do Console.WriteLine(e.X); end for;
    return 0;
  end Main;
end Program;
