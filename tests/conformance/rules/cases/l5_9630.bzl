//! case: l5_9630
//! doc: stdlib
//! section: 5
//! title: ThenBy and ThenByDescending chain after OrderBy and read the first element
//! rule: public extension IOrderedEnumerable<T>
//! cites: 5, 26.5
//! expect: run
//! stdout: 3
//! issue: 9564
//! notes: Harvested from the #9564 review (r43-rev-c213-9564, probe p01_chain). Admitting twin of l5_9632:
//!   ThenBy sits directly on OrderBy's IOrderedEnumerable result, which the extension block's head
//!   matches. Trace: a is 5, 3, 5; OrderBy by x is 3, 5, 5; the two 5s tie on every later key (the sort
//!   is stable, stdlib 2.x sorting contract), so the first element is 3.
module Conf;

public class Program
  public static method Main()
    var a := new Array<int>(); a.Add(5); a.Add(3); a.Add(5);
    var q := a.OrderBy(lambda(x) => x).ThenBy(lambda(x) => -x).ThenByDescending(lambda(x) => x);
    Console.WriteLine(q.First());
  end Main;
end Program;
