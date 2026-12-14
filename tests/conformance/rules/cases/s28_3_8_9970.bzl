//! case: s28_3_8_9970
//! doc: spec
//! section: 28.3.8
//! title: a capture-bearing function value passed directly to a parameter declared Object is rejected
//! rule: "At every set-erasing position a function value with a non-empty source set is rejected, and a capture-free
//!   one is admitted" (§28.3.8, v0.361) — and a set-erasing position is "a position declared `Object`" (§28.3.8,
//!   v0.361).
//! cites: 28.3.8, 28.3, 27.3, 12.7
//! expect: reject
//! diagnostic: set-erasing
//! notes: Harvested from the #10244 harvest's review (r46-rev-harvest-10244, §11 harvest list, probe
//!   vac_capture) — the DIRECT route to a set-erasing position, which the corpus does not have. THE SPEC'S VERDICT:
//!   REJECT. The compiler refuses this program today, so this is an ordinary GREEN reject row (banked `pass`).
//!   The `as` route at the same position — a capture-bearing value spelled `f as Object` — is s28_3_8_9826, and it
//!   is the #8772 divergence (the `as` route is invisible to the set-erasing predicate); the two rows together pin
//!   the rule at both routes, and the direct route is the one the compiler enforces.
//!   The review's probe spelled the parameter `Object?`; this row spells it `Object`, so the cited sentence — "a
//!   position declared `Object`" — is literally satisfied rather than argued for. The nullable spelling was
//!   measured too and is refused identically, with the same diagnostic.
module Conf;
// trace: §28.3.8's *Set-erasing positions* bullet (v0.361) reads: "A **set-erasing position** is an
// announcement-erasing position (the closure bullet's sink rule) whose declared type is not a function type: a
// position declared `Object` (the one such type a function value converts to, §3.1)". The bullet's second arm adds
// the positions whose declared, pre-substitution type is a bare type parameter, at an instantiation substituting a
// function type or `Object`, nullable or not, for it. Sink's constructor parameter is declared `Object`, so it IS a
// set-erasing position. The value passed is the lambda literal `lambda() => d.Val()`, whose source set is
// non-empty: provenance clause 1 (v0.361) reads a closure's set off the form the flow analysis traces it to, and a
// captured owned local contributes its enclosing scope. The bullet's verdict then decides: "At every set-erasing
// position a function value with a non-empty source set is rejected, and a capture-free one is admitted" (§28.3.8,
// v0.361). So the spec REJECTS this program.
// MEASURED on the staging tip 5798c8817 (bezelc r43-c81a9e5f-878-g5798c8817, built in this lane's worktree): the
// program is REFUSED, rc=1, the diagnostic reading "function value carries captured borrow(s) and may not be passed
// where the parameter is declared Object — Object announces no source set; pass a capture-free function value,
// declare the parameter at a function type, or declare it `scoped` (§28.3 closure bullet, *Set-erasing positions*,
// v0.330)" — the diagnostic names the rule the case pins.
// THE MUTANT: the same program with the closure CAPTURE-FREE — `lambda() => 42` at the same parameter — was
// measured to compile (rc=0) and to print `done`, so it differs from the case in the compile rc, and it is exactly
// the pair the spec states ("a capture-free one is admitted"). It is a well-behaved program: it neither crashes nor
// is refused. The nullable spelling of the same pair was measured too (`Object?`): the capture-bearing one is
// REFUSED, rc=1, with the same diagnostic, and the capture-free one compiles and prints `done`.
// THE DELETION TEST: delete the offending construct — the capture, `d.Val()` — and the remainder (the capture-free
// lambda at the same parameter) compiles, so this case has one ground for rejection and no second.
public class D
  public v: int;

  public constructor(x: int)
    v := x;
  end constructor;

  public method Val(): int => v;
end D;

public class Sink
  public constructor(o: Object)
  end constructor;
end Sink;

public class Program
  public static method Main(): int
    var d := new D(5);
    using var s := new Sink(lambda() => d.Val());
    Console.WriteLine("done");
    return 0;
  end Main;
end Program;
