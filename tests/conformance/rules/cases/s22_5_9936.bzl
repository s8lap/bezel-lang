//! case: s22_5_9936
//! doc: spec
//! section: 22.5
//! title: an extension call with more arguments than the method has parameters is rejected
//! rule: Each supplied argument binds exactly one parameter
//! cites: 22.5, 26.5, 22.6
//! expect: reject
//! diagnostic: takes 2 argument
//! notes: Harvested from the #9519 review (r43-rev-m216-9519-ff, probe a06). M has one defaulted
//!   parameter and the call supplies two arguments, so the second binds no parameter and no candidate
//!   is applicable. The declaration is legal (s22_5_9933 calls the same shape); only the call is
//!   rejected.
module Conf;

public class K
  public V: int := 3;
end K;

extension K
  public method M(a: int := 0): int => a;
end;

public class Program
  public static method Main()
    var k := new K();
    Console.WriteLine(k.M(1, 2));
  end Main;
end Program;
