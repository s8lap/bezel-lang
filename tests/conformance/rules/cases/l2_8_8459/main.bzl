//! case: l2_8_8459
//! doc: stdlib
//! section: 2.8
//! title: an imported generic's own-type bounds admit int when the importer names them
//! rule: The stdlib's primitives and `string` conform to `IComparable<T>`/`IEquatable<T>` at their own type only
//! cites: 2.9, 14.2
//! expect: run
//! output: True
//!   11
//!   13
//!   13
//!   1
//! issue: 10486
//! notes: Harvested from the rev-m41 and r45-m41-prim-bound reviews. Multi-module: lib.bzl declares the bounded generics, main.bzl imports and uses them. Spec 2.8.2 (cross-module use of a public generic is not restricted relative to same-module use) carries the same-module verdict across the boundary.
module App;
import Lib;
// trace: Cmp<int> (IComparable<int>), AtInt<int> (IComparable<int>), Two<int,int> are own-type bounds, admitted. H.Lt<int>(1,2) is 1.CompareTo(2) < 0, True. AtI<int>(1) returns 11. TwoM<int,int>(1,2) and inferred TwoM(1,2) return 13 (bound IComparable<int>, argument types int,int). c.Id() returns 1.
public class Program
  public static method Main()
    var c := new Cmp<int>();
    var d := new AtInt<int>();
    var e := new Two<int, int>();
    Console.WriteLine(H.Lt<int>(1, 2));
    Console.WriteLine(H.AtI<int>(1));
    Console.WriteLine(H.TwoM<int, int>(1, 2));
    Console.WriteLine(H.TwoM(1, 2));
    Console.WriteLine(c.Id());
  end Main;
end Program;
