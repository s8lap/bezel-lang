//! case: s28_3_8_9825
//! doc: spec
//! section: 28.3.8
//! title: a capture-free function value narrowed to Object and stored in a property is admitted
//! rule: "At every set-erasing position a function value with a non-empty source set is rejected, and a capture-free one is
//!   admitted" (§28.3.8, v0.361) — the *Set-erasing positions* bullet's verdict, with clause 1 naming the route this
//!   program takes: "the `as` itself is the set-erasing position, judged at the conversion whatever then holds its result"
//!   (§28.3.8, v0.361).
//! cites: 28.3.8, 28.3, 17.4
//! expect: accept
//! notes: The accepting twin of s28_3_8_9820 is this case: the same program with a capture-free closure, so the
//!   `as Object` conversion is judged at a value with the empty source set. Harvested with the #10681 review's probe
//!   (r46-rev-10681); added by r46-fix-harvest-h3 beside the corrected s28_3_8_9820.
module Conf;
// trace: §28.3.8's *Set-erasing positions* bullet states the rule: "At every set-erasing position a function value with a
// non-empty source set is rejected, and a capture-free one is admitted" (§28.3.8, v0.361), and its clause 1 makes the `as`
// whose target is `Object` itself the set-erasing position — "the `as` itself is the set-erasing position, judged at the
// conversion whatever then holds its result" (§28.3.8, v0.361) — so the conversion is judged at whatever value then holds
// its result. The value converted here is the lambda literal `lambda() => 42`, which captures nothing, so provenance
// clause 1 gives it the empty source set, and the bullet admits a capture-free value at every set-erasing position. The
// store into the `Object?`-declared property is therefore admitted.
// MUTANT (measured on the tip f9e15ac58 with build/bezelc): the same program with a closure capturing the owned
// scope-bound local `d` — `Prop := (lambda() => d.Val()) as Object;` — is REJECTED by the spec (a non-empty source set at
// the set-erasing position) but ADMITTED today, rc=0, which is the #8772 divergence the paired reject row s28_3_8_9820
// records; the same closure stored without the narrowing is REFUSED, rc=1, "a capture-bearing function value may not be
// stored in the property `Prop`".
public class H
  public property Prop: Object?;

  public method M()
    Prop := (lambda() => 42) as Object;
  end M;
end H;
