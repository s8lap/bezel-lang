//! case: s14_2_9684
//! doc: spec
//! section: 14.2
//! title: Sum() over an IEnumerable<T> with an unconstrained T is refused
//! rule: whose constraints guarantee conformance to I
//! cites: 5.1, 2.19
//! expect: reject
//! diagnostic: INumber
//! issue: 9561
//! notes: Harvested from the #9561 review (r43-rev-c219-9561, probe generic/g_unconstrained). Sum() is
//!   declared in `extension IEnumerable<T> where T: INumber<T>` (stdlib 5.1). An unconstrained T conforms
//!   to INumber<T> only if its constraints guarantee it (spec 14.2 Interface conformance, rule 6); none
//!   does. Admitting twin: s14_2_9685, the same body with `where T: INumber<T>`.
module Conf;

public class Program
  static method U<T>(a: IEnumerable<T>): T => a.Sum();

  public static method Main()
    var ii := new Array<int>();
    ii.Add(1);
    Console.WriteLine(U<int>(ii));
  end Main;
end Program;
