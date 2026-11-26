//! case: s12_9_9901
//! doc: spec
//! section: 12.9
//! title: Concat refuses an Array<IShape> argument on an Array<Circle> receiver
//! rule: under `out`, `I<S>` converts to `I<T>` when `S` so converts to `T`
//! cites: 12.9, 5.1, 26.5
//! expect: reject
//! diagnostic: the argument to `Concat` has element type
//! notes: Harvested from the #9451 review (r43-rev-m176-9451, b02_iface_rev_reject). T is fixed to Circle by the
//!   receiver (26.5, extension-block-level parameters are inferred from the receiver first). The argument is
//!   an IEnumerable<IShape>; under `out` it converts to IEnumerable<Circle> only when IShape converts to
//!   Circle, and a supertype does not convert to its subtype (5.1). Accepting twin: s12_9_9902 (the receiver
//!   and argument swapped).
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
    var a := new Array<Circle>();
    var b := new Array<IShape>();
    Console.WriteLine(a.Concat(b).Count());
  end Main;
end Program;
