//! case: s28_3_8_9813
//! doc: spec
//! section: 28.3.8
//! title: a capture-free closure stored in a property by the qualified form is admitted
//! rule: "A capture-free function value is admitted at each of those positions" (§28.3.8, v0.361) — the sink rule's
//!   admission clause, read with the bullet's "The stores are the assignment or initializer; a property or indexer
//!   assignment (`obj.P := f`, a bare `P := f` inside the declaring type, `r[i] := f`), read as the assignment and not
//!   the accessor form".
//! cites: 28.3.8, 28.3, 27.5
//! expect: accept
module Conf;
// trace: §28.3.8's *Function-typed holders* bullet reads a property assignment — `obj.P := f` and a bare `P := f`
// inside the declaring type alike — as the assignment and not as the accessor form, so the qualified store
// `this.Prop := lambda() => 42;` is the store the sink rule judges. The literal captures nothing, so its source set is
// empty (provenance clause 1) and the sink rule admits it.
// MUTANT (measured on the tip f9e15ac58 with build/bezelc): the same program with the closure capturing a scope-bound
// owned local `d` — `this.Prop := lambda() => d.Val();` — is REFUSED, rc=1, "a capture-bearing function value may not be
// stored in the property `Prop`". The mutant's observable differs from the case's admission.
public class H
  public property Prop: () -> int := lambda() => 0;

  public method M()
    this.Prop := lambda() => 42;
  end M;
end H;
