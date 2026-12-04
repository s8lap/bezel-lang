//! case: s9_2_9008
//! doc: spec
//! section: 9.2
//! title: a body record that declares a parameterless constructor is constructible at zero arguments
//! rule: The rule is stated for the class kind: a record's construction surface is
//!   [§9.1](#sec-positional-records)/[§9.2](#sec-body-records)'s.
//!   ... The body may contain auto-properties, methods, expression-bodied
//!   properties, constructors, and operator overloads
//! cites: 9.1, 9.2, 22.7
//! expect: run
//! stdout: 0
//! issue: 10232
//! notes: Harvested from the #10232 review (the accepting twin of the
//!   zero-argument control s9_2_9004). A DECLARED parameterless constructor
//!   is an instance constructor, so the record has one.
//!   The rule field quotes the cited sentences verbatim;
//!   ` ... ` marks the join between two of them.
module Conf;
// trace: The record DECLARES a parameterless constructor, so §9.2 gives it
// that constructor and `new BoxP()` binds it. The field is a defaultable
// `int`, so §7.9's must-initialize rule is satisfied vacuously.

public record BoxP
  public Value: int;
  public constructor()
  end constructor;
end BoxP;

public class Program
  public static method Main()
    var b := new BoxP();
    Console.WriteLine(b.Value);
  end Main;
end Program;
