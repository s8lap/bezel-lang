//! case: s5_1_9946
//! doc: spec
//! section: 5.1
//! title: a generic base member read through swapped type-parameter names is the identity conversion
//! rule: **identity**: every type converts to itself;
//! cites: 5.1, 3.6
//! expect: accept
//! issue: 8808
//! notes: Harvested by R44 h09 from the m46e review probe; verdict traced from the cited sentence.
module Conf;
// trace: Derived<T, U>: Base<U, T> substitutes Base's T := U, so Base's field v and GetV() have type U in Derived. `Get2(): U => this.GetV()` is the identity conversion U at U.

public class Base<T, U>
  public v: T;
  public constructor(x: T) this.v := x; end constructor;
  public method GetV(): T => this.v;
end Base;
public class Derived<T, U>: Base<U, T>
  public constructor(x: U) base(x); end constructor;
  public method Get2(): U => this.GetV();
end Derived;
