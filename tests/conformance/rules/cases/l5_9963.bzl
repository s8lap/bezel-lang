//! case: l5_9963
//! doc: stdlib
//! section: 5
//! title: Max(selector) projects an int source into a record U and keeps the whole record
//! rule: public method Max<U>(selector: (T) -> U): U where U: IComparable<U>;
//! cites: 5, 2.8, 14.2
//! expect: run
//! output: 1
//!   -1
//! issue: 9367
//! notes: Projections Pt(3,-3), Pt(1,-1), Pt(2,-2): greatest by cents is -1, the record Pt(1, -1).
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
    var a := new Array<int>();
    a.Add(3);
    a.Add(1);
    a.Add(2);
    var hi := a.Max(lambda(x) => new Pt(x, 0 - x));
    Console.WriteLine(hi.tag);
    Console.WriteLine(hi.cents);
  end Main;
end Program;
