//! case: l5_9968
//! doc: stdlib
//! section: 5
//! title: Max and Min with a capturing selector build a record U per element
//! rule: public method Max<U>(selector: (T) -> U): U where U: IComparable<U>;
//! cites: 5, 2.8, 14.2, 27.3
//! expect: run
//! output: 50
//!   103
//!   50
//! issue: 9367
//! notes: Max: cents 13, 103, 17 -> Pt(50, 103). Min: cents -2, -47, -4 -> the item 50.
module Conf;

public record Pt(tag: int, cents: int): IComparable<Pt>
  public method CompareTo(other: Pt): int => (if cents > other.cents then 1 else (if cents < other.cents then -1 else 0));
end Pt;

public record Item(val: int);

public class Program
  public static method Main()
    var a := new Array<Item>();
    a.Add(new Item(5));
    a.Add(new Item(50));
    a.Add(new Item(7));
    var off := 3;
    var hi := a.Max(lambda(i) => new Pt(i.val, i.val * 2 + off));
    Console.WriteLine(hi.tag);
    Console.WriteLine(hi.cents);
    var lo := a.Min(lambda(i) => new Pt(i.val, 0 - i.val + off));
    Console.WriteLine(lo.tag);
  end Main;
end Program;
