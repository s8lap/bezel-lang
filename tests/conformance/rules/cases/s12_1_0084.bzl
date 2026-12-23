//! case: s12_1_0084
//! doc: spec
//! section: 12.1
//! title: an override that adds a setter to a read-only property is rejected
//! rule: An override of a property or an indexer declares the accessors of the overridden
//!   member, and no others: `get` where the overridden member has a `get`, and `set` where it
//!   has a `set`.
//! cites: 12.1
//! expect: reject
//! diagnostic: accessor
module Conf;

public abstract class Shape
  public abstract readonly property Sides: int;
end Shape;

public class Polygon: Shape
  private _sides: int := 3;

  public override property Sides: int
    get => _sides;
    set => _sides := value;
  end Sides;
end Polygon;

public class Program
  public static method Main()
    var p: Shape := new Polygon();
    Console.WriteLine(p.Sides);
  end Main;
end Program;
