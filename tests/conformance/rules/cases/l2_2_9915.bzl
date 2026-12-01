//! case: l2_2_9915
//! doc: stdlib
//! section: 2.2
//! title: Math.Clamp over a class with an int CompareTo declared first orders by the CompareTo of C
//! rule: `Clamp(value, low, high)` returns `low` when `value` compares less than `low`, `high` when it compares greater than `high`, and `value` otherwise.
//! cites: 2.2, 2.8, 14.2
//! expect: run
//! stdout: 3 1 5
//! issue: 9991
//! notes: Harvested from the #9991 review (rev3-c21; Clamp is the third member of the issue's title, here
//!   over a class with the foreign int overload declared first; written fresh from stdlib 2.2). The order
//!   is the forward one (V - other.V), so low <= high holds and the call does not raise.
module Conf;
// trace: Clamp(v=3, lo=1, hi=5): 3.CompareTo(1) = 2 is not less than 0 and 3.CompareTo(5) = -2 is not greater
// trace: than 0, so value 3. Clamp(0, 1, 5): 0.CompareTo(1) = -1 is less than 0, so low = 1. Clamp(9, 1, 5):
// trace: 9.CompareTo(5) = 4 is greater than 0, so high = 5. The line is "3 1 5"

public class C: IComparable<C>
  public V: int;
  public constructor(v: int)
    this.V := v;
  end constructor;
  public method CompareTo(other: int): int => 0;
  public method CompareTo(other: C): int => V - other.V;
end C;

public class Program
  public static method Main()
    using var lo := new C(1);
    using var hi := new C(5);
    using var v3 := new C(3);
    using var v0 := new C(0);
    using var v9 := new C(9);
    var a := Math.Clamp(v3, lo, hi).V;
    var b := Math.Clamp(v0, lo, hi).V;
    var c := Math.Clamp(v9, lo, hi).V;
    Console.WriteLine(a.ToString() + " " + b.ToString() + " " + c.ToString());
  end Main;
end Program;
