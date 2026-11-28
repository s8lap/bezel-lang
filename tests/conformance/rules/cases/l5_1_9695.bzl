//! case: l5_1_9695
//! doc: stdlib
//! section: 5.1
//! title: Sum() over a lazy Where of a record that is not an INumber is refused
//! rule: public extension IEnumerable<T> where T: INumber<T>
//! cites: 5.1, 14.2
//! expect: reject
//! diagnostic: INumber
//! issue: 9796
//! notes: Harvested from the #9796 review (r43-rev-c233-9796, probe p11_non_inumber, the lazy line). P is a
//!   record that lists no INumber conformance, so it does not satisfy `where T: INumber<T>`; the fix's
//!   record typing must not give Sum() a type here. Record twin of l5_1_9683 (a class). Admitting twin:
//!   l5_1_9690.
module Conf;

public record P(V: int);

public class Program
  public static method Main()
    var a := new Array<P>();
    a.Add(new P(1));
    var s := a.Where(lambda(x) => true).Sum();
  end Main;
end Program;
