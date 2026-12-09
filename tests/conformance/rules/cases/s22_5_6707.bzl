//! case: s22_5_6707
//! doc: spec
//! section: 22.5
//! title: a nested class primary-constructor default may name a constant of
//!   the nested class
//! rule: be a literal, constant, or `default(T)`;
//! cites: 22.5, 22.10
//! expect: run
//! output: 9
//! notes: Harvested from the rev-m32 review (#10470).
module Conf;
public class Outer
  public class Inner(x: int, z: int := K)
    public const K: int := 9;
    public method Z(): int
      return z;
    end Z;
  end Inner;
end Outer;
public class Program
  public static method Main(): int
    var i := new Outer.Inner(1);
    Console.WriteLine(i.Z());
    return 0;
  end Main;
end Program;
