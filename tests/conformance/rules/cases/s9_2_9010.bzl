//! case: s9_2_9010
//! doc: spec
//! section: 9.2
//! title: a generic body record whose declared constructor's parameter list is the field set
//! rule: The rule is stated for the class kind: a record's construction surface is
//!   [§9.1](#sec-positional-records)/[§9.2](#sec-body-records)'s.
//!   ... The body may contain auto-properties, methods, expression-bodied
//!   properties, constructors, and operator overloads
//!   ... Named arguments may appear in any order after positional arguments. Each
//!   supplied argument binds exactly one parameter and each parameter is bound
//!   by at most one supplied argument
//!   ... Every non-nullable field must be either:
//!   ... - assigned a value in every constructor before the constructor returns, or
//!   ... - given a field initializer at its declaration.
//! cites: 9.2, 22.5, 22.7, 7.9, 14.1
//! expect: run
//! stdout: p-a
//! issue: 10282
//! notes: Harvested from the #10282 review (rev-n13's s9_2_9003). The
//!   control of s9_2_9009: with the declared parameter list EQUAL to the
//!   field set there is nothing left to assign, so §7.9 is satisfied by the
//!   assignments alone. The cross-module form of this exact shape is
//!   #10269's divergence, which the one-file-per-case harness cannot express.
//!   The rule field quotes the cited sentences verbatim;
//!   ` ... ` marks the join between two of them.
module Conf;
// trace: The declared constructor's parameters ARE the three fields, and each
// is assigned in the constructor's body, so §7.9's must-initialize rule is
// satisfied. §22.5 binds the two named arguments to the two declared
// parameters.

public record VecEx<T>
  public a: T;
  public b: T;
  public c: T;
  public constructor(a: T, b: T, c: T)
    this.a := a;
    this.b := b;
    this.c := c;
  end constructor;
end VecEx;

public class Program
  public static method Main()
    var p := new VecEx<string>(a := "p-a", b := "p-b", c := "p-c");
    Console.WriteLine(p.a);
  end Main;
end Program;
