//! case: s27_6_9961
//! doc: spec
//! section: 27.6
//! title: `bn?.M` over virtual overloads selects by target and the call reaches the override
//! rule: When the named method (or property) is overloaded, the reference is resolved using the
//!   **target function type** at the use site.
//! cites: 27.6, 7.5
//! expect: run
//! output: 6
//!   200
//! notes: Harvested from the #9614 review (r43-rev-m255-9614, e_override). The reference stands for the
//!   lambda that calls `bn.M(...)`: the `(int) -> int` target selects M(int), 1 + 5 = 6; the `(string)
//!   -> int` target selects M(string), which Dx overrides, so the call on the Dx instance returns 200.
module Conf;

public class Bx
  public constructor() end constructor;
  public virtual method M(i: int): int => i + 5;
  public virtual method M(s: string): int => 100;
end Bx;

public class Dx: Bx
  public constructor() end constructor;
  public override method M(s: string): int => 200;
end Dx;

public class Program
  public static method Main(): int
    using var d := new Dx();
    var bn: Bx? := d;
    var q: ((int) -> int)? := bn?.M;
    var g := q!;
    Console.WriteLine(g(1));
    var q2: ((string) -> int)? := bn?.M;
    var g2 := q2!;
    Console.WriteLine(g2("a"));
    return 0;
  end Main;
end Program;
