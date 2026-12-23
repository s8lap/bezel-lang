//! case: s12_1_0086
//! doc: spec
//! section: 12.1
//! title: a get-only override of a short-form abstract indexer without `readonly` is rejected
//! rule: The rule reads the nearest overridden declaration, and holds for an override of an
//!   `abstract` member too.
//! cites: 12.1, 12.5
//! expect: reject
//! diagnostic: accessor
//! issue: 11266
module Conf;

public abstract class Row
  public abstract property [i: int]: int;
end Row;

public class Squares: Row
  public override property [i: int]: int => i * i;
end Squares;

public class Program
  public static method Main()
    var r: Row := new Squares();
    r[2] := 5;
  end Main;
end Program;
