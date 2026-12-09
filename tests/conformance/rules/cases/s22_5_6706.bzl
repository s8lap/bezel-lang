//! case: s22_5_6706
//! doc: spec
//! section: 22.5
//! title: a nested class primary-constructor default may read an earlier
//!   parameter
//! rule: read other parameters appearing earlier in the same parameter list
//! cites: 22.5, 22.10
//! expect: run
//! output: 4
//! notes: Harvested from the rev-m32 review (#10470).
module Conf;
public class Outer
  public class Inner(x: int, z: int := x)
    public method Z(): int
      return z;
    end Z;
  end Inner;
end Outer;
public class Program
  public static method Main(): int
    var i := new Outer.Inner(4);
    Console.WriteLine(i.Z());
    return 0;
  end Main;
end Program;
