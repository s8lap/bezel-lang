//! case: s28_3_8_9809
//! doc: spec
//! section: 28.3.8
//! title: a capture-free closure stored in an indexer slot is admitted
//! rule: "A capture-free function value is admitted at each of those positions" (§28.3.8, v0.361) — the sink rule's
//!   admission clause; an indexer slot assigned a function value is a function-typed holder.
//! cites: 28.3.8, 28.3, 23.3
//! expect: accept
module Conf;
// trace: §28.3.8's *Function-typed holders* bullet makes "a property or indexer slot assigned a function value, whatever
// its declared type" a function-typed holder, and the sink rule admits a capture-free value at each of those positions.
// The lambda literal `lambda() => 42` captures nothing, so its source set is empty (provenance clause 1) and the store
// `this[0] := lambda() => 42;` is admitted. The indexer's declared type is a nullable function type, so the store is
// also a legal store of that type.
// MUTANT (measured on the tip f9e15ac58 with build/bezelc): the same program with the closure capturing a scope-bound
// owned local `d` — `this[0] := lambda() => d.Val();` — is REFUSED, rc=1, "a capture-bearing function value may not be
// stored in the indexer". The mutant's observable differs from the case's admission.
public class H
  private _slot: (() -> int)? := null;

  public property [i: int]: (() -> int)?
    get => _slot;
    set => _slot := value;
  end;

  public method M()
    this[0] := lambda() => 42;
  end M;
end H;
