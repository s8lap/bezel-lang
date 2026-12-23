//! case: l5_9987
//! doc: stdlib
//! section: 5
//! title: OrderBy refuses a key class that inherits IComparable<long> from its generic base
//! rule: public method OrderBy<TKey>(key: (T) -> TKey): IOrderedEnumerable<T> where
//!   TKey: IComparable<TKey>;
//! cites: 5, 2.8, 14.2
//! expect: reject
//! diagnostic: IComparable<
//! issue: 10936
//! notes: Trace: K: Bs<long> reaches IComparable<long> only, so IComparable<K> fails.
module Conf;
import System;
import System.Collections.Generic;

public class Bs<T>: IComparable<T>
  public X: T; public V: int;
  public constructor(x: T, v: int) this.X := x; this.V := v; end constructor;
  public method CompareTo(other: T): int => this.V;
end Bs;
public class K: Bs<long>
  public constructor(v: int) base(1L, v); end constructor;
end K;
public class Program
  public static method Main(): int
    using var a := new K(3); using var b := new K(1);
    var arr := new Array<K>(); arr.Add(a); arr.Add(b);
    for var e in arr.OrderBy(lambda(q) => q) do Console.WriteLine(e.V.ToString()); end for;
    return 0;
  end Main;
end Program;
