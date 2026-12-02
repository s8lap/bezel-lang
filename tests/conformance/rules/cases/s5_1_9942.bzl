//! case: s5_1_9942
//! doc: spec
//! section: 5.1
//! title: a T-typed value stored into a U-typed field of an unrelated type parameter is rejected
//! rule: **a type parameter to an interface or class its constraints guarantee
//! cites: 5.1, 14.2, 3.6
//! expect: reject
//! diagnostic: not implicitly convertible
//! issue: 8808
//! notes: Harvested by R44 h09 from the m46a review probe; verdict traced from the cited sentence.
module Conf;
// trace: H<T, U> declares no constraint, so T guarantees conformance to nothing: the type-parameter row of the conversion list gives T no conversion to U, and the list has no other row for T to U. `this.u := t` stores a T into a U slot. The constructor's `this.u := u` is the identity row and is legal.

public class H<T, U>
  private u: U;
  public constructor(u: U) this.u := u; end constructor;
  public method Set(t: T) this.u := t; end Set;
end H;
public class Program
  public static method Main()
    Console.WriteLine("ok");
  end Main;
end Program;
