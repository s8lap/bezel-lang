//! case: l2_2_8806
//! doc: stdlib
//! section: 2.2
//! title: a local bound from Math.Min inside a generic body is typed T, so
//!   its members are callable
//! rule: `Min(a, b)` returns `a` when `a.CompareTo(b) <= 0` and `b` otherwise
//! cites: 2.2, 14.2
//! expect: run
//! stdout: -2
//! issue: 10448
//! notes: Harvested from the rev-10448 review (corpus-candidates,
//!   p01_var_local).
module Conf;
// trace: d.K = 3, e.K = 1. Min(d, e): d.CompareTo(e) = 3 - 1 = 2 > 0, so the result is b = e. m = e and m.CompareTo(d) = 1 - 3 = -2.

public class Animal: IComparable<Animal>
  public K: int;
  public constructor(k: int)
    this.K := k;
  end constructor;
  public method CompareTo(other: Animal): int => this.K - other.K;
end Animal;
public class Program
  public static method Gen<T>(a: T, b: T): int where T: IComparable<T>
    var m := Math.Min(a, b);
    return m.CompareTo(a);
  end Gen;
  public static method Main()
    using var d := new Animal(3);
    using var e := new Animal(1);
    Console.WriteLine(Gen<Animal>(d, e).ToString());
  end Main;
end Program;
