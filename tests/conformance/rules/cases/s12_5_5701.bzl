//! case: s12_5_5701
//! doc: spec
//! section: 12.5
//! title: a concrete subclass of TextReader that leaves the abstract Read unimplemented is rejected
//! rule: `abstract` on a member declares it without a body; every concrete subclass must override it.
//! cites: 12.5, stdlib 7.4
//! expect: reject
//! diagnostic: abstract member
//! notes: Harvested from the rev-mm-a review of #9336 (r45-m05-member-misc, ACCEPT-W-NOTES). Accepting
//!   twin is s12_5_5703.
module Conf;
import System;
import System.IO;
// trace: stdlib 7.4 declares TextReader.Read() and ReadLine() abstract; C is concrete (not abstract, not closed) and overrides only ReadLine, so the abstract Read has no override in a concrete subclass (12.5). Accepting twin is s12_5_5703.
public class C : TextReader
  public override method ReadLine(): string?
    return null;
  end ReadLine;
end C;
