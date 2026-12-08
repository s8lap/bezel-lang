//! case: s12_5_5703
//! doc: spec
//! section: 12.5
//! title: a concrete subclass of TextReader that overrides both abstract members is admitted
//! rule: `abstract` on a member declares it without a body; every concrete subclass must override it.
//! cites: 12.5, stdlib 7.4
//! expect: accept
//! notes: Harvested from the rev-mm-a review of #9336 (r45-m05-member-misc, ACCEPT-W-NOTES).
module Conf;
import System;
import System.IO;
// trace: both abstract members of TextReader (stdlib 7.4), Read and ReadLine, are overridden, so the concrete subclass satisfies 12.5.
public class C : TextReader
  public override method Read(): int
    return -1;
  end Read;
  public override method ReadLine(): string?
    return null;
  end ReadLine;
end C;
