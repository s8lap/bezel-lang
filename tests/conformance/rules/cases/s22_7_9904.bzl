//! case: s22_7_9904
//! doc: spec
//! section: 22.7
//! title: a record whose only constructor is a static constructor admits no new T(args)
//! rule: Declaring any instance constructor suppresses it, a primary-constructor
//!   parameter list included; a `static constructor` does not (it is never a
//!   chaining or `new` target).
//!   ... The rule is stated for the class kind: a record's construction surface is
//!   [§9.1](#sec-positional-records)/[§9.2](#sec-body-records)'s.
//!   ... The body may contain auto-properties, methods, expression-bodied
//!   properties, constructors, and operator overloads
//! cites: 9.2, 22.7
//! expect: reject
//! diagnostic: requires a declared constructor
//! issue: 10232
//! notes: Harvested from the #10232 review (rev-n06's
//!   rev_n06_10232_reject_record_only_static_ctor). A static constructor is
//!   not an instance constructor, so the record's construction surface is
//!   still empty. The accepting twin is s9_2_9005 (the same body record with a
//!   declared instance constructor). s9_2_9004 is the zero-argument form this
//!   one also rejects — a REJECT case, so it is not the twin.
//!   The rule field quotes the cited sentences verbatim;
//!   ` ... ` marks the join between two of them.
module Conf;
// trace: The record declares only a `static constructor`. §22.7 says a
// `static constructor` is never a chaining or `new` target, so it is not an
// instance constructor, and a record's construction surface is §9.1/§9.2's:
// the record declares no instance constructor and has no positional fields,
// so `new OnlyStaticCtor(5)` matches none.

public record OnlyStaticCtor
  public Value: int;
  public static constructor()
  end constructor;
end OnlyStaticCtor;

public class Program
  public static method Main()
    var s := new OnlyStaticCtor(5);
    Console.WriteLine(s.Value);
  end Main;
end Program;
