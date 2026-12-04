//! case: s9_2_9002
//! doc: spec
//! section: 9.2
//! title: a body-only record that declares no constructor is not constructible with NAMED arguments
//! rule: The rule is stated for the class kind: a record's construction surface is
//!   [§9.1](#sec-positional-records)/[§9.2](#sec-body-records)'s.
//!   ... For each positional record, the compiler generates:
//!   ... - A primary constructor whose parameters are the positional fields, in
//!   declaration order.
//!   ... The body may contain auto-properties, methods, expression-bodied
//!   properties, constructors, and operator overloads
//!   ... Named arguments may appear in any order after positional arguments. Each
//!   supplied argument binds exactly one parameter and each parameter is bound
//!   by at most one supplied argument
//! cites: 9.1, 9.2, 22.5, 22.7
//! expect: reject
//! diagnostic: requires a declared constructor
//! issue: 10232
//! notes: Harvested from the #10232 review (r44-n06-sema-record's
//!   r44_n06_10232_named_args_body_record_rejected). The named-argument
//!   spelling of the rejection: §22.5 binds a named argument to a declared
//!   parameter, and there is no declared parameter here. The accepting twin
//!   is s22_5_9947 (the same record with a declared constructor).
//!   The rule field quotes the cited sentences verbatim;
//!   ` ... ` marks the join between two of them.
module Conf;
// trace: `new Named10232(A := 3, B := 4)` binds named arguments, and §22.5
// binds a named argument to exactly one DECLARED parameter. The record
// declares no constructor and §9.1 generates a primary only for a POSITIONAL
// record, so there is no parameter to bind and the call matches no
// constructor.

public record Named10232
  public A: int;
  public B: int;
end Named10232;

public class Program
  public static method Main()
    var n := new Named10232(A := 3, B := 4);
    Console.WriteLine(n.A + n.B);
  end Main;
end Program;
