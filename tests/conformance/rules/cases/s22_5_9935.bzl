//! case: s22_5_9935
//! doc: spec
//! section: 22.5
//! title: an extension call that leaves the required parameter unbound is rejected
//! rule: **Every parameter that declares no default must be bound**, positionally or by name
//! cites: 22.5, 26.5, 22.6
//! expect: reject
//! diagnostic: takes 0 argument
//! notes: Harvested from the #9519 review (r43-rev-m216-9519-ff, probe a05; rejecting twin of
//!   s22_5_9934). The extension method M requires a, and the call k.M() binds nothing to it, so no
//!   candidate is applicable and the call is a compile error. Only the call is wrong: the declaration
//!   is the one s22_5_9934 accepts.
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
    Console.WriteLine(k.M());
  end Main;
end Program;
