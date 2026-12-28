//! case: s15_4_7994
//! doc: spec
//! section: 15.4
//! title: UnionWith from a call that returns a set of an interface type is rejected
//! rule: A fresh borrowing-family temporary that may own its elements as nodes of a literal is
//!   such an argument too, and so is a query that holds one
//! cites: 15.4, 41.1
//! expect: reject
//! diagnostic: temporary
//! issue: 11624
module Conf;

public interface IShape
  method Area(): int;
end IShape;

public class Square: IShape
  private _side: int;

  public constructor(side: int)
    _side := side;
  end constructor;

  public method Area(): int => _side * _side;
end Square;

public class Program
  static method Shapes(): owned Set<IShape> => [new Square(2)];

  public static method Main()
    using var all := new Set<IShape>();
    all.UnionWith(Shapes());
    Console.WriteLine(all.Count);
  end Main;
end Program;
