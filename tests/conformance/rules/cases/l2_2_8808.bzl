//! case: l2_2_8808
//! doc: stdlib
//! section: 2.2
//! title: the result of Math.Max and Math.Min in a generic body infers T at a
//!   generic call
//! rule: `Min(a, b)` returns `a` when `a.CompareTo(b) <= 0` and `b` otherwise
//! cites: 2.2, 14.2
//! expect: run
//! stdout: -2
//! issue: 10448
//! notes: Harvested from the rev-10448 review (corpus-candidates,
//!   p30_generic_fn_ret_infer).
module Conf;
// trace: K values 3, 1 for d, e. Max(d, e) = d (3 - 1 >= 0); Min(d, e) = e (3 - 1 > 0). Pick(d, e) = Min(d, e) = e. e.CompareTo(d) = 1 - 3 = -2.

public class Animal: IComparable<Animal>
  public K: int;
  public constructor(k: int)
    this.K := k;
  end constructor;
  public method CompareTo(other: Animal): int => this.K - other.K;
end Animal;
public class Program
  public static method Pick<T>(a: T, b: T): T where T: IComparable<T>
    return Math.Min(a, b);
  end Pick;
  public static method Gen<T>(a: T, b: T): int where T: IComparable<T>
    return Pick(Math.Max(a, b), Math.Min(a, b)).CompareTo(a);
  end Gen;
  public static method Main()
    using var d := new Animal(3);
    using var e := new Animal(1);
    Console.WriteLine(Gen<Animal>(d, e).ToString());
  end Main;
end Program;
