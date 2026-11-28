//! case: l2_19_9681
//! doc: stdlib
//! section: 2.19
//! title: Sum() over a lazy Where of an Array<char> is refused
//! rule: `char` is not an `INumber<T>` conformer
//! cites: 5.1, 2.19
//! expect: reject
//! diagnostic: INumber
//! issue: 9561
//! notes: Harvested from the #9561 review (r43-rev-c219-9561, probe single/sum_where_char). Sum() without a
//!   selector is declared in `extension IEnumerable<T> where T: INumber<T>` (stdlib 5.1). Admitting twin:
//!   l5_1_9684 (the same calls over int and double elements).
module Conf;

public class Program
  public static method Main()
    var c := new Array<char>();
    c.Add('a');
    var total := c.Where(lambda(v) => true).Sum();
  end Main;
end Program;
