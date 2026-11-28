//! case: l5_9631
//! doc: stdlib
//! section: 5
//! title: ThenByDescending and ThenBy are admitted on an inferred local holding an ordered result
//! rule: public extension IOrderedEnumerable<T>
//! cites: 5, 26.5
//! expect: run
//! output: 5
//!   5
//! issue: 9564
//! notes: Harvested from the #9564 review (r43-rev-c213-9564, producer candidate thenby_on_ordered_admitted,
//!   named-local line dropped for #9781; probe p12). The local's inferred type is OrderBy's
//!   IOrderedEnumerable result, so the extension block applies. Trace: loc orders 5, 3, 5 as 3, 5, 5;
//!   ThenByDescending by x leaves the tied 5s in place, so Last is 5. up orders 5, 3, 5 descending as 5,
//!   5, 3; ThenBy by x leaves them in place, First is 5.
module Conf;

public class Program
  public static method Main()
    var a := new Array<int>(); a.Add(5); a.Add(3); a.Add(5);
    var loc := a.OrderBy(lambda(x) => x);
    Console.WriteLine(loc.ThenByDescending(lambda(x) => x).Last());
    var up := a.OrderByDescending(lambda(x) => x);
    Console.WriteLine(up.ThenBy(lambda(x) => x).First());
  end Main;
end Program;
