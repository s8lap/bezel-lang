//! case: s14_2_9924
//! doc: spec
//! section: 14.2
//! title: Where-then-Max over an Array<Ord?> is rejected: filtering nulls does not change the element
//!   type
//! rule: a class or interface bound admits only non-nullable substitutions, as `where T: class` does
//! cites: 14.2, 7.1
//! expect: reject
//! diagnostic: icomparable
//! notes: Harvested from the #9537 review (r43-rev-m226-9537, probe q13). Where keeps the element type
//!   Ord?, so the lazy receiver still has T = Ord?, and the bound is judged on the type, not on the
//!   runtime contents. Accepting twin: l5_1_9911 (Select to a non-nullable element type).
module Conf;

public enum Ord: IComparable<Ord>
  A, B, C;
  public method CompareTo(other: Ord): int =>
    (if int(this) < int(other) then -1 elif int(this) > int(other) then 1 else 0);
end Ord;

public class Program
  public static method Main()
    using var a := new Array<Ord?>();
    a.Add(Ord.B);
    a.Add(null);
    var m := a.Where(lambda(x) => x <> null).Max();
  end Main;
end Program;
