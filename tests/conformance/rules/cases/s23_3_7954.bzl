//! case: s23_3_7954
//! doc: spec
//! section: 23.3
//! title: a property with generated storage may restrict one accessor
//! rule: `public property P: int private set;`, which restricts one accessor and is not an
//!   accessor body
//! cites: 23.3, 23.1
//! expect: run
//! output: 2
//! issue: 11434
module Conf;

public class Meter
  public property Value: int private set;

  public method Up() => Value := Value + 2;
end Meter;

public class Program
  public static method Main()
    using var m := new Meter();
    m.Up();
    Console.WriteLine(m.Value);
  end Main;
end Program;
