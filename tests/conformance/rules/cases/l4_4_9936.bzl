//! case: l4_4_9936
//! doc: stdlib
//! section: 4.4
//! title: Array.Sorted over a generic class uses the CompareTo taking the class, int overload first
//! rule: for a concrete element type the natural-order comparer is that type's own `CompareTo`
//! cites: 4.4, 2.8, 11.2, 14.2, 22.6
//! expect: run
//! stdout: 210
//! issue: 9974
//! notes: Harvested from the #9974 review (rev-m20m26m28, probe admit_generic_class_int_overload_first).
//!   Same boundary as l4_4_9935 at a generic class instantiated at string: `CompareTo(other: int)` is
//!   declared first and returns 0; only `CompareTo(other: G<T>)` matches `IComparable<G<T>>`.
module Conf;
// trace: elements V = 0, 2, 1 of G<string>; x precedes y when y.V - x.V < 0, i.e. x.V > y.V; sorted
// trace: order 2, 1, 0 gives "210"

public class G<T>: IComparable<G<T>>
  public V: int;
  public constructor(v: int)
    this.V := v;
  end constructor;
  public method CompareTo(other: int): int => 0;
  public method CompareTo(other: G<T>): int => other.V - this.V;
end G;

public class Program
  public static method Main()
    using var c0 := new G<string>(0);
    using var c1 := new G<string>(2);
    using var c2 := new G<string>(1);
    using var a := new Array<G<string>>(3, c0);
    a[0] := c0;
    a[1] := c1;
    a[2] := c2;
    using var s := a.Sorted();
    Console.WriteLine(s[0].V.ToString() + s[1].V.ToString() + s[2].V.ToString());
  end Main;
end Program;
