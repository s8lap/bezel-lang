//! case: s12_5_5707
//! doc: spec
//! section: 12.5
//! title: a concrete subclass of a generic abstract TextReader subclass must override the open member
//! rule: `abstract` on a member declares it without a body; every concrete subclass must override it.
//! cites: 12.5, stdlib 7.4
//! expect: reject
//! diagnostic: abstract member
//! notes: Harvested from the rev-mm-a review of #9336 (r45-m05-member-misc, ACCEPT-W-NOTES). Accepting
//!   twin is s12_5_5708.
module Conf;
import System;
import System.IO;
// trace: G<T> overrides ReadLine and stays abstract; C : G<int> is concrete and does not override the inherited abstract Read (stdlib 7.4), so 12.5 is violated. Accepting twin is s12_5_5708.
public abstract class G<T> : TextReader
  public override method ReadLine(): string?
    return null;
  end ReadLine;
end G;
public class C : G<int>
end C;
