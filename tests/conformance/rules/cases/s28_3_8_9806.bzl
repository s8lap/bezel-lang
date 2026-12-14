//! case: s28_3_8_9806
//! doc: spec
//! section: 28.3.8
//! title: a method reference over a class-typed receiver stored in a property is rejected
//! rule: "a store of a function value admits a capture-free value and rejects one whose source set is non-empty" (§28.3.8,
//!   v0.361) — the sink rule at every function-typed holder, read with provenance clause 2's method-reference arm.
//! cites: 28.3.8, 27.6, 28.3
//! expect: reject
//! diagnostic: may not be stored in the property
//! notes: Harvested from the #10681 review (r46-rev-10681, probe 02_prop_methref_owned.bzl). The accepting twin
//!   s28_3_8_9807 is the same program with a record-typed receiver, which §27.6 captures by copy.
module Conf;
// trace: §27.6 captures the instance at formation — by reference for a class- or interface-typed receiver, by copy for
// a value-shaped one — and provenance clause 2 reads a bound method reference's source set off that receiver: a
// class-typed receiver contributes its own source, and the source of the owned local `d` is disposed at the end of `M`'s
// scope, which the property outlives. The set is therefore non-empty, and §28.3.8's sink rule rejects a function value
// whose source set is non-empty at every function-typed holder — a property slot assigned a function value is one,
// whatever its declared type. So `Prop := d.Val;` is refused.
// MUTANT (measured on the tip f9e15ac58 with build/bezelc): the accepting twin s28_3_8_9807 — the same program with a
// record-typed receiver `r`, captured by copy and carrying no borrow — is ADMITTED, rc=0, and prints 5; the mutant's
// observable differs from the case's refusal.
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
    Prop := d.Val;
  end M;
end H;

public class Program
  public static method Main(): int
    var h := new H();
    h.M();
    return 0;
  end Main;
end Program;
