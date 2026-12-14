//! case: s28_3_8_9802
//! doc: spec
//! section: 28.3.8
//! title: a closure over a scope-bound owned local stored in a property is rejected
//! rule: "a store of a function value admits a capture-free value and rejects one whose source set is non-empty" (§28.3.8,
//!   v0.361) — the sink rule, which §28.3.8's *Function-typed holders* bullet applies "judged at the site, whatever form
//!   the member is declared in".
//! cites: 28.3.8, 28.3, 27.5
//! expect: reject
//! diagnostic: may not be stored in the property
//! notes: Harvested from the #10681 review (r46-rev-10681, probe 01_prop_bare_closure_owned.bzl). The accepting twin
//!   s28_3_8_9801 is the same program with a capture-free closure. This row is RED on the base of the #10681 fix and
//!   GREEN on its tip, so it pins that fix.
module Conf;
// trace: §28.3.8's *Function-typed holders* bullet makes "a property or indexer slot assigned a function value, whatever
// its declared type" a function-typed holder, and at every function-typed holder the sink rule holds: a store of a
// function value admits a capture-free value and rejects one whose source set is non-empty. The lambda literal
// `lambda() => d.Val()` captures the owned local `d`, and provenance clause 1 counts a captured owned local's enclosing
// scope as a source, so the source set is non-empty and the store is rejected at the property. The source of `d` is
// disposed at the end of `M`'s scope, which the property outlives, so the rejection is the rule's own.
// MUTANT (measured on the tip f9e15ac58 with build/bezelc): the accepting twin s28_3_8_9801 — the same program with
// `lambda() => 42` — is ADMITTED, rc=0, and prints 42; the mutant's observable differs from the case's refusal.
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
