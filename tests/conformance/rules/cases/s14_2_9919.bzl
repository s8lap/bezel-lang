//! case: s14_2_9919
//! doc: spec
//! section: 14.2
//! title: SortedSet admits a class listing IComparable of itself second and orders by that method
//! rule: T is a class that lists I (or any interface extending I) in its inheritance clause
//! cites: 14.2, 11.1
//! expect: run
//! output: 123
//! issue: 10979
module Conf;

import System;
import System.Collections.Generic;

class X
end X;
class B
  public N: int;
  public constructor(n: int) this.N := n; end constructor;
  public method CompareTo(other: X): int => 100;
  public method CompareTo(other: D): int => N - other.N;
end B;
class D: B, IComparable<X>, IComparable<D>
  public constructor(n: int) base(n); end constructor;
end D;
public class Program
  public static method Main(): int
    using var a := new D(3);
    using var b := new D(1);
    using var c := new D(2);
    var s := new SortedSet<D>();
    s.Add(a); s.Add(b); s.Add(c);
    for var x in s do Console.Write(x.N); end for;
    Console.WriteLine();
    return 0;
  end Main;
end Program;
