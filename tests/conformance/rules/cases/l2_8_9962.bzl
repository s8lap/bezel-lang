//! case: l2_8_9962
//! doc: stdlib
//! section: 2.8
//! title: Max(selector) with a record U that declares no CompareTo is rejected
//! rule: public method Max<U>(selector: (T) -> U): U where U: IComparable<U>;
//! cites: 5, 14.2
//! expect: reject
//! diagnostic: icomparable
//! issue: 9367
//! notes: Spec 14.2: a record conforms to IFoo only by implementing it. Pt lists no IComparable<Pt>, so U
//!   = Pt fails the where-clause.
module Conf;

public record Pt(X: int, Y: int);

public class Program
  public static method Main()
    var a := new Array<Pt>();
    a.Add(new Pt(1, 30));
    a.Add(new Pt(2, 10));
    var hi := a.Max(lambda(p) => p);
    Console.WriteLine(hi.X);
  end Main;
end Program;
