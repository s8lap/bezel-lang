//! case: s22_10_0028
//! doc: spec
//! section: 22.10
//! title: a captured inline-array primary-constructor parameter holds its own copy of the argument
//! rule: A primary-constructor parameter is captured as a compiler-generated private field if and only if
//!   it is referenced in a body position
//! cites: 22.10, 15.1
//! expect: run
//! stdout: n=11
//! notes: Harvested from rev-m48 (#10739): the variable-argument arm; inline arrays are value types (15.1)
//!   so the captured field is a copy, unaffected by later writes to the caller's array.
module Conf;

public class C(a: [2]int)
  public method S(): int
    return a[0] * 10 + a[1];
  end S;
end C;

public class Program
  public static method Main(): int
    var xs: [2]int := [1, 1];
    var c := new C(xs);
    xs[0] := 1000;
    xs[1] := 5;
    Console.WriteLine($"n={c.S()}");
    return 0;
  end Main;
end Program;
