//! case: l5_1_9611
//! doc: stdlib
//! section: 5.1
//! title: Min, Max and OrNull forms over a byte-backed enum with a reversed CompareTo follow it
//! rule: public method MaxOrNull(): T?;
//! cites: 5.1, 2.8, 14.2, 10.2
//! expect: run
//! output: 2 0
//!   2 0
//! issue: 9503
//! notes: Harvested from the #9521 review (r43-rev-c210-9521, probe p08; reject twin s14_2_9612). Trace: CompareTo is int(other) - int(this), so X > Y > Z. Over [X, Y, Z] MinOrNull and Min are Z (2), MaxOrNull and Max are X (0). Line 1 is the OrNull pair, line 2 the plain pair.
module Conf;

public enum U8C: byte, IComparable<U8C>
  X, Y, Z;
  public method CompareTo(other: U8C): int => int(other) - int(this);
end U8C;

public class Program
  public static method Main(): int
    using var a := new Array<U8C>(3, U8C.X);
    a[0] := U8C.X;
    a[1] := U8C.Y;
    a[2] := U8C.Z;
    var mn := a.MinOrNull();
    var mx := a.MaxOrNull();
    Console.WriteLine(int(mn!).ToString() + " " + int(mx!).ToString());
    var mn2 := a.Min();
    var mx2 := a.Max();
    Console.WriteLine(int(mn2).ToString() + " " + int(mx2).ToString());
    return 0;
  end Main;
end Program;
