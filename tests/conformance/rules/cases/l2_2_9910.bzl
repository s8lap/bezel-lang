//! case: l2_2_9910
//! doc: stdlib
//! section: 2.2
//! title: Math.Max and Math.Min over a class use the CompareTo taking the class, Object overload first
//! rule: `Min(a, b)` returns `a` when `a.CompareTo(b) <= 0` and `b` otherwise; `Max(a, b)` returns `a`
//!   when `a.CompareTo(b) >= 0` and `b` otherwise
//! cites: 2.2, 2.8, 11.2, 14.2
//! expect: run
//! stdout: 0 2
//! issue: 9974
//! notes: Harvested from the #9974 review (rev-m20m26m28, probe admit_class_object_overload_first_sorted,
//!   its Math line). The Object overload is declared first and returns 0; the comparison the rule names
//!   is the CompareTo that IComparable<C> requires, `CompareTo(other: C)`.
module Conf;
// trace: c0.V = 0 and c1.V = 2, so c0.CompareTo(c1) = 2 - 0 = 2. Max: 2 >= 0 so it returns a = c0,
// trace: V 0. Min: 2 <= 0 is false so it returns b = c1, V 2. The line is "0 2"

public class C: IComparable<C>
  public V: int;
  public constructor(v: int)
    this.V := v;
  end constructor;
  public method CompareTo(other: Object): int => 0;
  public method CompareTo(other: C): int => other.V - this.V;
end C;

public class Program
  public static method Main()
    using var c0 := new C(0);
    using var c1 := new C(2);
    var hi := Math.Max(c0, c1).V;
    var lo := Math.Min(c0, c1).V;
    Console.WriteLine(hi.ToString() + " " + lo.ToString());
  end Main;
end Program;
