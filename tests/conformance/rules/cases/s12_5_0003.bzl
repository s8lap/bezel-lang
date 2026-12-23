//! case: s12_5_0003
//! doc: spec
//! section: 12.5
//! title: an abstract `readonly` property is overridden by an expression body
//! rule: `public abstract readonly property Name: string;` has only a `get`.
//! cites: 12.5
//! expect: run
//! output: A circle
module Conf;

public abstract class Shape
  public abstract readonly property Name: string;

  public method Describe(): string => $"A {Name}";
end Shape;

public class Circle: Shape
  public override property Name: string => "circle";
end Circle;

public class Program
  public static method Main()
    var s: Shape := new Circle();
    Console.WriteLine(s.Describe());
  end Main;
end Program;
