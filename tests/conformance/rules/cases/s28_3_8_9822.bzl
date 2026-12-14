//! case: s28_3_8_9822
//! doc: spec
//! section: 28.3.8
//! title: an if-chosen closure with capture-free branches stored in a property is admitted
//! rule: "A capture-free function value is admitted at each of those positions" (§28.3.8, v0.361) — the sink rule's
//!   admission clause, read with provenance clause 1's source set for the value the conditional chooses between.
//! cites: 28.3.8, 28.3, 27.5
//! expect: accept
module Conf;
// trace: The value assigned is a conditional expression, so it is one of its two branch values. Both branches are lambda
// literals that capture nothing, so provenance clause 1 gives each of them the empty source set, and the union over the
// branches is empty as well. §28.3.8's sink rule admits a capture-free value at every function-typed holder, and a
// property slot assigned a function value is one whatever its declared type, so the store is admitted.
// MUTANT (measured on the tip f9e15ac58 with build/bezelc): the same program with the first branch capturing the owned
// local `d` — `(if b then lambda() => d.Val() else lambda() => 0)` — is ADMITTED too today (#10701: the shared §28.3
// source reader does not read a conditional's branches), which is the divergence the paired reject row s28_3_8_9817
// records; the same capturing branch stored directly (`Prop := lambda() => d.Val();`) is REFUSED, rc=1, "a
// capture-bearing function value may not be stored in the property `Prop`".
public class H
  public property Prop: (() -> int)?;

  public method M(b: bool)
    Prop := (if b then lambda() => 42 else lambda() => 0);
  end M;
end H;
