//! case: s39_2_6402
//! doc: spec
//! section: 39.2
//! title: a location that a call replaced no longer borrows the old value
//! rule: Unborrowed reassignment stays legal
//! cites: 39.2, 39.1
//! expect: run
//! output: 7
//!   7
module Conf;

public class C
  public N: int;
  public constructor(n: int) N := n; end constructor;
end C;

public class Program
  static method Out(out r: C?, x: C)
    r := x;
  end Out;

  public static method Main()
    using var kept := new C(7);
    var old := new C(1);
    var c: C? := old;
    Out(out c, kept);
    old := new C(2);
    Console.WriteLine(c!.N);
    for var i in 0..<1 do
      c := old;
      Out(out c, kept);
      old := new C(3);
      Console.WriteLine(c!.N);
    end;
  end Main;
end Program;
