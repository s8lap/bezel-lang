//! case: s12_5_5702
//! doc: spec
//! section: 12.5
//! title: a concrete subclass of TextReader that leaves the abstract ReadLine unimplemented is rejected
//! rule: `abstract` on a member declares it without a body; every concrete subclass must override it.
//! cites: 12.5, stdlib 7.4
//! expect: reject
//! diagnostic: abstract member
//! notes: Harvested from the rev-mm-a review of #9336 (r45-m05-member-misc, ACCEPT-W-NOTES). Accepting
//!   twin is s12_5_5703.
module Conf;
import System;
import System.IO;
// trace: C is concrete and overrides only Read; the abstract ReadLine (stdlib 7.4) has no override (12.5).
public class C : TextReader
  public override method Read(): int
    return -1;
  end Read;
end C;
