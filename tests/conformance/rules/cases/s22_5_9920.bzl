//! case: s22_5_9920
//! doc: spec
//! section: 22.5
//! title: a default may read static state, a constant and a static method of its own class
//! rule: read other static state (with the usual static-initialization rules)
//! cites: 22.5, 22.12
//! expect: run
//! stdout: 25
//! notes: Harvested from the #9488 review (r43-rev-m210-9488, probe a01). 5 + 9 + 11 = 25. Defaults reading
//!   static state are the permitted list; the mutable static draws only a declaration-site warning
//!   (22.12).
module Conf;

public class K
  public static S: int := 5;
  public const Q: int := 9;
  public static method SM(): int => 11;
  public method M(a: int := K.S, b: int := K.Q, c: int := K.SM()): int => a + b + c;
end K;

public class Program
  public static method Main(): int
    var k := new K();
    Console.WriteLine(k.M());
    return 0;
  end Main;
end Program;
