//! case: l5_9974
//! doc: stdlib
//! section: 5
//! title: Max(selector) projecting an int field of the same comparison-less record is accepted
//! rule: public method Max<U>(selector: (T) -> U): U where U: IComparable<U>;
//! cites: 5, 14.2
//! expect: run
//! output: 30
//! issue: 9367
//! notes: The admitting twin of l2_8_9962/l2_8_9963: the same record, the projection is int, which
//!   conforms to IComparable<int>.
module Conf;

public record Pt(X: int, Y: int);

public class Program
  public static method Main()
    var a := new Array<Pt>();
    a.Add(new Pt(1, 30));
    a.Add(new Pt(2, 10));
    var hi := a.Max(lambda(p) => p.Y);
    Console.WriteLine(hi);
  end Main;
end Program;
