//! case: l5_9932
//! doc: stdlib
//! section: 5
//! title: Max with a selector yielding an enum raises InvalidOperationException on an empty source
//! rule: InvalidOperationException on an empty source
//! cites: 5, 2.8
//! expect: run
//! stdout: empty-max
//! notes: Harvested from the #9459 review (r43-rev-m180-9459, p2_empty_max). stdlib 5: Min/Max, selector and
//!   no-selector forms alike, raise InvalidOperationException on an empty source. The array is empty, so the
//!   try body raises before anything is printed and the catch prints the marker.
module Conf;

public enum Prio: IComparable<Prio>
  Low, Medium, High;
  public method CompareTo(other: Prio): int =>
    (if int(this) < int(other) then 1
     elif int(this) > int(other) then -1
     else 0);
end Prio;

public class Program
  public static method Main()
    var e := new Array<Prio>();
    try
      Console.WriteLine(int(e.Max(lambda(x) => x)));
    catch
      InvalidOperationException => Console.WriteLine("empty-max"),
    end try;
  end Main;
end Program;
