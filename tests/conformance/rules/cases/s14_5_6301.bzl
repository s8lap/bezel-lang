//! case: s14_5_6301
//! doc: spec
//! section: 14.5
//! title: an explicit type-argument list fixes the operand type and runs no inference
//! rule: When a full explicit list is supplied, no inference runs.
//! cites: 14.5, 14.1
//! expect: run
//! stdout: s1s3 s1
//! notes: r49-10019-rebase corpus-candidates/c06_bound_generic_own.bzl.
//!   `Math.Min<Bs<string>>(a, b)` names its type argument, so no inference
//!   runs and the operand is read at `Bs<string>`; the first line is
//!   "s1s3 s1".

module P;
public class Bs<U>: IComparable<Bs<U>>
  public Pad: U; public A: int;
  public constructor(p: U, a: int) this.Pad := p; this.A := a; end constructor;
  public method CompareTo(other: Bs<U>): int => this.A - other.A;
end Bs;
public class Dv: Bs<string>
  public constructor(a: int) base("s" + a.ToString(), a); end constructor;
end Dv;
public class H
  public static method Lo<Q>(a: Q, b: Q): string where Q: Bs<string>
    return Math.Min<Bs<string>>(a, b).Pad + Math.Max<Bs<string>>(a, b).Pad;
  end Lo;
end H;
public class Program
  public static method Main(): int
    using var x := new Dv(3); using var y := new Dv(1);
    Console.WriteLine(H.Lo(x, y) + " " + Math.Min<Bs<string>>(x, y).Pad);
    return 0;
  end Main;
end Program;
