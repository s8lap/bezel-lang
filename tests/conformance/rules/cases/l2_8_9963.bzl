//! case: l2_8_9963
//! doc: stdlib
//! section: 2.8
//! title: Min(selector) with a record U that declares no CompareTo is rejected
//! rule: public method Min<U>(selector: (T) -> U): U where U: IComparable<U>;
//! cites: 5, 14.2
//! expect: reject
//! diagnostic: icomparable
//! issue: 9367
module Conf;

public record Pt(X: int, Y: int);

public class Program
  public static method Main()
    var a := new Array<Pt>();
    a.Add(new Pt(1, 30));
    a.Add(new Pt(2, 10));
    var lo := a.Min(lambda(p) => p);
    Console.WriteLine(lo.X);
  end Main;
end Program;
