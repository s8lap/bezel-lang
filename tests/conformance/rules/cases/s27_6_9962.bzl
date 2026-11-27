//! case: s27_6_9962
//! doc: spec
//! section: 27.6
//! title: `wn?.Inner?.M` chain selects the overload by target at each use
//! rule: When the named method (or property) is overloaded, the reference is resolved using the
//!   **target function type** at the use site.
//! cites: 27.6, 7.5
//! expect: run
//! output: 100
//!   6
//! notes: Harvested from the #9614 review (r43-rev-m255-9614, h_chain). Neither segment of the chain is
//!   null, so the chain ends in the method reference (7.5); the `(string) -> int` target selects
//!   M(string), which returns 100, and the `(int) -> int` target selects M(int), 1 + 5 = 6.
module Conf;

public class Hx
  public method M(i: int): int => i + 5;
  public method M(s: string): int => 100;
  public constructor() end constructor;
end Hx;

public class Wr
  public owned Inner: Hx?;
  public constructor() end constructor;
end Wr;

public class Program
  public static method Main(): int
    using var w := new Wr();
    w.Inner := new Hx();
    var wn: Wr? := w;
    var q2: ((string) -> int)? := wn?.Inner?.M;
    var g2 := q2!;
    Console.WriteLine(g2("a"));
    var q: ((int) -> int)? := wn?.Inner?.M;
    var g := q!;
    Console.WriteLine(g(1));
    return 0;
  end Main;
end Program;
