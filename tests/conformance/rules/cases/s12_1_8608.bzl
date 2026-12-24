//! case: s12_1_8608
//! doc: spec
//! section: 12.1
//! title: a nested base's private virtual is an override target for the enclosing class
//! rule: An override matches a base member it can see. … A base member that
//!   is invisible at the derived class's declaration site is no override
//!   target … a `private` virtual member can be overridden only where §11.6
//!   makes it visible, as in a derived class nested in the base class. … The
//!   enclosing class similarly has full access to all members, `private`
//!   included, of every type nested in it, at any depth
//! cites: 12.1, 11.6
//! expect: run
//! output: 2
//! notes: rvm-11327 review, probes/v10933_private_first — the admitting twin
//!   of s12_1_8609. The nested base's `private virtual F(s: string)` is visible
//!   to the enclosing class, so the enclosing class's `private override method
//!   F(s: string)` matches that member and the call through the base reaches
//!   the override's body.
module M;
import System;
public class Program
  public static method Main(): int
    var o: Outer := new Outer();
    Console.WriteLine(o.Use().ToString());
    return 0;
  end Main;
end Program;
public class Outer: Outer.Inner
  public class Inner
    private virtual method F(s: string): int => 1;
    public virtual method F(x: int): int => 5;
    public method Use(): int => this.F("a");
  end Inner;
  private override method F(s: string): int => 2;
end Outer;
