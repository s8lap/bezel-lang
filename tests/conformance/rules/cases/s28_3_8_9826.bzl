//! case: s28_3_8_9826
//! doc: spec
//! section: 28.3.8
//! title: a capture-bearing function value narrowed to Object and passed at an argument position is rejected
//! rule: "the `as` itself is the set-erasing position, judged at the conversion whatever then holds its result" (§28.3.8,
//!   v0.361) — *Set-erasing positions* clause 1; the bullet's verdict reads "At every set-erasing position a function value
//!   with a non-empty source set is rejected, and a capture-free one is admitted" (§28.3.8, v0.361).
//! cites: 28.3.8, 28.3, 12.7, 17.4
//! expect: reject
//! diagnostic: set-erasing
//! issue: 8772
//! notes: Harvested from the #8772 harvest-pair review (r46-rev-harvest-h3b), carried forward by the coordinator.
//!   The `as Object` route AT AN ARGUMENT POSITION: the corpus covers the PROPERTY position (s28_3_8_9820, the
//!   capture-bearing `as Object` stored in a property) and the capture-free twin (s28_3_8_9825), but the argument
//!   position had no row. The compiler ADMITS this program today — the `as` route is invisible to the set-erasing
//!   predicate (open issue #8772) — so the row records the spec's verdict and the divergence. The accepting twin
//!   IS s28_3_8_9827.
module Conf;
// trace: §28.3.8's *Set-erasing positions* bullet states the rule this row is about: "At every set-erasing position a
// function value with a non-empty source set is rejected, and a capture-free one is admitted" (§28.3.8, v0.361). Its
// clause 1 names the route this program takes: a function value reaches a set-erasing position by an `as` whose target
// is `Object`, nullable or not, and there "the `as` itself is the set-erasing position, judged at the conversion whatever
// then holds its result" (§28.3.8, v0.361) — the conversion is judged at whatever value then holds its result, so the
// position the result lands in does not matter. The value converted here is the lambda literal `lambda() => d.Val()`,
// whose provenance is clause 1 — a captured owned local contributes its enclosing scope, so the source set is non-empty —
// and the `as Object` in this program IS the set-erasing position. §12.7 says the same of the same spelling: over a
// capture-bearing `f: () -> int` the `as` form is "rejected as `sink.Keep(f as Object)` is" (§12.7, v0.361). So the spec
// REJECTS this program.
// MEASURED on the staging tip (ea8020407, and again on the rebased tip with a freshly built bezelc): the program is
// ADMITTED, rc=0, and prints `done` — the `as` route is invisible to the set-erasing predicate (#8772). The mutant —
// the same program with the narrowing DROPPED, `new Sink(lambda() => d.Val())` — was measured to be REFUSED, rc=1,
// "function value carries captured borrow(s) and may not be passed where the parameter is declared Object — Object
// announces no source set; pass a capture-free function value, declare the parameter at a function type, or declare it
// `scoped` (§28.3 closure bullet, *Set-erasing positions*, v0.330)": the compiler enforces the rule at the parameter and
// misses it at the `as`, which is the inconsistency this row records. The accepting arm of the rule is the capture-free
// twin s28_3_8_9827.
public class D
  public v: int;

  public constructor(x: int)
    v := x;
  end constructor;

  public method Val(): int => v;
end D;

public class Sink
  public constructor(o: Object?)
  end constructor;
end Sink;

public class Program
  public static method Main(): int
    var d := new D(5);
    using var s := new Sink((lambda() => d.Val()) as Object);
    Console.WriteLine("done");
    return 0;
  end Main;
end Program;
