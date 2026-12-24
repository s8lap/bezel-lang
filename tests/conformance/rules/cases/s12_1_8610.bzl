//! case: s12_1_8610
//! doc: spec
//! section: 12.1
//! title: a base class's private virtual is no override target outside the base's nesting
//! rule: An override matches a base member it can see. … A base member that
//!   is invisible at the derived class's declaration site is no override
//!   target … a `private` virtual member can be overridden only where §11.6
//!   makes it visible, as in a derived class nested in the base class. … An
//!   `override` that matches no visible virtual member is a compile error
//! cites: 12.1, 11.6
//! expect: reject
//! diagnostic: matches no virtual member
//! notes: rvm-11327 review, probes/i10933_not_nested_private. The base is a
//!   top-level class, so its `private virtual F(s: string)` is not visible at
//!   the deriving class's declaration site and is no override target.
module M;
import System;
public class Program
  public static method Main(): int
    var b: B := new B();
    Console.WriteLine(b.Use().ToString());
    return 0;
  end Main;
end Program;
public class A
  private virtual method F(s: string): int => 1;
end A;
public class B: A
  private override method F(s: string): int => 2;
  public method Use(): int => 1;
end B;
