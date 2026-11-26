//! case: s12_9_9902
//! doc: spec
//! section: 12.9
//! title: Concat accepts an Array<Circle> argument on an Array<IShape> receiver (covariant element)
//! rule: Reference-typed T admits the full covariant chain
//! cites: 12.9, 5, 26.5
//! expect: run
//! stdout: 2
//! notes: Accepting twin of s12_9_9901 (receiver and argument swapped). Array<Circle> is an IEnumerable<Circle>,
//!   which converts to IEnumerable<IShape> because Circle converts to IShape (a reference conversion, 5.1).
//!   Harvested from the #9451 review (b01_iface_elem). Trace: one element on each side, so the concatenation
//!   has 2.
module Conf;

public interface IShape
  method Area(): int;
end IShape;

public class Circle: IShape
  public method Area(): int
    return 1;
  end Area;
end Circle;

public class Program
  public static method Main()
    var c := new Circle();
    var a := new Array<IShape>();
    a.Add(c);
    var b := new Array<Circle>();
    b.Add(c);
    Console.WriteLine(a.Concat(b).Count());
  end Main;
end Program;
