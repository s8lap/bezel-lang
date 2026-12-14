//! case: s28_3_8_9819
//! doc: spec
//! section: 28.3.8
//! title: an if-chosen closure with a capturing branch passed as a record component is rejected
//! rule: "While its source set is non-empty, a function value may not be stored in a field, in any collection, in a
//!   property or indexer" (§28.3.8, v0.361) — the sink rule, read with provenance clause 1's source set for the
//!   value the conditional chooses between.
//! cites: 28.3.8, 28.3, 9.1
//! expect: reject
//! diagnostic: may not be stored in the record component
//! issue: 10701
//! notes: Harvested from the #10681 review (r46-rev-10681, probe A_record_cond.bzl; the review's finding F4). The
//!   accepting twin s28_3_8_9824 is the same program with a capture-free branch. The compiler ADMITS this program
//!   today, so the row records the spec's verdict and the divergence (#10701).
module Conf;
// trace: The value passed is a conditional expression, so it is one of its two branch values. Provenance clause 1 reads
// a lambda literal's source set off what it captures: the first branch's lambda captures the owned local `d`, whose
// enclosing scope is its source, and the second branch's lambda captures nothing and has the empty set. A conditional's
// set is the union over its branches (§28.3.8's provenance clause 6 reads the same union for a local, over the forms the
// flow analysis traces it to; the corpus already decides that union at the return arm in s28_3_8_7104), so the value's
// set is non-empty. §28.3.8's sink rule therefore refuses the store — and for a record component the store is the
// argument at the generated primary constructor's call, which the same bullet names.
// MUTANTS (measured on the tip f9e15ac58 with build/bezelc): the accepting twin s28_3_8_9824 — the same program with
// both branches capture-free — is ADMITTED, rc=0; and the same conditional's capturing branch passed directly
// (`new R(lambda() => d.Val())`) is REFUSED, rc=1, "a capture-bearing function value may not be stored in the record
// component `cb`".
public class D
  public v: int;

  public constructor(x: int)
    v := x;
  end constructor;

  public method Val(): int => v;
end D;

public record R(cb: (() -> int)?);

public class H
  public method M(b: bool)
    var d := new D(5);
    var r := new R((if b then lambda() => d.Val() else lambda() => 0));
  end M;
end H;
