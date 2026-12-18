//! case: s22_10_0029
//! doc: spec
//! section: 22.10
//! title: a captured [2]int? primary-constructor parameter built from a literal keeps its value and
//!   its null
//! rule: A primary-constructor parameter is captured as a compiler-generated private field if and only if
//!   it is referenced in a body position
//! cites: 22.10, 15.1, 7.2, 15.4
//! expect: run
//! stdout: n=10
//! notes: Harvested from rev-m48 (#10739): the literal argument at a nullable-element inline array.
module Conf;

public class C(a: [2]int?)
  public method S(): int
    return (a[0] ?? 0) + (a[1] ?? 7);
  end S;
end C;

public class Program
  public static method Main(): int
    var c := new C([3, null]);
    Console.WriteLine($"n={c.S()}");
    return 0;
  end Main;
end Program;
