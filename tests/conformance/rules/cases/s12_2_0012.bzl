//! case: s12_2_0012
//! doc: spec
//! section: 12.2
//! title: a class nested two levels deep in its base is blocked by a private property
//! rule: a `private` base member blocks exactly where §11.6 makes it visible at the derived
//!   declaration site, which is in a derived class nested in the base class and in a derived
//!   class that the base class is nested in, at any depth.
//! cites: 12.2, 11.6
//! expect: reject
//! diagnostic: `Size`
//! issue: 10921
module Conf;

public class Outer
  private property Size: int => 1;

  public method Use(): int => Size;

  public class Mid
    public class Deep: Outer
      public property Size: int => 2;
    end Deep;
  end Mid;
end Outer;
