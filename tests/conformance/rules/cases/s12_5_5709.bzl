//! case: s12_5_5709
//! doc: spec
//! section: 12.5
//! title: a concrete subclass of TextWriter that leaves the abstract Write members unimplemented is
//!   rejected
//! rule: `abstract` on a member declares it without a body; every concrete subclass must override it.
//! cites: 12.5, stdlib 7.4
//! expect: reject
//! diagnostic: abstract member
//! notes: Harvested from the rev-mm-a review of #9336 (r45-m05-member-misc, ACCEPT-W-NOTES). Accepting
//!   twin is s12_5_5710.
module Conf;
import System;
import System.IO;
// trace: stdlib 7.4 declares TextWriter.Write(string), Write(char) and Flush() abstract; W is concrete and overrides only Flush, leaving both Write overloads without an override (12.5). Accepting twin is s12_5_5710.
public class W : TextWriter
  public override method Flush()
  end Flush;
end W;
