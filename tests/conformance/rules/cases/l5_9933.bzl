//! case: l5_9933
//! doc: stdlib
//! section: 5
//! title: Min with a selector yielding an enum raises InvalidOperationException on an empty source
//! rule: InvalidOperationException on an empty source
//! cites: 5, 2.8
//! expect: run
//! stdout: empty-min
//! notes: Harvested from the #9459 review (r43-rev-m180-9459, p2b_empty_min). The Min twin of l5_9932.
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
      Console.WriteLine(int(e.Min(lambda(x) => x)));
    catch
      InvalidOperationException => Console.WriteLine("empty-min"),
    end try;
  end Main;
end Program;
