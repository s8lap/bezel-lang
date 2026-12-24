//! case: s12_2_0009
//! doc: spec
//! section: 12.2
//! title: a class deriving from a type nested in it overrides its private virtual method
//! rule: a `private` virtual member can be overridden only where §11.6 makes it visible
//! cites: 12.1, 12.2, 11.6
//! expect: run
//! output: 2
module Conf;

public class Outer: Outer.Inner
  public class Inner
    private virtual method F(): int => 1;

    public method Use(): int => this.F();
  end Inner;

  private override method F(): int => 2;
end Outer;

public class Program
  public static method Main()
    using var o := new Outer();
    Console.WriteLine(o.Use());
  end Main;
end Program;
