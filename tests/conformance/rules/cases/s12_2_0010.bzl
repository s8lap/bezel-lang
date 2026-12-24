//! case: s12_2_0010
//! doc: spec
//! section: 12.2
//! title: a class outside the nesting of its base is not blocked by a private method
//! rule: Everywhere else it never blocks
//! cites: 12.2
//! expect: run
//! output: 1
//!   2
module Conf;

public class Base
  private method F(): int => 1;

  public method Use(): int => this.F();
end Base;

public class Derived: Base
  public method F(): int => 2;
end Derived;

public class Program
  public static method Main()
    using var d := new Derived();
    Console.WriteLine(d.Use());
    Console.WriteLine(d.F());
  end Main;
end Program;
