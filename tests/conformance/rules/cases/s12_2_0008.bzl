//! case: s12_2_0008
//! doc: spec
//! section: 12.2
//! title: a class deriving from a type nested in it is blocked by its private field
//! rule: a `private` base member blocks exactly where §11.6 makes it visible at the derived
//!   declaration site, which is in a derived class nested in the base class and in a derived
//!   class that the base class is nested in, at any depth.
//! cites: 12.2, 11.6
//! expect: reject
//! diagnostic: _n
//! issue: 10921
module Conf;

public class Outer: Outer.Inner
  public class Inner
    private _n: int := 1;

    public method Use(): int => _n;
  end Inner;

  private _n: int := 2;

  public method Mine(): int => _n;
end Outer;
