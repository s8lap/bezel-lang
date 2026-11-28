//! case: l5_9632
//! doc: stdlib
//! section: 5
//! title: ThenBy after Select is rejected because Select returns a plain IEnumerable
//! rule: public extension IOrderedEnumerable<T>
//! cites: 5, 26.5
//! expect: reject
//! diagnostic: ThenBy
//! issue: 9564
//! notes: Harvested from the #9564 review (r43-rev-c213-9564, probe p05_select_then). Select is declared
//!   `public method Select<U>(selector: (T) -> U): IEnumerable<U>;` (stdlib 5), so the receiver of ThenBy
//!   has type IEnumerable<int>, which the IOrderedEnumerable extension block does not match. The twin is
//!   l5_9630: delete the Select.
module Conf;

public class Program
  public static method Main()
    var a := new Array<int>(); a.Add(5); a.Add(3);
    Console.WriteLine(a.OrderBy(lambda(x) => x).Select(lambda(x) => x).ThenBy(lambda(x) => x).First());
  end Main;
end Program;
