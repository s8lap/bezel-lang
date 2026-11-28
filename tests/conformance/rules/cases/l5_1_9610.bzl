//! case: l5_1_9610
//! doc: stdlib
//! section: 5.1
//! title: MinOrNull and MaxOrNull over an enum with a reversed CompareTo follow that CompareTo
//! rule: public method MinOrNull(): T?;
//! cites: 5.1, 2.8, 14.2
//! expect: run
//! stdout: 2 0
//! issue: 9503
//! notes: Harvested from the #9521 review (r43-rev-c210-9521, probe p06; reject twin s14_2_9613). Trace: CompareTo returns 1 when this has the lower ordinal, so High < Medium < Low. Over [Low, High, Medium] MinOrNull is High (2) and MaxOrNull is Low (0). The ordinal order would print 0 2. The nullable results are non-null here, read with `!`.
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
    using var a := new Array<Prio>(3, Prio.Low);
    a[0] := Prio.Low;
    a[1] := Prio.High;
    a[2] := Prio.Medium;
    var mn: Prio? := a.MinOrNull();
    var mx: Prio? := a.MaxOrNull();
    Console.WriteLine(int(mn!).ToString() + " " + int(mx!).ToString());
    return 0;
  end Main;
end Program;
