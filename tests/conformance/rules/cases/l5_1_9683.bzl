//! case: l5_1_9683
//! doc: stdlib
//! section: 5.1
//! title: Sum() over a lazy Where of an Array of a user class that is not an INumber is refused
//! rule: public extension IEnumerable<T> where T: INumber<T>
//! cites: 5.1, 2.19, 14.2
//! expect: reject
//! diagnostic: INumber
//! issue: 9561
//! notes: Harvested from the #9561 review (r43-rev-c219-9561, probe single/sum_where_item). Sum() without a
//!   selector is declared in `extension IEnumerable<T> where T: INumber<T>` (stdlib 5.1). Admitting twin:
//!   l5_1_9684 (the same calls over int and double elements).
module Conf;

public class Item
  public v: int;

  public constructor(v: int)
    this.v := v;
  end constructor;
end Item;

public class Program
  public static method Main()
    var q := new Array<Item>();
    var total := q.Where(lambda(v) => true).Sum();
  end Main;
end Program;
