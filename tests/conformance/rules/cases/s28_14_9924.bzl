//! case: s28_14_9924
//! doc: spec
//! section: 28.14
//! title: a mixed conditional over a call-bounded parameter bound inside a try block is invoked or abandoned
//! rule: Within the callee the callback may be invoked, bound to locals, and passed on as an argument to
//!   another call-bounded parameter
//! cites: 28.9, 31.2
//! expect: run
//! stdout: 4200
//! notes: Harvested from the #9478 review (r43-rev-m200-9478, probe p10). Even i throws after the bind and the
//!   handler calls g(2) = 14; odd i invokes f(4) = 28; 100 x 14 + 100 x 28 = 4200.
module Conf;

public class Program
  static method P(i: int): int => i;
  static method Run(g: (int) -> int, i: int): int
    var c := i < 0;
    var r := 0;
    try
      var f := (if c then P else g);
      if i mod 2 = 0 then throw new Exception("x"); end if;
      r := f(4);
    catch
      Exception => do r := g(2); end,
    end try;
    return r;
  end Run;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var g := lambda(x: int) => x * 7;
      t := t + Program.Run(g, i);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
