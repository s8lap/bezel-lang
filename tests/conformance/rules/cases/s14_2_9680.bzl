//! case: s14_2_9680
//! doc: spec
//! section: 14.2
//! title: Max() over an Array<Cls?> of a nullable class element is refused
//! rule: a class or interface bound admits only non-nullable substitutions, as `where T: class` does
//! cites: 5.1, 7.1
//! expect: reject
//! diagnostic: IComparable
//! issue: 9544
//! notes: Harvested from the #9561/#9544 review (r43-rev-c219-9561, probe single/max_cq). Admitting twin:
//!   l5_1_9685 (the same calls over the non-nullable element types). Min/Max/MinOrNull/MaxOrNull without
//!   a selector sit in `extension IEnumerable<T> where T: IComparable<T>` (stdlib 5.1); the interface
//!   bound admits only non-nullable T, so a nullable class or record element type is not admitted.
module Conf;

public class Cls: IComparable<Cls>
  public v: int;

  public constructor(v: int)
    this.v := v;
  end constructor;

  public method CompareTo(other: Cls): int =>
    (if v < other.v then -1 elif v > other.v then 1 else 0);
end Cls;

public class Program
  public static method Main()
    var q := new Array<Cls?>();
    q.Add(null);
    var m := q.Max();
  end Main;
end Program;
