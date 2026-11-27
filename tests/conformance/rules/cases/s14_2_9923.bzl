//! case: s14_2_9923
//! doc: spec
//! section: 14.2
//! title: Set<Ord?>.Max() is rejected: a nullable element type does not satisfy the IComparable bound
//! rule: a class or interface bound admits only non-nullable substitutions, as `where T: class` does
//! cites: 14.2, 7.1
//! expect: reject
//! diagnostic: icomparable
//! notes: Harvested from the #9537 review (r43-rev-m226-9537, probe q07). Accepting twin: l5_1_9910.
module Conf;

public enum Ord: IComparable<Ord>
  A, B, C;
  public method CompareTo(other: Ord): int =>
    (if int(this) < int(other) then -1 elif int(this) > int(other) then 1 else 0);
end Ord;

public class Program
  public static method Main()
    using var a := new Set<Ord?>();
    a.Add(Ord.B);
    var m := a.Max();
  end Main;
end Program;
