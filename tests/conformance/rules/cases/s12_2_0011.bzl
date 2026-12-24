//! case: s12_2_0011
//! doc: spec
//! section: 12.2
//! title: a class nested beside its base is not blocked by a private field of the base
//! rule: Everywhere else it never blocks
//! cites: 12.2, 11.6
//! expect: run
//! output: 1
//!   2
module Conf;

public class Outer
  public class A
    private _n: int := 1;

    public method GetA(): int => _n;
  end A;

  public class B: Outer.A
    private _n: int := 2;

    public method GetB(): int => _n;
  end B;
end Outer;

public class Program
  public static method Main()
    using var b := new Outer.B();
    Console.WriteLine(b.GetA());
    Console.WriteLine(b.GetB());
  end Main;
end Program;
