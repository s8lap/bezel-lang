//! case: l5_9931
//! doc: stdlib
//! section: 5
//! title: Min and Max with a record-field selector yielding an enum order by the enum's own CompareTo
//! rule: public method Min<U>(selector: (T) -> U): U where U: IComparable<U>;
//! cites: 5, 2.8, 10.5
//! expect: run
//! output: 2 0
//!   2
//! notes: Harvested from the #9459 review (r43-rev-m180-9459, p3_record_class). The selector projects an enum
//!   field of a record, and a constant selector projects Prio.High. Prio orders High < Medium < Low (2.8:
//!   CompareTo's sign). Trace: items with Medium, High, Low: Min is High (ordinal 2) and Max is Low (0),
//!   printed `2 0`. A constant selector over two strings answers its one value on Max: High, ordinal 2.
module Conf;

public enum Prio: IComparable<Prio>
  Low, Medium, High;
  public method CompareTo(other: Prio): int =>
    (if int(this) < int(other) then 1
     elif int(this) > int(other) then -1
     else 0);
end Prio;

public record Item(Name: string, Level: Prio);

public class Program
  public static method Main()
    var items := new Array<Item>();
    items.Add(new Item("a", Prio.Medium));
    items.Add(new Item("b", Prio.High));
    items.Add(new Item("c", Prio.Low));
    var lo := items.Min(lambda(i) => i.Level);
    var hi := items.Max(lambda(i) => i.Level);
    Console.WriteLine($"{int(lo)} {int(hi)}");
    var names := new Array<string>();
    names.Add("p");
    names.Add("q");
    Console.WriteLine(int(names.Max(lambda(s) => Prio.High)));
  end Main;
end Program;
