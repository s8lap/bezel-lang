//! case: s9_2_9005
//! doc: spec
//! section: 9.2
//! title: a body record that DECLARES a constructor is constructible with arguments
//! rule: The rule is stated for the class kind: a record's construction surface is
//!   [§9.1](#sec-positional-records)/[§9.2](#sec-body-records)'s.
//!   ... The body may contain auto-properties, methods, expression-bodied
//!   properties, constructors, and operator overloads
//!   ... Named arguments may appear in any order after positional arguments. Each
//!   supplied argument binds exactly one parameter and each parameter is bound
//!   by at most one supplied argument
//! cites: 9.1, 9.2, 22.5, 22.7
//! expect: run
//! stdout: 42
//! issue: 10232
//! notes: Harvested from the #10232 review (r44-n06-sema-record's
//!   r44_n06_10232_twin_record_with_declared_ctor). The accepting twin of
//!   s9_2_9001 and s9_2_9002: the same body-record shape, with the
//!   constructor the rejection demands.
//!   The rule field quotes the cited sentences verbatim;
//!   ` ... ` marks the join between two of them.
module Conf;
// trace: The record's body DECLARES a constructor, so §9.2 gives the record
// that constructor and `new BoxC(42)` binds the declared parameter. The
// constructor assigns the field, so §7.9's must-initialize rule is satisfied.

public record BoxC
  public Value: int;
  public constructor(v: int)
    Value := v;
  end constructor;
end BoxC;

public class Program
  public static method Main()
    var b := new BoxC(42);
    Console.WriteLine(b.Value);
  end Main;
end Program;
