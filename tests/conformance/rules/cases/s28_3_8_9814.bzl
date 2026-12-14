//! case: s28_3_8_9814
//! doc: spec
//! section: 28.3.8
//! title: a closure over the caught exception stored in a property is rejected
//! rule: "a store of a function value admits a capture-free value and rejects one whose source set is non-empty" (§28.3.8,
//!   v0.361) — the sink rule at every function-typed holder; §31.1 says the caught binding may not be "captured by a
//!   closure that may outlive the arm".
//! cites: 28.3.8, 31.1, 28.3
//! expect: reject
//! diagnostic: may not be stored in the property
//! notes: Harvested from the #10681 review (r46-rev-10681, probe 39_prop_catch_borrow.bzl) — the review's finding F1.
//!   This row is RED on the base of the #10681 fix and GREEN on its tip, so it pins that fix; the field twin is
//!   s31_1_9810, refused by §31.1's own rule instead. The accepting twin s28_3_8_9815 is the same program with a
//!   capture-free closure.
module Conf;
// trace: §31.1 says the bound exception variable of a catch arm is a borrow of the in-flight exception whose lifetime is
// the arm body's, and that it may not be "captured by a closure that may outlive the arm". §28.3.8's sink rule judges the
// store at the property: a property slot assigned a function value is a function-typed holder whatever its declared type,
// and the closure `lambda() => ex.Val()` captures the arm binding, whose scope is the arm body — a scope the property
// outlives — so provenance clause 1 gives it a non-empty source set and the store is refused. §31.1's arm rule reaches the
// same verdict by its own route: the closure's value leaves the arm.
// MUTANT (measured on the tip f9e15ac58 with build/bezelc): the accepting twin s28_3_8_9815 — the same program with
// `Prop := lambda() => 42;` inside the arm — is ADMITTED, rc=0; the mutant's observable differs from the case's refusal.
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
      Prop := lambda() => ex.Val();
    end try;
  end M;
end H;

public class Program
  public static method Main(): int
    var h := new H();
    h.M();
    return 0;
  end Main;
end Program;
