//! case: s12_3_0003
//! doc: spec
//! section: 12.3
//! title: a `base` access to an abstract property is rejected
//! rule: A `base` access to an `abstract` member is a compile error, because there is no
//!   implementation to run.
//! cites: 12.3, 12.5
//! expect: reject
//! diagnostic: abstract
module Conf;

public abstract class Shape
  public abstract readonly property Sides: int;
end Shape;

public class Triangle: Shape
  public override property Sides: int => base.Sides + 3;
end Triangle;

public class Program
  public static method Main()
    var s: Shape := new Triangle();
    Console.WriteLine(s.Sides);
  end Main;
end Program;
