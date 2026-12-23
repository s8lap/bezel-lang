//! case: l2_2_9989
//! doc: stdlib
//! section: 2.2
//! title: Math.Min over a generic class outside any generic body orders by its own CompareTo
//! rule: public static method Min<T>(a: T, b: T): T where T: IComparable<T>;
//! cites: 2.2, 14.2
//! expect: run
//! output: 1\n1
//! notes: Trace: C<long>.CompareTo compares A; the lower is 1 in both operand orders. Control beside #10905, which is the same call inside a generic body.
module Conf;
import System;
import System.Collections.Generic;

public class C<U>: IComparable<C<U>>
  public T0: U;
  public A: int;
  public constructor(t: U, a: int) this.T0 := t; this.A := a; end constructor;
  public method CompareTo(other: C<U>): int => this.A - other.A;
end C;
public class Program
  public static method Main(): int
    using var x := new C<long>(7L, 3);
    using var y := new C<long>(8L, 1);
    Console.WriteLine(Math.Min(x, y).A.ToString());
    Console.WriteLine(Math.Min(y, x).A.ToString());
    return 0;
  end Main;
end Program;
