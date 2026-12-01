//! case: s12_7_6702
//! doc: spec
//! section: 12.7
//! title: an as-operand of type T is rejected at a value substitution reached through a call chain
//! rule: `as` against a reference target is rejected at the instantiation site whatever the answer, since
//!   a true answer would be the implicit box
//! cites: 12.7, 3.6
//! expect: reject
//! diagnostic: as
//! issue: 9979
//! notes: §3.6 rule 2: a requirement carried by a generic body's use of its type parameter is decided at
//!   the instantiations the declaration's own instantiations form, through any chain of such
//!   declarations. F<Pt> forms G<Pt>, where the operand v is a record, so `v as IShape` is the
//!   implicit box. Accepting twin: the next case at Circle. Harvested from the #9979 review
//!   (rev-c13m15, probe r06).
module Conf;

public interface IShape
  method Area(): int;
end IShape;

public class Circle: IShape
  public method Area(): int
    return 42;
  end Area;
end Circle;

public record Pt(X: int);

public class Program
  public static method G<T>(v: T): int
    if (v as IShape) <> null then return 1; end;
    return 0;
  end G;
  public static method F<T>(v: T): int
    return G<T>(v);
  end F;
  public static method Main()
    Console.WriteLine(F<Pt>(new Pt(1)));
  end Main;
end Program;
