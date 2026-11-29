//! case: s28_3_9407
//! doc: spec
//! section: 28.3
//! title: a lambda that writes `out` into a captured string local is admitted
//! rule: Mutation of captured **plain** (borrowed- or value-state) locals is unaffected
//! cites: 28.3, 27.5, 28.9
//! expect: run
//! output: hi
//! notes: Harvested from the #9877 review (r43-rev-c288-9877, probe t10). s is a string local, which
//!   is runtime-managed (28.9) and carries no ownership classification. The compound rule rejects
//!   only a captured OWNED binding; this write is not to one. Green on staging (fix #9877).
module Conf;
public class Program
  public static method Fill2(out s: string)
    s := "hi";
  end Fill2;
  public static method Main(): int
    var s := "";
    var f := lambda() => do Fill2(out s); end;
    f();
    Console.WriteLine(s);
    return 0;
  end Main;
end Program;
