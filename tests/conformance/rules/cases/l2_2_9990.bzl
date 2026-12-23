//! case: l2_2_9990
//! doc: stdlib
//! section: 2.2
//! title: an abstract CompareTo is the ordering of Math.Min<A0>
//! rule: public static method Min<T>(a: T, b: T): T where T: IComparable<T>;
//! cites: 2.2, 12.1
//! expect: run
//! output: 1\n3
//! notes: Trace: A0.CompareTo is abstract, so the override of the runtime class D runs: 3-1>0 makes y the minimum (1) and x the maximum (3).
module Conf;
import System;
import System.Collections.Generic;

public abstract class A0: IComparable<A0>
  public V: int;
  public abstract method CompareTo(other: A0): int;
end A0;
public class D: A0
  public constructor(a: int) this.V := a; end constructor;
  public override method CompareTo(other: A0): int => this.V - other.V;
end D;
public class Program
  public static method Main(): int
    using var x := new D(3);
    using var y := new D(1);
    Console.WriteLine(Math.Min<A0>(x, y).V.ToString());
    Console.WriteLine(Math.Max<A0>(x, y).V.ToString());
    return 0;
  end Main;
end Program;
