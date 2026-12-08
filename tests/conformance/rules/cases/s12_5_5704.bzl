//! case: s12_5_5704
//! doc: spec
//! section: 12.5
//! title: an abstract subclass of TextReader need not override any abstract member
//! rule: An abstract class need not override every abstract member of its base.
//! cites: 12.5, stdlib 7.4
//! expect: accept
//! notes: Harvested from the rev-mm-a review of #9336 (r45-m05-member-misc, ACCEPT-W-NOTES).
module Conf;
import System;
import System.IO;
// trace: C is declared abstract, so it may leave both of TextReader's abstract members (stdlib 7.4) unimplemented (12.5).
public abstract class C : TextReader
end C;
