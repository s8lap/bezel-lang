//! case: l5_9985
//! doc: stdlib
//! section: 5
//! title: Max and Min over an enum with a reversed CompareTo order by it, with and without a selector
//! rule: public method Max<U>(selector: (T) -> U): U where U: IComparable<U>;
//! cites: 5, 10.5, 14.2
//! expect: run
//! output: 0
//!   2
//!   0
//!   2
//!   1
//! notes: Harvested from the #9471 review (r43-rev-m211-9471, probe b_cmp_sel; accepting twin of
//!   l5_9982). Cmp declares IComparable<Cmp> with a CompareTo that makes the LOWER ordinal the greater
//!   value, so the order is Z < Y < X. Over [Y, Z, X], Max is X (0) and Min is Z (2), by selector and
//!   by the no-selector forms alike, and a one-element Where result gives Y (1).
module Conf;

public enum Cmp: IComparable<Cmp>
  X, Y, Z;

  public method CompareTo(other: Cmp): int =>
    (if int(this) < int(other) then 1
     elif int(this) > int(other) then -1
     else 0);
end Cmp;

public class Program
  public static method Main()
    var lv := new Array<Cmp>();
    lv.Add(Cmp.Y);
    lv.Add(Cmp.Z);
    lv.Add(Cmp.X);
    Console.WriteLine(int(lv.Max(lambda(x) => x)));
    Console.WriteLine(int(lv.Min(lambda(x) => x)));
    Console.WriteLine(int(lv.Max()));
    Console.WriteLine(int(lv.Min()));
    var l2 := new Array<Cmp>();
    l2.Add(Cmp.Y);
    Console.WriteLine(int(l2.Where(lambda(x) => true).Max()));
  end Main;
end Program;
