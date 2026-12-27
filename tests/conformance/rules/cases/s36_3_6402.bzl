//! case: s36_3_6402
//! doc: spec
//! section: 36.3
//! title: an Object local that owns its value refuses a plain parameter
//! rule: an owned-state LHS requires an owned RHS
//! cites: 36.3
//! expect: reject
//! diagnostic: owned
module Conf;

public class Cell
  public V: int;
  public constructor(v: int) V := v; end constructor;
  destructor V := -99; end destructor;
end Cell;

public class Program
  static method Keep(given: Object)
    var held: Object := new Cell(1);
    held := given;
  end Keep;

  public static method Main()
    using var c := new Cell(2);
    Keep(c);
    Console.WriteLine(c.V);
  end Main;
end Program;
