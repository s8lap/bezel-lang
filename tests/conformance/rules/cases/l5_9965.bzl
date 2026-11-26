//! case: l5_9965
//! doc: stdlib
//! section: 5
//! title: Max(selector) with a record U through a generic caller's U: IComparable<U> bound
//! rule: public method Max<U>(selector: (T) -> U): U where U: IComparable<U>;
//! cites: 5, 2.8, 14.2
//! expect: run
//! output: 1
//!   30
//! issue: 9367
module Conf;

public record Pt(tag: int, cents: int): IComparable<Pt>
  public method CompareTo(other: Pt): int
    if cents < other.cents then return -1; end if;
    if cents > other.cents then return 1; end if;
    return 0;
  end CompareTo;
end Pt;

public class Program
  public static method H<T, U>(a: Array<T>, f: (T) -> U): U where U: IComparable<U> => a.Max(f);

  public static method Main()
    var a := new Array<Pt>();
    a.Add(new Pt(1, 30));
    a.Add(new Pt(2, 10));
    a.Add(new Pt(3, 20));
    var hi := Program.H(a, lambda(p) => p);
    Console.WriteLine(hi.tag);
    Console.WriteLine(hi.cents);
  end Main;
end Program;
