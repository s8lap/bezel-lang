//! case: s9_2_9003
//! doc: spec
//! section: 9.2
//! title: a body-only record that declares no constructor admits neither arguments nor arguments-plus-with
//! rule: The rule is stated for the class kind: a record's construction surface is
//!   [§9.1](#sec-positional-records)/[§9.2](#sec-body-records)'s.
//!   ... For each positional record, the compiler generates:
//!   ... - A primary constructor whose parameters are the positional fields, in
//!   declaration order.
//!   ... The body may contain auto-properties, methods, expression-bodied
//!   properties, constructors, and operator overloads
//!   ... `with` copies field values directly; it does not invoke the record's
//!   constructor.
//! cites: 9.1, 9.2, 9.5, 22.7
//! expect: reject
//! diagnostic: requires a declared constructor
//! issue: 10232
//! notes: Harvested from the #10232 review (rev-n06's
//!   rev_n06_10232_reject_args_plus_with_clause). The with-clause does not
//!   supply a constructor: §9.5 says a `with` copies field values directly and
//!   does not invoke the record's constructor, so the ARGUMENT list of the
//!   `new` still has to match one. The accepting twin is s9_5_9915 (the same
//!   record with a declared constructor).
//!   The rule field quotes the cited sentences verbatim;
//!   ` ... ` marks the join between two of them.
module Conf;
// trace: `new BoxW(1) with(Value := 2)` — the `new` carries an argument list
// and the `with` supplies a FIELD value. §9.5 says the `with` does not
// invoke the record's constructor, so it cannot supply one: the argument
// list still has to match a declared constructor, and the record declares
// none (a body record gets only the constructors its body declares, and §9.1
// generates a primary only for a POSITIONAL record).

public record BoxW
  public Value: int;
end BoxW;

public class Program
  public static method Main()
    var b := new BoxW(1) with(Value := 2);
    Console.WriteLine(b.Value);
  end Main;
end Program;
