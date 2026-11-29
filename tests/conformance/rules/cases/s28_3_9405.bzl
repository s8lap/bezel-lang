//! case: s28_3_9405
//! doc: spec
//! section: 28.3
//! title: a lambda that writes `out` and `ref` into captured int locals is admitted
//! rule: Mutation of captured **plain** (borrowed- or value-state) locals is unaffected
//! cites: 28.3, 27.5
//! expect: run
//! output: 7
//!   2
//! notes: Harvested from the #9877 review (r43-rev-c288-9877, probe t02). n and m are int locals,
//!   which are value-state. The compound rule rejects only a captured OWNED binding; this write
//!   is not to one. Green on staging (fix #9877).
module Conf;
public class Program
  public static method FillI(out x: int)
    x := 7;
  end FillI;
  public static method Inc(ref x: int)
    x := x + 1;
  end Inc;
  public static method Main(): int
    var n := 0;
    var f := lambda() => do FillI(out n); end;
    f();
    Console.WriteLine(n);
    var m := 1;
    var g := lambda() => do Inc(ref m); end;
    g();
    Console.WriteLine(m);
    return 0;
  end Main;
end Program;
