//! case: s12_5_5714
//! doc: spec
//! section: 12.5
//! title: a concrete class in another module that overrides the left-open member of an imported base
//! rule: `abstract` on a member declares it without a body; every concrete subclass must override it.
//! cites: 12.5, stdlib 7.4, 2.8
//! expect: accept
//! notes: Harvested from the rev-mm-a review of #9336 (r45-m05-member-misc, ACCEPT-W-NOTES).
module B;
import System;
import System.IO;
import A;
// trace: Derived overrides Read, the one abstract member Base (module A) left open (stdlib 7.4), so it satisfies 12.5.
public class Derived : Base
  public override method Read(): int
    return -1;
  end Read;
end Derived;
