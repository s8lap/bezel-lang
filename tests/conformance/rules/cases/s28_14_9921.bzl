//! case: s28_14_9921
//! doc: spec
//! section: 28.14
//! title: a mixed conditional over a call-bounded parameter, bound to a local, goes to another such parameter
//! rule: Within the callee the callback may be invoked, bound to locals, and passed on as an argument to
//!   another call-bounded parameter
//! cites: 28.9, 28.3
//! expect: run
//! stdout: 7000
//! notes: Harvested from the #9478 review (r43-rev-m200-9478, probe p03). f is g (c is false) and is forwarded
//!   to Sink: h(5) = 35; 200 x 35 = 7000.
module Conf;

public class Program
  static method P(i: int): int => i;
  static method Sink(h: (int) -> int): int => h(5);
  static method Run(g: (int) -> int, i: int): int
    var c := i < 0;
    var f := (if c then P else g);
    return Program.Sink(f);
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
