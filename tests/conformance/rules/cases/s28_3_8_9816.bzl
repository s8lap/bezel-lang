//! case: s28_3_8_9816
//! doc: spec
//! section: 28.3.8
//! title: a closure over a scope-bound owned local stored in a collection slot is rejected
//! rule: "While its source set is non-empty, a function value may not be stored in a field, in any collection, in a
//!   property or indexer" (§28.3.8, v0.361) — the sink rule, whose holder list ends "and any collection slot".
//! cites: 28.3.8, 28.3, 28.11
//! expect: reject
//! diagnostic: in any collection
//! issue: 10699
//! notes: Harvested from the #10681 review (r46-rev-10681, probe 22_collection_slot.bzl; the review's finding F3). The
//!   accepting twin s28_3_8_9821 is the same program with a capture-free closure. The compiler ADMITS this program
//!   today — the shared §28.3 source reader does not read a function value's capture at a collection slot — so the row
//!   records the spec's verdict and the divergence (#10699); it is RED today and turns GREEN when the fix lands.
module Conf;
// trace: §28.3.8's *Function-typed holders* bullet ends its list with "any collection slot", and the sink rule rejects
// at every function-typed holder a function value whose source set is non-empty. The lambda literal
// `lambda() => d.Val()` captures the owned local `d`, whose source is disposed at the end of `M`'s scope, which the
// collection outlives, so provenance clause 1 gives the value a non-empty source set and the store
// `fs.Add(lambda() => d.Val());` is refused by the spec.
// MUTANTS (measured on the tip f9e15ac58 with build/bezelc): the accepting twin s28_3_8_9821 — the same program with
// `fs.Add(lambda() => 42);` — is ADMITTED, rc=0; and the same capture-bearing closure stored in a FIELD instead
// (`Fld := lambda() => d.Val();`) is REFUSED, rc=1, "a capture-bearing function value may not be stored in the field
// `Fld`". The second mutant shows the rule's own boundary in the compiler: the same closure is
// refused where the reader reaches it, and admitted at the collection slot.
public class D
  public v: int;

  public constructor(x: int)
    v := x;
  end constructor;

  public method Val(): int => v;
end D;

public class H
  public Fld: (() -> int)?;

  public method M()
    var d := new D(5);
    var fs := new Array<() -> int>();
    fs.Add(lambda() => d.Val());
  end M;
end H;
