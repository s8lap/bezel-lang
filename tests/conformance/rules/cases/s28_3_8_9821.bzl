//! case: s28_3_8_9821
//! doc: spec
//! section: 28.3.8
//! title: a capture-free closure stored in a collection slot is admitted
//! rule: "A capture-free function value is admitted at each of those positions" (§28.3.8, v0.361) — the sink rule's
//!   admission clause; §28.3.8's holder list ends "and any collection slot".
//! cites: 28.3.8, 28.3, 28.11
//! expect: accept
module Conf;
// trace: §28.3.8's *Function-typed holders* bullet ends its list with "any collection slot", and the sink rule admits a
// capture-free value at each of those positions. The lambda literal `lambda() => 42` captures nothing, so its source set
// is empty (provenance clause 1) and the store `fs.Add(lambda() => 42);` is admitted.
// MUTANT (measured on the tip f9e15ac58 with build/bezelc): the same program with the closure capturing a scope-bound
// owned local `d` — `fs.Add(lambda() => d.Val());` — is ADMITTED too today (#10699: the shared §28.3 source reader does
// not reach a function value's capture at a collection slot), which is the divergence the paired reject row
// s28_3_8_9816 records; the same closure stored in a field is REFUSED, rc=1, "a capture-bearing function value may not be
// stored in the field `Fld`".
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
    fs.Add(lambda() => 42);
  end M;
end H;
