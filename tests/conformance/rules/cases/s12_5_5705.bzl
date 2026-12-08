//! case: s12_5_5705
//! doc: spec
//! section: 12.5
//! title: a concrete class under an abstract TextReader subclass must override the member left abstract
//! rule: `abstract` on a member declares it without a body; every concrete subclass must override it.
//! cites: 12.5, stdlib 7.4
//! expect: reject
//! diagnostic: abstract member
//! notes: Harvested from the rev-mm-a review of #9336 (r45-m05-member-misc, ACCEPT-W-NOTES). Accepting
//!   twin is s12_5_5706.
module Conf;
import System;
import System.IO;
// trace: A overrides Read and stays abstract; B is concrete and overrides nothing, so ReadLine (still abstract, inherited from TextReader, stdlib 7.4) has no override in a concrete subclass (12.5). Accepting twin is s12_5_5706.
public abstract class A : TextReader
  public override method Read(): int
    return -1;
  end Read;
end A;
public class B : A
end B;
