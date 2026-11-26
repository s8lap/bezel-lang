//! case: l5_9960
//! doc: stdlib
//! section: 5
//! title: Max(selector) over a record U orders by the record's own CompareTo
//! rule: public method Max<U>(selector: (T) -> U): U where U: IComparable<U>;
//! cites: 5, 2.8, 14.2
//! expect: run
//! output: 1
//!   30
//! issue: 9367
//! notes: Cents 30/10/20 under an ascending CompareTo: the greatest element is Pt(1, 30). Holds the whole
//!   record, not a field.
module Conf;

public record Pt(tag: int, cents: int): IComparable<Pt>
  public method CompareTo(other: Pt): int
    if cents < other.cents then return -1; end if;
    if cents > other.cents then return 1; end if;
    return 0;
  end CompareTo;
end Pt;

public class Program
  public static method Main()
    var a := new Array<Pt>();
    a.Add(new Pt(1, 30));
    a.Add(new Pt(2, 10));
    a.Add(new Pt(3, 20));
    var hi := a.Max(lambda(p) => p);
    Console.WriteLine(hi.tag);
    Console.WriteLine(hi.cents);
  end Main;
end Program;
