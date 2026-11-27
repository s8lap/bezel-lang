//! case: s27_6_9960
//! doc: spec
//! section: 27.6
//! title: `hn?.M` over arity overloads selects the overload the target function type names
//! rule: When the named method (or property) is overloaded, the reference is resolved using the
//!   **target function type** at the use site.
//! cites: 27.6, 7.5
//! expect: run
//! output: 1003
//!   6
//! notes: Harvested from the #9614 review (r43-rev-m255-9614, n_arity). `hn?.M` over Hx with M(i) and
//!   M(i, j): the target `((int, int) -> int)?` names the two-parameter overload, so g(1, 2) is 1 + 2 +
//!   1000 = 1003, and the target `((int) -> int)?` names the one-parameter overload, so g2(1) is 1 + 5
//!   = 6. `x?.M` performs the access `x.M` when x is non-null (7.5), and the dot spelling resolves by
//!   the target (27.6).
module Conf;

public class Hx
  public method M(i: int): int => i + 5;
  public method M(i: int, j: int): int => i + j + 1000;
  public constructor() end constructor;
end Hx;

public class Program
  public static method Main(): int
    using var h := new Hx();
    var hn: Hx? := h;
    var q: ((int, int) -> int)? := hn?.M;
    var g := q!;
    Console.WriteLine(g(1, 2));
    var q2: ((int) -> int)? := hn?.M;
    var g2 := q2!;
    Console.WriteLine(g2(1));
    return 0;
  end Main;
end Program;
