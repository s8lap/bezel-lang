//! case: s28_3_8_9808
//! doc: spec
//! section: 28.3.8
//! title: a closure over a scope-bound owned local stored in an indexer slot is rejected
//! rule: "a store of a function value admits a capture-free value and rejects one whose source set is non-empty" (§28.3.8,
//!   v0.361) — the sink rule at every function-typed holder; an indexer slot assigned a function value is one.
//! cites: 28.3.8, 28.3, 23.3
//! expect: reject
//! diagnostic: may not be stored in the indexer
//! notes: Harvested from the #10681 review (r46-rev-10681, probe 04_prop_indexer_closure_owned.bzl). The accepting twin
//!   s28_3_8_9809 is the same program with a capture-free closure.
module Conf;
// trace: §28.3.8's *Function-typed holders* bullet makes "a property or indexer slot assigned a function value, whatever
// its declared type" a function-typed holder, and the sink rule at every such holder rejects a function value whose
// source set is non-empty. The lambda literal `lambda() => d.Val()` captures the owned local `d`, whose source is
// disposed at the end of `M`'s scope — a scope the indexer's slot outlives — so the set is non-empty and the store
// `this[0] := lambda() => d.Val();` is refused at the indexer.
// MUTANT (measured on the tip f9e15ac58 with build/bezelc): the accepting twin s28_3_8_9809 — the same program with
// `this[0] := lambda() => 42;` — is ADMITTED, rc=0; the mutant's observable differs from the case's refusal.
public class D
  public v: int;

  public constructor(x: int)
    v := x;
  end constructor;

  public method Val(): int => v;
end D;

public class H
  private _slot: (() -> int)? := null;

  public property [i: int]: (() -> int)?
    get => _slot;
    set => _slot := value;
  end;

  public method M()
    var d := new D(5);
    this[0] := lambda() => d.Val();
  end M;
end H;

public class Program
  public static method Main(): int
    var h := new H();
    h.M();
    return 0;
  end Main;
end Program;
