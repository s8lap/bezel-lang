//! case: s22_5_9934
//! doc: spec
//! section: 22.5
//! title: an extension method with a required and a defaulted parameter is found with the default
//!   omitted
//! rule: **Every parameter that declares no default must be bound**, positionally or by name
//! cites: 22.5, 26.5, 22.6
//! expect: run
//! output: 12
//!   17
//!   37
//! notes: Harvested from the #9519 review (r43-rev-m216-9519-ff, probe a04; accepting twin of
//!   s22_5_9935). M requires a and defaults b to 2; the call k.M(1) binds a positionally and takes the
//!   default for b, so it is found by arity (12), k.M(1, 7) binds both (17), and the named form with
//!   the arguments reversed binds both (37).
module Conf;

public class K
  public V: int := 3;
end K;

extension K
  public method M(a: int, b: int := 2): int => a * 10 + b;
end;

public class Program
  public static method Main()
    var k := new K();
    Console.WriteLine(k.M(1));
    Console.WriteLine(k.M(1, 7));
    Console.WriteLine(k.M(b := 7, a := 3));
  end Main;
end Program;
