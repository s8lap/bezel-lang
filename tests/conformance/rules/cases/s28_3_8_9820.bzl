//! case: s28_3_8_9820
//! doc: spec
//! section: 28.3.8
//! title: a capture-bearing function value narrowed to Object and stored in a property is rejected
//! rule: "the `as` itself is the set-erasing position, judged at the conversion whatever then holds its result" (§28.3.8,
//!   v0.361) — *Set-erasing positions* clause 1; the bullet's verdict reads "At every set-erasing position a function value
//!   with a non-empty source set is rejected, and a capture-free one is admitted" (§28.3.8, v0.361).
//! cites: 28.3.8, 28.3, 17.4, 12.7
//! expect: reject
//! diagnostic: set-erasing
//! issue: 8772
//! notes: Harvested from the #10681 review (r46-rev-10681). The accepting twin s28_3_8_9825 is the same program with a
//!   capture-free closure. The compiler ADMITS this program today — the `as` route is invisible to the set-erasing
//!   predicate (open issue #8772) — so this row records the spec's verdict and the divergence; it is RED today and turns
//!   GREEN when the fix lands.
module Conf;
// trace: §28.3.8's *Set-erasing positions* bullet states the rule this row is about: "At every set-erasing position a
// function value with a non-empty source set is rejected, and a capture-free one is admitted" (§28.3.8, v0.361). Its clause 1
// names the route this program takes: a function value reaches a set-erasing position by an `as` whose target is `Object`,
// nullable or not, and there "the `as` itself is the set-erasing position, judged at the conversion whatever then holds its
// result" (§28.3.8, v0.361). The value converted here is the lambda literal `lambda() => d.Val()`, whose provenance is
// clause 1 — a captured owned local contributes its enclosing scope, so the source set is non-empty — and the `as Object` in
// this program IS the set-erasing position. The value that reaches the conversion therefore carries a non-empty source set,
// and the spec REJECTS this program. §12.7's worked example says the same of the same spelling: over a capture-bearing
// `f: () -> int` the `as` form is "rejected as `sink.Keep(f as Object)` is" (§12.7, v0.361), and Appendix C lists "the
// target of an `as` at `Object`" among the set-erasing positions a function value with a non-empty source set may not reach
// (Appendix C, v0.361).
// MUTANT (measured on the tip f9e15ac58 with build/bezelc): the same program without the narrowing — `Prop := lambda()
// => d.Val();` — is REFUSED, rc=1, "a capture-bearing function value may not be stored in the property `Prop`". That refusal
// is §28.3.8's *Function-typed holders* rule and the spec rejects that spelling too, so the mutant is NOT a contrast
// between two spec verdicts; what the pair of measurements shows is the #8772 INCONSISTENCY: the compiler refuses the
// capture-bearing closure where it is stored directly and ADMITS the very same closure once the `as Object` narrows it, so
// one spelling flips the verdict where the spec rejects both. The mutant's observable still differs from the case's (rc=1
// against rc=0), and the accepting arm of this rule is the capture-free twin s28_3_8_9825.
public class D
  public v: int;

  public constructor(x: int)
    v := x;
  end constructor;

  public method Val(): int => v;
end D;

public class H
  public property Prop: Object?;

  public method M()
    var d := new D(5);
    Prop := (lambda() => d.Val()) as Object;
  end M;
end H;
