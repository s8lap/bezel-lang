//! case: s12_5_0004
//! doc: spec
//! section: 12.5
//! title: a short-form abstract property has a setter that a store through the base type reaches
//! rule: `public abstract property Name: string;` has a `get` and a `set`
//! cites: 12.5
//! expect: run
//! output: circle*
//! issue: 11266
module Conf;

public abstract class Shape
  public abstract property Name: string;
end Shape;

public class Labeled: Shape
  private _name: string := "none";

  public override property Name: string
    get => _name;
    set => _name := value + "*";
  end Name;
end Labeled;

public class Program
  public static method Main()
    var s: Shape := new Labeled();
    s.Name := "circle";
    Console.WriteLine(s.Name);
  end Main;
end Program;
