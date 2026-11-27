//! case: s22_3_9796
//! doc: spec
//! section: 22.3
//! title: a function-typed out formal left unassigned on one return path is rejected
//! rule: The callee must assign every `out` parameter on every **normal-completion (return) path**
//! cites: 22.3, 7.9
//! expect: reject
//! diagnostic: not definitely assigned
//! notes: Harvested from the #9551 review (r43-rev-c159-9551, probe q7). Never assigns x only when c
//!   is true. The call site is legal (`out var f` is assigned when the call returns normally), so
//!   the only error ground is the callee's missing assignment. Accepting twin: s22_3_9793 (Paths
//!   assigns on both branches).
module Conf;

public class Hold
  public F: () -> int;

  public constructor(n: int)
    this.F := lambda() => n;
  end constructor;
end Hold;

public class Program
  public static method Never(out x: () -> int, c: bool)
    if c then
      x := lambda() => 1;
    end if;
  end Never;

  public static method Main(): int
    Program.Never(out var f, true);
    Console.WriteLine(f());
    return 0;
  end Main;
end Program;
