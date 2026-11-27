//! case: l5_1_9912
//! doc: stdlib
//! section: 5.1
//! title: the selector form of Min over an Array<Ord?> is admitted: the bound falls on the projected
//!   int
//! rule: public method Min<U>(selector: (T) -> U): U where U: IComparable<U>;
//! cites: 5.1, 14.2
//! expect: run
//! stdout: 1
//! notes: Harvested from the #9537 review (r43-rev-m226-9537, probe q16). Boundary control of the
//!   nullable-element rejections: the selector overload bounds U (the projected int), not T. Trace:
//!   elements [B, null] project to [1, 99]; Min is 1.
module Conf;

public enum Ord: IComparable<Ord>
  A, B, C;
  public method CompareTo(other: Ord): int =>
    (if int(this) < int(other) then -1 elif int(this) > int(other) then 1 else 0);
end Ord;

public class Program
  public static method Main(): int
    using var a := new Array<Ord?>();
    a.Add(Ord.B);
    a.Add(null);
    var m := a.Min(lambda(x) => (if x = null then 99 else int(x ?? Ord.A)));
    Console.WriteLine(m);
    return 0;
  end Main;
end Program;
