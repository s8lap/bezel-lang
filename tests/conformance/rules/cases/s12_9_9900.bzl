//! case: s12_9_9900
//! doc: spec
//! section: 12.9
//! title: Concat refuses an Array<int> argument on an Array<long> receiver
//! rule: For value-typed T, the only legal assignment of `IEnumerable<T>` is to `IEnumerable<T>` itself or to
//!   `Object`.
//! cites: 5, 12.9, 26.5
//! expect: reject
//! diagnostic: the argument to `Concat` has element type
//! notes: Harvested from the #9451 review (r43-rev-m176-9451, b13_int_long_reject). Concat's parameter is
//!   IEnumerable<T> (stdlib 5) and T is fixed by the receiver first (26.5), so T is long; an Array<int>
//!   argument is an IEnumerable<int>, and 12.9 allows a value-typed T no assignment but to itself. Accepting
//!   twin: l5_9920.
module Conf;

public class Program
  public static method Main()
    var a := new Array<long>();
    var b := new Array<int>();
    Console.WriteLine(a.Concat(b).Count());
  end Main;
end Program;
