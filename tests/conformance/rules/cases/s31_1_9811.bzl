//! case: s31_1_9811
//! doc: spec
//! section: 31.1
//! title: a capture-free closure stored in a field inside a catch arm is admitted
//! rule: "A closure capturing the binding may outlive the arm exactly when the closure's value can leave the arm" (§31.1,
//!   v0.361) — the arm's rule binds a closure that captures the arm binding, and this one captures nothing.
//! cites: 31.1, 28.3.8, 28.3
//! expect: accept
module Conf;
// trace: §31.1's arm rule binds a closure that captures the arm binding `ex`: such a closure may not outlive the arm.
// This closure captures nothing — the lambda literal `lambda() => 42` has the empty source set (§28.3.8 provenance clause
// 1) — so no borrow of the arm binding rides in it, and §31.1's rule does not reach the store. §28.3.8's sink rule then
// admits it: the set is empty, and a field whose declared type is a function type is a function-typed holder.
// MUTANT (measured on the tip f9e15ac58 with build/bezelc): the same program with the closure capturing the arm binding
// — `this.Fld := lambda() => ex.Val();` — is REFUSED, rc=1, "caught exception `ex` may not be assigned to a field
// (§31.1)"; the mutant's observable differs from the case's admission.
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
      this.Fld := lambda() => 42;
    end try;
  end M;
end H;
