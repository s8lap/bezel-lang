//! case: s14_2_9922
//! doc: spec
//! section: 14.2
//! title: Stack<Ord?>.Max() is rejected: a nullable element type does not satisfy the IComparable bound
//! rule: a class or interface bound admits only non-nullable substitutions, as `where T: class` does
//! cites: 14.2, 7.1
//! expect: reject
//! diagnostic: icomparable
//! notes: Harvested from the #9537 review (r43-rev-m226-9537, probe q05; the probe's Min over
//!   Queue<Plain?> is not used, because Plain has no CompareTo and would be a second ground). Accepting
//!   twin: l5_1_9910.
module Conf;

public enum Ord: IComparable<Ord>
  A, B, C;
  public method CompareTo(other: Ord): int =>
    (if int(this) < int(other) then -1 elif int(this) > int(other) then 1 else 0);
end Ord;

public class Program
  public static method Main()
    using var a := new Stack<Ord?>();
    a.Push(Ord.B);
    var m := a.Max();
  end Main;
end Program;
