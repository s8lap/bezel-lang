//! case: s14_2_9683
//! doc: spec
//! section: 14.2
//! title: MaxOrNull() over an Array<Rec?> of a nullable record element is refused
//! rule: a class or interface bound admits only non-nullable substitutions, as `where T: class` does
//! cites: 5.1, 7.1
//! expect: reject
//! diagnostic: IComparable
//! issue: 9544
//! notes: Harvested from the #9561/#9544 review (r43-rev-c219-9561, probe single/maxornull_rq). Admitting
//!   twin: l5_1_9685 (the same calls over the non-nullable element types). Min/Max/MinOrNull/MaxOrNull
//!   without a selector sit in `extension IEnumerable<T> where T: IComparable<T>` (stdlib 5.1); the
//!   interface bound admits only non-nullable T, so a nullable class or record element type is not
//!   admitted.
module Conf;

public record Rec(n: int): IComparable<Rec>
  public method CompareTo(other: Rec): int =>
    (if n < other.n then -1 elif n > other.n then 1 else 0);
end Rec;

public class Program
  public static method Main()
    var q := new Array<Rec?>();
    q.Add(null);
    var m := q.MaxOrNull();
  end Main;
end Program;
