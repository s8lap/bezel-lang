//! case: l5_1_9685
//! doc: stdlib
//! section: 5.1
//! title: Max() and Min() over non-nullable class and record elements, plain and lazy, are admitted
//! rule: public extension IEnumerable<T> where T: IComparable<T>
//! cites: 5.1, 14.2
//! expect: run
//! output: 7
//!   3
//!   9
//!   4
//! issue: 9544
//! notes: Harvested from the #9561/#9544 review (r43-rev-c219-9561, probe e_minmax_admit, rewritten smaller).
//!   Admitting twin of s14_2_9680..s14_2_9683: with a non-nullable record or class element type the
//!   IComparable<T> bound is met. Trace: Rec 3,7: Max is 7. Rec 3,7 lazy Where, Min is 3. Cls 4,9: Max is
//!   9. Cls 4,9 lazy Where, Min is 4.
module Conf;

public record Rec(n: int): IComparable<Rec>
  public method CompareTo(other: Rec): int =>
    (if n < other.n then -1 elif n > other.n then 1 else 0);
end Rec;

public class Cls: IComparable<Cls>
  public v: int;

  public constructor(v: int)
    this.v := v;
  end constructor;

  public method CompareTo(other: Cls): int =>
    (if v < other.v then -1 elif v > other.v then 1 else 0);
end Cls;

public class Program
  public static method Main()
    var r := new Array<Rec>();
    r.Add(new Rec(3)); r.Add(new Rec(7));
    using var c1 := new Cls(4);
    using var c2 := new Cls(9);
    var c := new Array<Cls>();
    c.Add(c1); c.Add(c2);
    Console.WriteLine(r.Max().n);
    Console.WriteLine(r.Where(lambda(x) => true).Min().n);
    Console.WriteLine(c.Max().v);
    Console.WriteLine(c.Where(lambda(x) => true).Min().v);
  end Main;
end Program;
