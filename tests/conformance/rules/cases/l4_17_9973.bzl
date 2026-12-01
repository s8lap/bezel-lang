//! case: l4_17_9973
//! doc: stdlib
//! section: 4.17
//! title: sorted collections over an enum with negative constants follow its CompareTo through every operation
//! rule: Ordering is defined by `K`'s `IComparable<K>.CompareTo`
//! cites: 4.17, 4.18, 2.8, 10.2
//! expect: run
//! issue: 9397
//! output: TrueTrue3
//!   200,3,-5,
//!   200 -5
//!   True2200-5
//!   3,-5,
//! notes: Harvested from the #9397 review (rev-c08-9444, probe l). CompareTo reverses the integer order,
//!   so the least element is the largest constant: iteration is 200, 100, 3, -5. After Remove(High) the
//!   set is {200, 3, -5}: First = 200 and Last = -5 (stdlib 4.18: First is the least, Last the
//!   greatest). The dictionary holds keys {200, -5, 3} and FirstKey = 200, LastKey = -5 (stdlib 4.17);
//!   after Remove(Top) iteration is 3, -5.
module Conf;

enum Prio: IComparable<Prio>
  Low := -5, Medium := 3, High := 100, Top := 200;
  public method CompareTo(other: Prio): int =>
    (if int(this) < int(other) then 1
     elif int(this) > int(other) then -1
     else 0);
end Prio;

public class Program
  public static method Main()
    using var s := new SortedSet<Prio>();
    s.Add(Prio.High);
    s.Add(Prio.Low);
    s.Add(Prio.Medium);
    s.Add(Prio.Top);
    var has := s.Contains(Prio.Medium);
    var removed := s.Remove(Prio.High);
    Console.WriteLine(has.ToString() + removed.ToString() + s.Count.ToString());
    for var e in s do Console.Write(int(e).ToString() + ","); end for;
    Console.WriteLine();
    Console.WriteLine(int(s.First).ToString() + " " + int(s.Last).ToString());
    using var d := new SortedDictionary<Prio, int>();
    d.Add(Prio.Top, 4);
    d.Add(Prio.Low, 1);
    d.Add(Prio.Medium, 2);
    Console.WriteLine(d.ContainsKey(Prio.Low).ToString() + d[Prio.Medium].ToString() + int(d.FirstKey).ToString() + int(d.LastKey).ToString());
    _ := d.Remove(Prio.Top);
    for var kv in d do Console.Write(int(kv.Key).ToString() + ","); end for;
    Console.WriteLine();
  end Main;
end Program;
