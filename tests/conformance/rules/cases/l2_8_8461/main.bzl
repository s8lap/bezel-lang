//! case: l2_8_8461
//! doc: stdlib
//! section: 2.8
//! title: an imported class bound IComparable<TimeSpan> refuses an int type argument at its naming
//! rule: The stdlib's primitives and `string` conform to `IComparable<T>`/`IEquatable<T>` at their own type only
//! cites: 2.9, 14.2
//! expect: reject
//! diagnostic: type argument
//! issue: 10486
//! notes: Harvested from the rev-m41 and r45-m41-prim-bound reviews. Multi-module: lib.bzl declares the bounded generic, main.bzl imports it and names a primitive at the wrong stdlib type. The same-module verdict carries across the boundary (spec 2.8.2, cross-module use of a public generic is not restricted relative to same-module use).
module App;
import Lib;
// trace: AtTs<T> where T: IComparable<TimeSpan>; new AtTs<int>() names T = int, which conforms to IComparable<int> only: refused.
public class Program
  public static method Main()
    var c := new AtTs<int>();
  end Main;
end Program;
