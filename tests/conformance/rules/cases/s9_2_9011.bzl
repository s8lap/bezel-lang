//! case: s9_2_9011
//! doc: spec
//! section: 9.2
//! title: a body record whose member carries an initializer is constructed at zero arguments
//! rule: The rule is stated for the class kind: a record's construction
//!   surface is [§9.1](#sec-positional-records)/[§9.2](#sec-body-records)'s.
//!   ... The body may contain auto-properties, methods, expression-bodied
//!   properties, constructors, and operator overloads — the member set this
//!   section's auto-equality package is defined over, not an exhaustive account
//!   of what a record body admits.
//! cites: 9.2, 22.7, 22.8
//! expect: run
//! stdout: 7
//! issue: 10300
//! notes: Harvested from the #10232 review (r44-n06-sema-record's
//!   r44_n06_10232_twin_record_body_member_initialiser). CLASS 3 — the
//!   document does not settle this shape, so the case is banked at what the
//!   compiler does today, with the issue in its `issue:` header (README,
//!   "What to do with the divergences", class 3).
//!   The conflict: §22.7's hinge says a record's construction surface is
//!   §9.1/§9.2's, and §9.1 generates a primary only for a POSITIONAL record,
//!   so on that reading a body-only record that declares no constructor has an
//!   empty construction surface and `new T()` is rejected — the rule the
//!   compiler applies to the argument forms (#10232, fixed) and the rule
//!   s9_2_9004 pins. Against that, §9.2's "not an exhaustive account of what a
//!   record body admits" leaves room, and §22.8's field initializer supplies
//!   the field's value at construction, so the construction is not a silent
//!   zero-fill — #4059's rationale in the compiler's
//!   `recordAllowsZeroArgNew` predicate. The document does not say which
//!   reading holds; the issue asks for the ruling.
//!   The rule field quotes the cited sentences verbatim; ` ... ` marks the join
//!   between two of them.
module Conf;
// trace: `new BoxI2()` names no constructor and supplies no argument. The
// record declares none, and its one member carries a `:=` initializer, which
// §22.8 says runs at construction. The compiler constructs the record today —
// the `recordAllowsZeroArgNew` predicate admits a body record whose member
// carries an initializer — so the field reads back the initializer's value, 7.
// Whether the document admits that construction at all is the open question
// the issue names.

public record BoxI2
  public Value: int := 7;
end BoxI2;

public class Program
  public static method Main()
    var b := new BoxI2();
    Console.WriteLine(b.Value);
  end Main;
end Program;
