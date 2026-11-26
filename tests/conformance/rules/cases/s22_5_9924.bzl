//! case: s22_5_9924
//! doc: spec
//! section: 22.5
//! title: an enum constant is an admitted default while the body reads an instance field
//! rule: be a literal, constant, or `default(T)`
//! cites: 22.5, 10.1
//! expect: run
//! stdout: 7
//! notes: Harvested from the #9488 review (r43-rev-m210-9488, probe a06). The default is the enum constant
//!   Green, so the body returns this.X = 7.
module Conf;

public enum Color
  Red, Green;
end Color;

public class K
  public X: int := 7;
  public method M(c: Color := Color.Green): int
    if c = Color.Green then return this.X; end if;
    return 0;
  end M;
end K;

public class Program
  public static method Main(): int
    var k := new K();
    Console.WriteLine(k.M());
    return 0;
  end Main;
end Program;
