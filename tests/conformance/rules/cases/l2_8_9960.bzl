//! case: l2_8_9960
//! doc: stdlib
//! section: 2.8
//! title: Max(selector) and Min(selector) over a record U conforming through an interface chain
//! rule: public method Max<U>(selector: (T) -> U): U where U: IComparable<U>;
//! cites: 5, 2.8, 14.2
//! expect: run
//! output: 1
//!   2
//! issue: 9367
//! notes: A record listing IRank<Pt>, which extends IComparable<Pt>, conforms to IComparable<Pt> (spec
//!   14.2 rule 1).
module Conf;

public interface IRank<T>: IComparable<T>
end IRank;

public record Pt(tag: int, cents: int): IRank<Pt>
  public pure method CompareTo(other: Pt): int => (if cents > other.cents then 1 else (if cents < other.cents then -1 else 0));
end Pt;

public class Program
  public static method Main()
    var a := new Array<Pt>();
    a.Add(new Pt(1, 30));
    a.Add(new Pt(2, 10));
    a.Add(new Pt(3, 20));
    Console.WriteLine(a.Max(lambda(p) => p).tag);
    Console.WriteLine(a.Min(lambda(p) => p).tag);
  end Main;
end Program;
