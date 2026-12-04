//! case: s21_10_9909
//! doc: spec
//! section: 21.10
//! title: a method-local body-only record that declares no constructor admits no new T(args)
//! rule: The local type is an **ordinary nominal record or enum** — every §9
//!   (records) and §10 (enums) rule applies unchanged; the sole relaxation is
//!   *where the declaration may appear*.
//!   ... The rule is stated for the class kind: a record's construction surface is
//!   [§9.1](#sec-positional-records)/[§9.2](#sec-body-records)'s.
//!   ... For each positional record, the compiler generates:
//!   ... - A primary constructor whose parameters are the positional fields, in
//!   declaration order.
//!   ... The body may contain auto-properties, methods, expression-bodied
//!   properties, constructors, and operator overloads
//! cites: 9.1, 9.2, 21.10, 22.7
//! expect: reject
//! diagnostic: requires a declared constructor
//! issue: 10232
//! notes: Harvested from the #10232 review (rev-n06's
//!   rev_n06_10232_reject_local_body_only_args). §21.10 relaxes only WHERE a
//!   local type may appear: "the local type is an ordinary nominal record or
//!   enum — every §9 (records) and §10 (enums) rule applies unchanged". The
//!   accepting twin is s21_10_9910 (the same local record with a declared
//!   constructor).
//!   The rule field quotes the cited sentences verbatim;
//!   ` ... ` marks the join between two of them.
module Conf;
// trace: The local record is an ordinary nominal record, so §9.2 gives it the
// constructors its body declares — none — and §9.1 generates a primary only
// for a POSITIONAL record. `new InnerN(5)` therefore matches no constructor.

public class Program
  public static method Main()
    record InnerN
      public V: int;
    end InnerN;
    var i := new InnerN(5);
    Console.WriteLine(i.V);
  end Main;
end Program;
