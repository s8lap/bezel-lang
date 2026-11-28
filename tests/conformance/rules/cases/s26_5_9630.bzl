//! case: s26_5_9630
//! doc: spec
//! section: 26.5
//! title: ThenBy on a variable declared IEnumerable is rejected though it holds an ordered sequence
//! rule: Extensions are resolved on the **compile-time** type of the receiver, not the runtime type.
//! cites: 26.5, 26.5.1
//! expect: reject
//! diagnostic: ThenBy
//! issue: 9564
//! notes: Harvested from the #9564 review (r43-rev-c213-9564, probe p13_ienum_named). The variable holds
//!   OrderBy's ordered sequence at run time but its declared type is IEnumerable<int>; the extension
//!   block is on IOrderedEnumerable<T> (stdlib 5), so the receiver's compile-time type picks no ThenBy.
//!   Twin: l5_9631 (an inferred local keeps the ordered type).
module Conf;

public class Program
  public static method Main()
    var a := new Array<int>(); a.Add(5); a.Add(3);
    var e: IEnumerable<int> := a.OrderBy(lambda(x) => x);
    Console.WriteLine(e.ThenBy(lambda(x) => x).First());
  end Main;
end Program;
