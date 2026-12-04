//! case: s9_2_9007
//! doc: spec
//! section: 9.2
//! title: a body record with an overload set of declared constructors is constructible
//! rule: The rule is stated for the class kind: a record's construction surface is
//!   [§9.1](#sec-positional-records)/[§9.2](#sec-body-records)'s.
//!   ... The body may contain auto-properties, methods, expression-bodied
//!   properties, constructors, and operator overloads
//! cites: 9.2, 22.5, 22.6, 22.7
//! expect: run
//! stdout: 6
//! issue: 10232
//! notes: Harvested from the #10232 review (rev-n06's
//!   rev_n06_10232_twin_two_declared_ctors). The overload-set arm: §22.7
//!   permits multiple constructors, and §22.6 resolves a `new T(...)` call
//!   among a constructor overload set by the same precedence.
//!   The rule field quotes the cited sentences verbatim;
//!   ` ... ` marks the join between two of them.
module Conf;
// trace: The record DECLARES two constructors, so its construction surface
// is not empty: `new Box2(1)` binds the one-parameter constructor and
// `new Box2(2, 3)` the two-parameter one. Each constructor assigns both
// fields, so §7.9's must-initialize rule is satisfied on each path.

public record Box2
  public A: int;
  public B: int;
  public constructor(a: int)
    A := a;
    B := 0;
  end constructor;
  public constructor(a: int, b: int)
    A := a;
    B := b;
  end constructor;
end Box2;

public class Program
  public static method Main()
    var x := new Box2(1);
    var y := new Box2(2, 3);
    Console.WriteLine(x.A + x.B + y.A + y.B);
  end Main;
end Program;
