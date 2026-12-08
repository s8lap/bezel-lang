//! case: s12_5_5710
//! doc: spec
//! section: 12.5
//! title: a concrete subclass of TextWriter that overrides Write(string), Write(char) and Flush is
//!   admitted
//! rule: `abstract` on a member declares it without a body; every concrete subclass must override it.
//! cites: 12.5, stdlib 7.4
//! expect: accept
//! notes: Harvested from the rev-mm-a review of #9336 (r45-m05-member-misc, ACCEPT-W-NOTES).
module Conf;
import System;
import System.IO;
// trace: all three abstract members of TextWriter (stdlib 7.4) are overridden, so the concrete subclass satisfies 12.5.
public class W : TextWriter
  public override method Write(value: string)
  end Write;
  public override method Write(value: char)
  end Write;
  public override method Flush()
  end Flush;
end W;
