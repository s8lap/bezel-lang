//! case: s31_1_9810
//! doc: spec
//! section: 31.1
//! title: a closure over the caught exception stored in a field is rejected
//! rule: "A closure capturing the binding may outlive the arm exactly when the closure's value can leave the arm" (§31.1,
//!   v0.361) — and §31.1 enumerates the ways the value leaves the arm, among them "stored in an instance or static
//!   field, or into any collection".
//! cites: 31.1, 28.3.8, 28.3
//! expect: reject
//! diagnostic: may not be assigned to a field
//! notes: Harvested from the #10681 review (r46-rev-10681, probe 40_field_catch_borrow.bzl; the review's finding F1).
//!   This is the FIELD arm of the catch-borrow shape; the PROPERTY arm is s28_3_8_9814, which §28.3.8's holder rule
//!   refuses, so the property arm is the stricter of the two and the pair records the asymmetry. The accepting twin
//!   s31_1_9811 is the same program with a capture-free closure.
module Conf;
// trace: §31.1 says the arm's bound exception variable is a borrow of the in-flight exception whose lifetime is the arm
// body's, and that it may not be "captured by a closure that may outlive the arm". "Which closures may outlive the arm"
// then enumerates the ways a closure's value leaves the arm, and a store in an instance field is one of them — a field
// outlives the arm, so the closure would outlive the borrow it captured. The store `this.Fld := lambda() => ex.Val();`
// is therefore refused by §31.1's own arm rule.
// MUTANT (measured on the tip f9e15ac58 with build/bezelc): the accepting twin s31_1_9811 — the same program with
// `this.Fld := lambda() => 42;` — is ADMITTED, rc=0; the mutant's observable differs from the case's refusal.
public class MyErr: Exception
  public v: int;

  public constructor(x: int)
    v := x;
  end constructor;

  public method Val(): int => v;
end MyErr;

public class H
  public Fld: (() -> int)?;

  public method M()
    try
      throw new MyErr(5);
    catch ex: MyErr =>
      this.Fld := lambda() => ex.Val();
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
