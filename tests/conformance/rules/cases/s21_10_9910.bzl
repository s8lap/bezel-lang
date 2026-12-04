//! case: s21_10_9910
//! doc: spec
//! section: 21.10
//! title: a method-local body record that DECLARES a constructor is constructible with arguments
//! rule: The local type is an **ordinary nominal record or enum** — every §9
//!   (records) and §10 (enums) rule applies unchanged; the sole relaxation is
//!   *where the declaration may appear*.
//!   ... The rule is stated for the class kind: a record's construction surface is
//!   [§9.1](#sec-positional-records)/[§9.2](#sec-body-records)'s.
//!   ... The body may contain auto-properties, methods, expression-bodied
//!   properties, constructors, and operator overloads
//! cites: 9.1, 9.2, 21.10, 22.7
//! expect: run
//! stdout: 5
//! issue: 10232
//! notes: Harvested from the #10232 review (rev-n06's
//!   rev_n06_10232_twin_local_record_declared_ctor). The accepting twin of
//!   s21_10_9909.
//!   The rule field quotes the cited sentences verbatim;
//!   ` ... ` marks the join between two of them.
module Conf;
// trace: §21.10 makes a local type an ordinary nominal record, so §9.2 gives
// it the constructors its body declares — this one declares one, and
// `new Inner(5)` binds its declared parameter.

public class Program
  public static method Main()
    record Inner
      public V: int;
      public constructor(v: int)
        V := v;
      end constructor;
    end Inner;
    var i := new Inner(5);
    Console.WriteLine(i.V);
  end Main;
end Program;
