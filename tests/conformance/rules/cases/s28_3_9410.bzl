//! case: s28_3_9410
//! doc: spec
//! section: 28.3
//! title: a lambda with its own `ref` int parameter, called with a local, increments it
//! rule: Mutation of captured **plain** (borrowed- or value-state) locals is unaffected
//! cites: 28.3, 22.3
//! expect: run
//! output: 2
//! notes: Harvested from the #9877 review (r43-rev-c288-9877, probe u09). x is the lambda's own `ref`
//!   parameter, so nothing is captured. Green on staging (fix #9877).
module Conf;
public class Program
  public static method Main(): int
    var f := lambda(ref x: int) => do x := x + 1; end;
    var k := 1;
    f(ref k);
    Console.WriteLine(k);
    return 0;
  end Main;
end Program;
