//! case: s5_1_9944
//! doc: spec
//! section: 5.1
//! title: a T value stored into a U field is rejected although T is bounded by a third parameter
//! rule: **a type parameter to an interface or class its constraints guarantee
//! cites: 5.1, 14.2
//! expect: reject
//! diagnostic: not implicitly convertible
//! issue: 8808
//! notes: Harvested by R44 h09 from the m46c review probe; verdict traced from the cited sentence.
module Conf;
// trace: `where T: V` guarantees T converts to V only. `this.u := t` stores the T-typed t into the U-typed field; U is neither T nor a bound of T, so no row of the conversion list applies.

public class H<T, U, V> where T: V
  private u: U;
  public constructor(u: U) this.u := u; end constructor;
  public method Set(t: T) this.u := t; end Set;
end H;
public class Program
  public static method Main()
    Console.WriteLine("ok");
  end Main;
end Program;
