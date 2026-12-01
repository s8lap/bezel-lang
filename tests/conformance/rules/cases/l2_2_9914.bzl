//! case: l2_2_9914
//! doc: stdlib
//! section: 2.2
//! title: Math.Min and Max inside a generic body over IComparable<T> order a class by its own CompareTo
//! rule: `Min(a, b)` returns `a` when `a.CompareTo(b) <= 0` and `b` otherwise; `Max(a, b)` returns `a`
//!   when `a.CompareTo(b) >= 0` and `b` otherwise
//! cites: 2.2, 2.8, 14.2
//! expect: run
//! stdout: 0 2
//! issue: 9991
//! notes: Harvested from the #9991 review (rev2-c21 probe g01_generic_body, the class half; written
//!   fresh from stdlib 2.2). Inside `Mx<T>` and `Mn<T> where T: IComparable<T>`, the call is read at T's
//!   substitution (14.2: the body sees the bound's members whatever T is). At T := C the ordering is C's
//!   reversed CompareTo(C?), the int overload declared first being foreign.
module Conf;
// trace: c0.V = 0, c1.V = 2, c0.CompareTo(c1) = 2. Mx = Math.Max(c0, c1): 2 >= 0, so c0, V 0. Mn = Math.Min:
// trace: 2 <= 0 is false, so c1, V 2. The line is Mx then Mn: "0 2"

public class C: IComparable<C>
  public V: int;
  public constructor(v: int)
    this.V := v;
  end constructor;
  public method CompareTo(other: int): int => 0;
  public method CompareTo(other: C?): int => other!.V - this.V;
end C;

public class Program
  public static method Mx<T>(a: T, b: T): T where T: IComparable<T> => Math.Max(a, b);
  public static method Mn<T>(a: T, b: T): T where T: IComparable<T> => Math.Min(a, b);

  public static method Main()
    using var c0 := new C(0);
    using var c1 := new C(2);
    var hi := Mx(c0, c1).V;
    var lo := Mn(c0, c1).V;
    Console.WriteLine(hi.ToString() + " " + lo.ToString());
  end Main;
end Program;
