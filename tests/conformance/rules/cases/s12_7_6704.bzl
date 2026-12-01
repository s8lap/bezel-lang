//! case: s12_7_6704
//! doc: spec
//! section: 12.7
//! title: the chain decides by the substitution that reaches the as-operand, not by the first parameter
//! rule: `as` against a reference target is rejected at the instantiation site whatever the answer, since
//!   a true answer would be the implicit box
//! cites: 12.7, 3.6
//! expect: reject
//! diagnostic: as
//! issue: 9979
//! notes: §3.6 rule 2: a requirement carried by a generic body's use of its type parameter is decided at
//!   the instantiations the declaration's own instantiations form, through any chain of such
//!   declarations. G is called at B, the second parameter, so F<Circle, int> reaches G<int>, an int
//!   operand tested against an interface. Accepting twin: the next case swaps the arguments.
//!   Harvested from the #9979 review (rev-c13m15, probe r11).
module Conf;

public interface IShape
  method Area(): int;
end IShape;

public class Circle: IShape
  public method Area(): int
    return 42;
  end Area;
end Circle;

public class Program
  public static method G<T>(v: T): int
    if (v as IShape) <> null then return 1; end;
    return 0;
  end G;
  public static method F<A, B>(a: A, b: B): int
    return G<B>(b);
  end F;
  public static method Main()
    Console.WriteLine(F<Circle, int>(new Circle(), 1));
  end Main;
end Program;
