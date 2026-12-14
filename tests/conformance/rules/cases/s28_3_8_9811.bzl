//! case: s28_3_8_9811
//! doc: spec
//! section: 28.3.8
//! title: a capture-free closure stored in an Object-declared property is admitted
//! rule: "A capture-free function value is admitted at each of those positions" (§28.3.8, v0.361) — the sink rule's
//!   admission clause; a property slot assigned a function value is a function-typed holder whatever the property's
//!   declared type.
//! cites: 28.3.8, 28.3, 27.5
//! expect: accept
module Conf;
// trace: §28.3.8's *Function-typed holders* bullet names "a property or indexer slot assigned a function value, whatever
// its declared type (the store keys on the assigned value's static type, nullability stripped)". The value assigned here
// is the lambda literal `lambda() => 42`, whose static type is the function type `() -> int`, so the property slot is a
// function-typed holder even though the property is declared at `Object?`. The literal captures nothing, so its source
// set is empty (provenance clause 1) and the sink rule admits the store.
// MUTANT (measured on the tip f9e15ac58 with build/bezelc): the same program with the closure capturing a scope-bound
// owned local `d` — `Prop := lambda() => d.Val();` — is REFUSED, rc=1, "a capture-bearing function value may not be
// stored in the property `Prop`". The mutant's observable differs from the case's admission.
public class H
  public property Prop: Object?;

  public method M()
    Prop := lambda() => 42;
  end M;
end H;
