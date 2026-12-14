//! case: s28_3_8_9810
//! doc: spec
//! section: 28.3.8
//! title: a closure over a scope-bound owned local stored in an Object-declared property is rejected
//! rule: "a store of a function value admits a capture-free value and rejects one whose source set is non-empty" (§28.3.8,
//!   v0.361) — the sink rule at every function-typed holder; a property slot assigned a function value is one "whatever
//!   its declared type", the store keying on the assigned value's static type.
//! cites: 28.3.8, 28.3, 27.5
//! expect: reject
//! diagnostic: may not be stored in the property
//! notes: Harvested from the #10681 review (r46-rev-10681, probe 06_prop_object_declared.bzl), with the property's
//!   declared type made nullable so that the program's only error is the one this case is about. The accepting twin
//!   s28_3_8_9811 is the same program with a capture-free closure.
module Conf;
// trace: §28.3.8's *Function-typed holders* bullet names "a property or indexer slot assigned a function value, whatever
// its declared type (the store keys on the assigned value's static type, nullability stripped)". The value assigned here
// is the lambda literal `lambda() => d.Val()`, whose static type is the function type `() -> int`, so the property slot
// is a function-typed holder even though the property is declared at `Object?`. The lambda captures the owned local `d`,
// whose source is disposed at the end of `M`'s scope, so provenance clause 1 gives the value a non-empty source set, and
// the sink rule rejects the store.
// MUTANT (measured on the tip f9e15ac58 with build/bezelc): the accepting twin s28_3_8_9811 — the same program with
// `Prop := lambda() => 42;` — is ADMITTED, rc=0; the mutant's observable differs from the case's refusal.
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
    Prop := lambda() => d.Val();
  end M;
end H;

public class Program
  public static method Main(): int
    var h := new H();
    h.M();
    return 0;
  end Main;
end Program;
