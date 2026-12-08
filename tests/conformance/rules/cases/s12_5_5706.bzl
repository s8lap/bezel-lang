//! case: s12_5_5706
//! doc: spec
//! section: 12.5
//! title: overrides split between an abstract TextReader subclass and its concrete subclass are enough
//! rule: An abstract class need not override every abstract member of its base.
//! cites: 12.5, stdlib 7.4
//! expect: accept
//! notes: Harvested from the rev-mm-a review of #9336 (r45-m05-member-misc, ACCEPT-W-NOTES).
module Conf;
import System;
import System.IO;
// trace: A overrides Read and may leave ReadLine abstract because A is abstract; the concrete B overrides ReadLine, so every abstract member has an override by the first concrete class (12.5).
public abstract class A : TextReader
  public override method Read(): int
    return -1;
  end Read;
end A;
public class B : A
  public override method ReadLine(): string?
    return null;
  end ReadLine;
end B;
