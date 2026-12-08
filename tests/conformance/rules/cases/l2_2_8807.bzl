//! case: l2_2_8807
//! doc: stdlib
//! section: 2.2
//! title: Math.Min over Math.Max inside a generic body is typed T at each
//!   level
//! rule: `Min(a, b)` returns `a` when `a.CompareTo(b) <= 0` and `b` otherwise
//! cites: 2.2, 14.2
//! expect: run
//! stdout: -1
//! issue: 10448
//! notes: Harvested from the rev-10448 review (corpus-candidates,
//!   p19_nested_minmax).
module Conf;
// trace: K values 3, 1, 2 for d, e, f. Max(d, e): d.CompareTo(e) = 2 >= 0, so d. Min(d, f): d.CompareTo(f) = 1 > 0, so f. f.CompareTo(d) = 2 - 3 = -1.

public class Animal: IComparable<Animal>
  public K: int;
  public constructor(k: int)
    this.K := k;
  end constructor;
  public method CompareTo(other: Animal): int => this.K - other.K;
end Animal;
public class Program
  public static method Gen<T>(a: T, b: T, c: T): int where T: IComparable<T>
    return Math.Min(Math.Max(a, b), c).CompareTo(a);
  end Gen;
  public static method Main()
    using var d := new Animal(3);
    using var e := new Animal(1);
    using var f := new Animal(2);
    Console.WriteLine(Gen<Animal>(d, e, f).ToString());
  end Main;
end Program;
