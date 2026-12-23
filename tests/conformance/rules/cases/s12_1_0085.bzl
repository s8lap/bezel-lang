//! case: s12_1_0085
//! doc: spec
//! section: 12.1
//! title: a get-only override of a short-form abstract property without `readonly` is rejected
//! rule: The rule reads the nearest overridden declaration, and holds for an override of an
//!   `abstract` member too.
//! cites: 12.1, 12.5
//! expect: reject
//! diagnostic: accessor
//! issue: 11266
//! notes: The compiler reads the short abstract form as get-only and drops the store through
//!   the base type.
module Conf;

public abstract class Shape
  public abstract property Sides: int;
end Shape;

public class Triangle: Shape
  public override property Sides: int => 3;
end Triangle;

public class Program
  public static method Main()
    var s: Shape := new Triangle();
    s.Sides := 5;
  end Main;
end Program;
