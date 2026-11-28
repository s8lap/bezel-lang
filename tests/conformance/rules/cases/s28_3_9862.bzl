//! case: s28_3_9862
//! doc: spec
//! section: 28.3
//! title: the same rejection holds when the owning literal is a constructor argument
//! rule: A borrow of the consumed binding passed as an argument or operand evaluated before a consuming argument of the same call
//! cites: 28.3.1, 28.3, 22.5
//! expect: reject
//! diagnostic: closure captures
//! notes: Harvested from the #9687 (r43-rev-c178-9687) review (probes r01, r06, r08, r16, c06,
//!   b02, a01, a04, a06, a11). The closure argument is formed first and is live for the
//!   whole call (K5.5, 6921); the unmarked owning literal consumes the captured owned
//!   binding in the same statement (K3.1, 6794: the declared owning-collection slot
//!   announces, marker-free), and the callee invokes the closure after taking the array.
//!   The single error ground is that capture; the admitting twin s28_3_9870 has the same
//!   shape with a fresh element. Measured on the parent of the #9687 fix: this row is red
//!   there (the base accepts the program (compiles with exit 0)) and green on the tip.
module Conf;
import System;

public class Holder
  public owned items: OwningArray<Pt>;
  public n: int;
  public constructor(f: () -> int, owned xs: OwningArray<Pt>) this.items := xs; this.n := f(); end constructor;
end Holder;
public class Pt
  public v: int;
  public constructor(v: int) this.v := v; end constructor;
end Pt;
public class Program

  public static method Main(): int
    var p := new Pt(8);
    var h := new Holder(lambda() => p.v, [p]);
    Console.WriteLine(h.n);
    return 0;
  end Main;
end Program;
