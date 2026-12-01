//! case: s12_7_6705
//! doc: spec
//! section: 12.7
//! title: the swapped substitution reaches the as-operand as a reference and is admitted
//! rule: A test in which a **type parameter** stands on either side — a carrier `v: T` or `v: T?`, or a
//!   target `T` — is decided **per instantiation**
//! cites: 12.7, 3.6
//! expect: run
//! output: 1
//! issue: 9979
//! notes: Accepting twin of the previous case: F<int, Circle> reaches G<Circle>, a reference operand, so
//!   the answer is 1. Harvested from the #9979 review (rev-c13m15, probe a11).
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
    Console.WriteLine(F<int, Circle>(1, new Circle()));
  end Main;
end Program;
