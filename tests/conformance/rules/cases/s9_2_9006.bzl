//! case: s9_2_9006
//! doc: spec
//! section: 9.2
//! title: a generic body record that DECLARES a constructor is constructible with arguments
//! rule: The rule is stated for the class kind: a record's construction surface is
//!   [§9.1](#sec-positional-records)/[§9.2](#sec-body-records)'s.
//!   ... The body may contain auto-properties, methods, expression-bodied
//!   properties, constructors, and operator overloads
//! cites: 9.1, 9.2, 14.1, 22.7
//! expect: run
//! stdout: 42
//! issue: 10232
//! notes: Harvested from the #10232 review (rev-n06's
//!   rev_n06_10232_twin_generic_declared_ctor). The accepting twin of
//!   s9_2_9001: a type parameter does not change a record's kind, so a
//!   generic body record that declares a constructor has one.
//!   The rule field quotes the cited sentences verbatim;
//!   ` ... ` marks the join between two of them.
module Conf;
// trace: The generic body record DECLARES a constructor, so §9.2 gives it
// that constructor; §14.1 substitutes the type argument into the declared
// parameter list, so `new BoxGC<int>(42)` binds 42 to the `T` field
// substituted with int.

public record BoxGC<T>
  public Value: T;
  public constructor(v: T)
    Value := v;
  end constructor;
end BoxGC;

public class Program
  public static method Main()
    var b := new BoxGC<int>(42);
    Console.WriteLine(b.Value);
  end Main;
end Program;
