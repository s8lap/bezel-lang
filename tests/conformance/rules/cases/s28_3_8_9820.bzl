//! case: s28_3_8_9820
//! doc: spec
//! section: 28.3.8
//! title: a function value narrowed to Object and stored in a property is admitted
//! rule: "A function value read from a field, a collection, a property or an indexer, or narrowed from `Object`, or from
//!   a value whose type is a bare type parameter, by an `as` or a typed-pattern binding, carries the empty set" (§28.3.8,
//!   v0.361) — provenance clause 5; §28.3.8's *Set-erasing positions* bullet reads the narrowing to `Object` as the
//!   set-erasing position, judged on the value that then holds its result.
//! cites: 28.3.8, 17.4, 28.3
//! expect: accept
module Conf;
// trace: The value assigned is the lambda literal `lambda() => d.Val()` narrowed by `as Object`. §28.3.8's
// *Set-erasing positions* bullet names the `as` whose target is `Object` as the set-erasing position, "judged at the
// conversion whatever then holds its result" — and the result of the narrowing is a value read from an `Object` slot,
// which provenance clause 5 reads as carrying the empty set. The value that reaches the property therefore carries the
// empty set, and the sink rule admits a capture-free value at every function-typed holder. This is the spec's own
// erasure: the property is declared at `Object`, and a value read back from an `Object` slot carries the empty set.
// MUTANT (measured on the tip f9e15ac58 with build/bezelc): the same program without the narrowing —
// `Prop := lambda() => d.Val();` — is REFUSED, rc=1, "a capture-bearing function value may not be stored in the property
// `Prop` — it captures `d`, an owned scope-bound local"; the narrowing is what erases the set, so the
// mutant's observable differs from the case's admission.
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
