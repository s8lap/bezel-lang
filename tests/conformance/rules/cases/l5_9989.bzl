//! case: l5_9989
//! doc: stdlib
//! section: 5
//! title: OrderBy refuses a class key that implements only IComparable<int>
//! rule: public method OrderBy<TKey>(key: (T) -> TKey): IOrderedEnumerable<T> where
//!   TKey: IComparable<TKey>;
//! cites: 5, 2.8, 14.2
//! expect: reject
//! diagnostic: IComparable<
//! issue: 10936
//! notes: Trace: TKey = K conforms to IComparable<int> only; the interface is invariant, so the bound IComparable<K> fails.
module Conf;
import System;
import System.Collections.Generic;

public class K: IComparable<int>
  public V: int;
  public constructor(v: int) this.V := v; end constructor;
  public method CompareTo(other: int): int => this.V - other;
end K;
public class Program
  public static method Main(): int
    using var a := new K(3); using var b := new K(1);
    var arr := new Array<K>(); arr.Add(a); arr.Add(b);
    for var e in arr.OrderBy(lambda(q) => q) do Console.WriteLine(e.V.ToString()); end for;
    return 0;
  end Main;
end Program;
