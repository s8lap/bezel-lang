//! case: l2_8_9961
//! doc: stdlib
//! section: 2.8
//! title: Min and Max(selector) with a reversed CompareTo swap the extremes
//! rule: public method Min<U>(selector: (T) -> U): U where U: IComparable<U>;
//! cites: 5, 2.8
//! expect: run
//! output: 1
//!   2
//! issue: 9367
//! notes: CompareTo(a, b) = b.cents - a.cents, so the largest cents is the least element (tag 1) and the
//!   smallest cents the greatest (tag 2). No ties.
module Conf;

public record Pt(tag: int, cents: int): IComparable<Pt>
  public method CompareTo(other: Pt): int
    return other.cents - cents;
  end CompareTo;
end Pt;

public class Program
  public static method Main()
    var a := new Array<Pt>();
    a.Add(new Pt(1, 30));
    a.Add(new Pt(2, 10));
    a.Add(new Pt(3, 20));
    a.Add(new Pt(4, 15));
    var lo := a.Min(lambda(p) => p);
    var hi := a.Max(lambda(p) => p);
    Console.WriteLine(lo.tag);
    Console.WriteLine(hi.tag);
  end Main;
end Program;
