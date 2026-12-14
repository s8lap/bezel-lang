//! case: s28_3_8_9815
//! doc: spec
//! section: 28.3.8
//! title: a capture-free closure stored in a property inside a catch arm is admitted
//! rule: "A capture-free function value is admitted at each of those positions" (§28.3.8, v0.361) — the sink rule's
//!   admission clause; §31.1 confines a closure over the arm binding to the arm, and this one captures nothing at all.
//! cites: 28.3.8, 31.1, 28.3
//! expect: accept
module Conf;
// trace: §31.1 confines a closure over the catch arm's binding to the arm, and says so for a closure whose value stays
// inside the arm. This closure captures nothing at all — the lambda literal `lambda() => 42` has an empty source set
// (provenance clause 1) — so §28.3.8's sink rule admits the store into the property slot, and nothing about the arm
// reaches the value.
// MUTANT (measured on the tip f9e15ac58 with build/bezelc): the same program with the closure capturing the arm binding
// — `Prop := lambda() => ex.Val();` — is REFUSED, rc=1, "a capture-bearing function value may not be stored in the
// property `Prop` — it captures the caught exception `ex`". The mutant's observable differs from the
// case's admission.
public class MyErr: Exception
  public v: int;

  public constructor(x: int)
    v := x;
  end constructor;

  public method Val(): int => v;
end MyErr;

public class H
  public property Prop: () -> int := lambda() => 0;

  public method M()
    try
      throw new MyErr(5);
    catch ex: MyErr =>
      Prop := lambda() => 42;
    end try;
  end M;
end H;
