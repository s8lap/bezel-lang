//! case: s22_3_9008
//! doc: spec
//! section: 22.3
//! title: a null-conditional call passes a ref argument to the function value
//! rule: The caller writes `ref` at the call site.
//! cites: 22.3, 27.7
//! expect: run
//! output: 8
//! issue: 10875
//! notes: Harvested from the rv-9984 review (probe c05).
module Conf;
public class Program
  public static method Main(): int
    var g: ((ref int) -> int)? := lambda(ref x: int) => do x := x + 1; return x; end;
    var a := 7;
    var r := g?(ref a);
    Console.WriteLine($"{a}");
    return 0;
  end Main;
end Program;
