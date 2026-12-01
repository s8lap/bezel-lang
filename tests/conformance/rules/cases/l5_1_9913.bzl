//! case: l5_1_9913
//! doc: stdlib
//! section: 5.1
//! title: Min and Max of an Array of enum values follow the enum's CompareTo, int overload first
//! rule: `Min` and `Max` without a selector are generic over comparable types:
//! cites: 5.1, 2.8, 11.2
//! expect: run
//! issue: 9444
//! stdout: 20
//! notes: Harvested from the #9444 review (rev-c08-9444, probe j). The enum's CompareTo returns 1 when
//!   int(this) < int(other), so under the ordering (stdlib 2.8: negative means a < b) High < Medium < Low.
//!   Min is therefore High (2) and Max is Low (0). Only `CompareTo(other: Prio)` matches
//!   `IComparable<Prio>.CompareTo` (spec 11.2). That Min is the least and Max the greatest element under
//!   `<` rests on the operators' names and 2.8's definition of `<`; l5_1_0204 pins the same reading.
module Conf;

enum Prio: IComparable<Prio>
  Low, Medium, High;
  public method CompareTo(other: int): int => 0;
  public method CompareTo(other: Prio): int =>
    (if int(this) < int(other) then 1
     elif int(this) > int(other) then -1
     else 0);
end Prio;

public class Program
  public static method Main()
    using var a := new Array<Prio>(3, Prio.Low);
    a[0] := Prio.Low;
    a[1] := Prio.High;
    a[2] := Prio.Medium;
    var lo := a.Min();
    var hi := a.Max();
    Console.WriteLine(int(lo).ToString() + int(hi).ToString());
  end Main;
end Program;
