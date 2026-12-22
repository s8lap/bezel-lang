//! case: s22_3_9011
//! doc: spec
//! section: 22.3
//! title: a lambda literal called directly takes a ref argument
//! rule: The caller writes `ref` at the call site.
//! cites: 22.3, 27.3
//! expect: run
//! output: 8
//!   8
//! issue: 10889
//! notes: Harvested from the rv-9984 review (probe k02).
module Conf;
public class Program
  public static method Main(): int
    var a := 7;
    Console.WriteLine((lambda(ref x: int) => do x := x + 1; return x; end)(ref a));
    Console.WriteLine(a);
    return 0;
  end Main;
end Program;
