//! case: s22_5_9923
//! doc: spec
//! section: 22.5
//! title: a default in a generic class that names no instance state is admitted
//! rule: be a literal, constant, or `default(T)`
//! cites: 22.5
//! expect: run
//! stdout: 10
//! notes: Harvested from the #9488 review (r43-rev-m210-9488, probe a07). 3 + 7 = 10. Accepting twin of
//!   s22_5_9926.
module Conf;

public class Box<T>
  public V: int := 7;
  public method M(a: int := 3): int => a + this.V;
end Box;

public class Program
  public static method Main(): int
    var k := new Box<int>();
    Console.WriteLine(k.M());
    return 0;
  end Main;
end Program;
