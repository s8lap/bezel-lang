//! case: s9_2_9001
//! doc: spec
//! section: 9.2
//! title: a GENERIC body-only record that declares no constructor admits no new T(args)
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
//! notes: Harvested from the #10232 review (rev-n06's
//!   rev_n06_10232_reject_generic_body_only_args). The generic arm of the
//!   rejection: a type parameter does not change a record's kind, so the rule
//!   still keys on the record having POSITIONAL fields. The accepting twin is
//!   s9_2_9006 (the same record with a declared constructor).
//!   The rule field quotes the cited sentences verbatim;
//!   ` ... ` marks the join between two of them.
module Conf;
// trace: `new BoxG<int>(42)` asks for a constructor taking one argument. The
// record declares none, and §9.1 generates a primary only for a POSITIONAL
// record, so the construction surface is empty and the call matches no
// constructor.

public record BoxG<T>
  public Value: T;
end BoxG;

public class Program
  public static method Main()
    var b := new BoxG<int>(42);
    Console.WriteLine(b.Value);
  end Main;
end Program;
