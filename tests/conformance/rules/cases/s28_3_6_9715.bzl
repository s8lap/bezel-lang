//! case: s28_3_6_9715
//! doc: spec
//! section: 28.3.6
//! title: a static IOrderedEnumerable return carrying a parameter through a block body lends it
//! rule: whose declared return type (nullability stripped) is a class or interface type that no other
//!   row of the announcement table claims lends its result (row 4)
//! cites: 28.3.6, 28.3.5
//! expect: run
//! output: 1
//! notes: Harvested from the #9783 review (r43-rev-c231-9783, probe r09). IOrderedEnumerable<T> is a
//!   derived interface, outside the mint-announcing head set, so the call lends (28.3.6) and the
//!   result borrows from o, which lives to the end of Main. Rejected at the declaration until v0.371.
//! issue: 3054
module Conf;

public class Program
  public static method P(o: IOrderedEnumerable<int>): IOrderedEnumerable<int>
    var t := o;
    return t;
  end P;

  public static method Main(): int
    var a: Array<int> := [3, 1, 2];
    var o := a.OrderBy(lambda(x) => x);
    Console.WriteLine(P(o).First());
    return 0;
  end Main;
end Program;
