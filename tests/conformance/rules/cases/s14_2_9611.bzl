//! case: s14_2_9611
//! doc: spec
//! section: 14.2
//! title: MaxOrNull over a lazy Where of an enum that lists no IComparable is rejected
//! rule: For an interface I and a candidate type T, T **conforms to** I exactly when one of the following holds:
//! cites: 14.2, 10.5, 5.1
//! expect: reject
//! diagnostic: icomparable
//! issue: 9520
//! notes: Harvested from the #9521 review (r43-rev-c210-9521, probe p03). The receiver is a lazy sequence whose element type is Plain, which conforms to no IComparable; the constrained block of stdlib 5.1 does not apply. Deletion test: without the MaxOrNull call the file compiles.
module Conf;

public enum Plain
  A, B, C;
end Plain;

public class Program
  public static method Main()
    using var a := new Array<Plain>(2, Plain.A);
    var m := a.Where(lambda(x) => true).MaxOrNull();
  end Main;
end Program;
