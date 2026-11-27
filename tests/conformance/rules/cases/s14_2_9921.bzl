//! case: s14_2_9921
//! doc: spec
//! section: 14.2
//! title: LinkedList<Ord?>.Max() is rejected: a nullable element type fails the IComparable bound of
//!   Max
//! rule: a class or interface bound admits only non-nullable substitutions, as `where T: class` does
//! cites: 14.2, 7.1
//! expect: reject
//! diagnostic: icomparable
//! notes: Harvested from the #9537 review (r43-rev-m226-9537, probe q04). The stdlib 5.1 no-selector
//!   Max is declared over `where T: IComparable<T>`; the element type here is Ord?, which satisfies no
//!   class or interface bound. Accepting twin: l5_1_9910 (the same receivers over non-nullable Ord).
module Conf;

public enum Ord: IComparable<Ord>
  A, B, C;
  public method CompareTo(other: Ord): int =>
    (if int(this) < int(other) then -1 elif int(this) > int(other) then 1 else 0);
end Ord;

public class Program
  public static method Main()
    using var a := new LinkedList<Ord?>();
    a.Add(Ord.B);
    a.Add(null);
    var m := a.Max();
  end Main;
end Program;
