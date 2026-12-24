//! case: s12_1_8609
//! doc: spec
//! section: 12.1
//! title: a nested base's private virtual at another signature is no override target
//! rule: Visibility, return type, parameter types, and parameter modifiers
//!   must match the base member exactly, with one allowance: an override may
//!   declare a parameter as `T?` where the overridden member declares `T` …
//!   An override matches a base member it can see.
//! cites: 12.1, 11.6
//! expect: reject
//! diagnostic: parameter types
//! notes: rvm-11327 review, probes/i10933_nested_wrong_signature — the
//!   must-still-refuse twin of s12_1_8608. The nested base declares
//!   `F(s: string)` and `F(x: int)`; the enclosing class's `F(s: bool)`
//!   matches neither.
module M;
import System;
public class Program
  public static method Main(): int
    return 0;
  end Main;
end Program;
public class Outer: Outer.Inner
  public class Inner
    private virtual method F(s: string): int => 1;
    public virtual method F(x: int): int => 5;
    public method Use(): int => this.F("a");
  end Inner;
  private override method F(s: bool): int => 2;
end Outer;
