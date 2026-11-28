//! case: l5_1_9682
//! doc: stdlib
//! section: 5.1
//! title: Sum() over a lazy Where of an Array<int?> is refused
//! rule: public extension IEnumerable<T> where T: INumber<T>
//! cites: 5.1, 14.2, 7.2
//! expect: reject
//! diagnostic: INumber
//! issue: 9561
//! notes: Harvested from the #9561 review (r43-rev-c219-9561, probe single/sum_where_nullint). Sum() without a
//!   selector is declared in `extension IEnumerable<T> where T: INumber<T>` (stdlib 5.1). Admitting twin:
//!   l5_1_9684 (the same calls over int and double elements).
module Conf;

public class Program
  public static method Main()
    var q := new Array<int?>();
    q.Add(1);
    var total := q.Where(lambda(v) => true).Sum();
  end Main;
end Program;
