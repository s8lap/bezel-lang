//! case: s9_2_9004
//! doc: spec
//! section: 9.2
//! title: a body-only record that declares no constructor admits no new T() at zero arguments either
//! rule: The rule is stated for the class kind: a record's construction surface is
//!   [§9.1](#sec-positional-records)/[§9.2](#sec-body-records)'s.
//!   ... For each positional record, the compiler generates:
//!   ... - A primary constructor whose parameters are the positional fields, in
//!   declaration order.
//!   ... The body may contain auto-properties, methods, expression-bodied
//!   properties, constructors, and operator overloads
//! cites: 9.1, 9.2, 22.7
//! expect: reject
//! diagnostic: requires a declared constructor
//! issue: 10232
//! notes: Harvested from the #10232 review (the issue's own zero-argument
//!   control: "`new BoxI()` is rejected ... so the zero-argument form is
//!   checked but the 1-arg form is not"). §22.7's implicit parameterless
//!   constructor is stated for the CLASS kind, so a record does not get one.
//!   The accepting twin is s9_2_9008 (the same record with a declared
//!   parameterless constructor).
//!   The rule field quotes the cited sentences verbatim;
//!   ` ... ` marks the join between two of them.
module Conf;
// trace: `new BoxI()` asks for a parameterless constructor. §22.7 says the
// implicit parameterless constructor is stated for the class kind, and a
// record's construction surface is §9.1/§9.2's: §9.1 generates a primary
// only for a POSITIONAL record and §9.2 gives a body record the constructors
// its body declares. This record declares none, so the construction surface
// is empty and even the zero-argument form matches no constructor.

public record BoxI
  public Value: int;
end BoxI;

public class Program
  public static method Main()
    var b := new BoxI();
    Console.WriteLine(b.Value);
  end Main;
end Program;
