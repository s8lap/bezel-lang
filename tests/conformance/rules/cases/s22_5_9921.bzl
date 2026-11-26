//! case: s22_5_9921
//! doc: spec
//! section: 22.5
//! title: a default may read an earlier parameter while the body reads an instance field
//! rule: read other parameters appearing earlier in the same parameter list (e.g. `M(a: int, b: int := a +
//!   1)` is permitted; later-parameter forward references are not)
//! cites: 22.5
//! expect: run
//! stdout: 10
//! notes: Harvested from the #9488 review (r43-rev-m210-9488, probe a02). a = 1, b = 2, c = 0, this.X = 7: 10.
//!   The body may use `this`; only the default expression may not (22.5).
module Conf;

public class K
  public X: int := 7;
  public method M(a: int, b: int := a + 1, c: int := default(int)): int => a + b + c + this.X;
end K;

public class Program
  public static method Main(): int
    var k := new K();
    Console.WriteLine(k.M(1));
    return 0;
  end Main;
end Program;
