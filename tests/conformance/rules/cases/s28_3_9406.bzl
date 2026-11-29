//! case: s28_3_9406
//! doc: spec
//! section: 28.3
//! title: a lambda that writes `out` into a captured record local is admitted
//! rule: Mutation of captured **plain** (borrowed- or value-state) locals is unaffected
//! cites: 28.3, 27.5
//! expect: run
//! output: 4
//! notes: Harvested from the #9877 review (r43-rev-c288-9877, probe t03). r is a record local, which
//!   is value-state. The compound rule rejects only a captured OWNED binding; this write is not
//!   to one. Green on staging (fix #9877).
module Conf;
public record R(a: int);
public class Program
  public static method FillR(out x: R)
    x := new R(4);
  end FillR;
  public static method Main(): int
    var r := new R(1);
    var f := lambda() => do FillR(out r); end;
    f();
    Console.WriteLine(r.a);
    return 0;
  end Main;
end Program;
