//! case: l5_9969
//! doc: stdlib
//! section: 5
//! title: Max(selector) over a generic record U<T> with its own CompareTo
//! rule: public method Max<U>(selector: (T) -> U): U where U: IComparable<U>;
//! cites: 5, 2.8, 14.2
//! expect: run
//! output: y
//!   40
//! issue: 9367
module Conf;

public record W<T>(a: T, b: int): IComparable<W<T>>
  public method CompareTo(other: W<T>): int => (if b > other.b then 1 else (if b < other.b then -1 else 0));
end W;

public class Program
  public static method Main()
    var w := new Array<W<string>>();
    w.Add(new W<string>("x", 4));
    w.Add(new W<string>("y", 40));
    w.Add(new W<string>("z", 7));
    var m := w.Max(lambda(q) => q);
    Console.WriteLine(m.a);
    Console.WriteLine(m.b);
  end Main;
end Program;
