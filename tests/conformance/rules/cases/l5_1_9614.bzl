//! case: l5_1_9614
//! doc: stdlib
//! section: 5.1
//! title: MinOrNull and MaxOrNull over an empty Array of a conforming enum return null
//! rule: // null if empty
//! cites: 5.1, 14.2
//! expect: run
//! output: null
//!   null
//! issue: 9521
//! notes: Harvested from the #9521 review (r43-rev-c210-9521, probe p07). Empty source: both OrNull forms return null (no exception). Trace: mn = null and mx = null, each printing `null`.
module Conf;

public enum Prio: IComparable<Prio>
  Low, Medium, High;
  public method CompareTo(other: Prio): int =>
    (if int(this) < int(other) then 1
     elif int(this) > int(other) then -1
     else 0);
end Prio;

public class Program
  public static method Main(): int
    using var a := new Array<Prio>(0, Prio.Low);
    var mn := a.MinOrNull();
    var mx := a.MaxOrNull();
    if mn = null then Console.WriteLine("null"); else Console.WriteLine("x"); end if;
    if mx = null then Console.WriteLine("null"); else Console.WriteLine("x"); end if;
    return 0;
  end Main;
end Program;
