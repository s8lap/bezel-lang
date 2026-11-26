//! case: l5_9930
//! doc: stdlib
//! section: 5
//! title: Max and Min over enum values with an identity selector order by CompareTo, ties included
//! rule: public method Max<U>(selector: (T) -> U): U where U: IComparable<U>;
//! cites: 5, 2.8, 10.5
//! expect: run
//! output: 0 2
//!   1 1
//!   2 2
//! notes: Harvested from the #9459 review (r43-rev-m180-9459, p1_ties; the probe's comparator was not
//!   antisymmetric, so this case uses the corpus's reversed-ordinal Prio comparator of l4_4_9920).
//!   Prio.CompareTo makes a LOWER ordinal GREATER (2.8: positive means a > b), so the order is High < Medium
//!   < Low. Max(selector) returns the greatest selected value (the selector's U is IComparable<U>), Min the
//!   least. Trace: [Medium, High, Low, High, Low] has greatest Low (ordinal 0) and least High (2): `0 2`. A
//!   single [Medium] is both: `1 1`. [High, High] is both High: `2 2`. An ordinal comparison would answer
//!   High and Low the other way round.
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
    var many := new Array<Prio>();
    many.Add(Prio.Medium);
    many.Add(Prio.High);
    many.Add(Prio.Low);
    many.Add(Prio.High);
    many.Add(Prio.Low);
    var mx := many.Max(lambda(x) => x);
    var mn := many.Min(lambda(x) => x);
    Console.WriteLine($"{int(mx)} {int(mn)}");
    var one := new Array<Prio>();
    one.Add(Prio.Medium);
    var a := one.Max(lambda(x) => x);
    var b := one.Min(lambda(x) => x);
    Console.WriteLine($"{int(a)} {int(b)}");
    var same := new Array<Prio>();
    same.Add(Prio.High);
    same.Add(Prio.High);
    var c := same.Max(lambda(x) => x);
    var d := same.Min(lambda(x) => x);
    Console.WriteLine($"{int(c)} {int(d)}");
  end Main;
end Program;
