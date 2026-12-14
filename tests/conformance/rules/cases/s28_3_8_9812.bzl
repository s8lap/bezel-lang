//! case: s28_3_8_9812
//! doc: spec
//! section: 28.3.8
//! title: a closure over a scope-bound owned local stored in a property by the qualified form is rejected
//! rule: "a store of a function value admits a capture-free value and rejects one whose source set is non-empty" (§28.3.8,
//!   v0.361) — the sink rule at every function-typed holder, read with the bullet's "The stores are the assignment or
//!   initializer; a property or indexer assignment (`obj.P := f`, a bare `P := f` inside the declaring type, `r[i] := f`),
//!   read as the assignment and not the accessor form".
//! cites: 28.3.8, 28.3, 27.5
//! expect: reject
//! diagnostic: may not be stored in the property
//! notes: Harvested from the #10681 review (r46-rev-10681, probe 03_prop_qualified_closure_owned.bzl). The accepting
//!   twin s28_3_8_9813 is the same program with a capture-free closure. The qualified spelling is the same store as the
//!   bare one: §28.3.8 reads both as the assignment.
module Conf;
// trace: §28.3.8's *Function-typed holders* bullet reads a property assignment — `obj.P := f` and a bare `P := f`
// inside the declaring type alike — as the assignment and not as the accessor form, so the qualified store
// `this.Prop := lambda() => d.Val();` is the store the sink rule judges. The lambda captures the owned local `d`, whose
// source is disposed at the end of `M`'s scope, which the property outlives; provenance clause 1 gives the value a
// non-empty source set, and the sink rule rejects it at every function-typed holder.
// MUTANT (measured on the tip f9e15ac58 with build/bezelc): the accepting twin s28_3_8_9813 — the same program with
// `this.Prop := lambda() => 42;` — is ADMITTED, rc=0; the mutant's observable differs from the case's refusal.
public class D
  public v: int;

  public constructor(x: int)
    v := x;
  end constructor;

  public method Val(): int => v;
end D;

public class H
  public property Prop: () -> int := lambda() => 0;

  public method M()
    var d := new D(5);
    this.Prop := lambda() => d.Val();
  end M;
end H;

public class Program
  public static method Main(): int
    var h := new H();
    h.M();
    return 0;
  end Main;
end Program;
