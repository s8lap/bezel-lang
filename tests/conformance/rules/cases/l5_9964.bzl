//! case: l5_9964
//! doc: stdlib
//! section: 5
//! title: Min(selector) over a projected record U returns the projected record
//! rule: public method Min<U>(selector: (T) -> U): U where U: IComparable<U>;
//! cites: 5, 2.8, 14.2
//! expect: run
//! output: 30
//!   1
//! issue: 9367
//! notes: Projections Pt(30, 1) and Pt(10, 2); cents of the projections are 1 and 2, so the least is
//!   Pt(30, 1).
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
    var hi := a.Min(lambda(p) => new Pt(p.cents, p.tag));
    Console.WriteLine(hi.tag);
    Console.WriteLine(hi.cents);
  end Main;
end Program;
