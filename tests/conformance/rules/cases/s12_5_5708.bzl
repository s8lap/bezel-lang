//! case: s12_5_5708
//! doc: spec
//! section: 12.5
//! title: a concrete subclass of a generic abstract TextReader subclass that overrides the rest is
//!   admitted
//! rule: An abstract class need not override every abstract member of its base.
//! cites: 12.5, stdlib 7.4
//! expect: accept
//! notes: Harvested from the rev-mm-a review of #9336 (r45-m05-member-misc, ACCEPT-W-NOTES).
module Conf;
import System;
import System.IO;
// trace: G<T> is abstract and overrides ReadLine; the concrete C : G<int> overrides Read, so both abstract members of TextReader (stdlib 7.4) have overrides (12.5).
public abstract class G<T> : TextReader
  public override method ReadLine(): string?
    return null;
  end ReadLine;
end G;
public class C : G<int>
  public override method Read(): int
    return -1;
  end Read;
end C;
