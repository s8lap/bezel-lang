//! case: s26_5_9670
//! doc: spec
//! section: 26.5
//! title: an undeclared member called on a BinarySerializer is rejected
//! rule: If the receiver's type declares no instance member of that name, the compiler searches the current module and all imported modules
//! cites: 26.5, 8.1
//! expect: reject
//! diagnostic: frobnicate
//! issue: 9782
//! notes: Harvested from the #9782 review (r43-rev-c221-9782, probe a_unk). Neither BinarySerializer, Object
//!   nor any extension block over them declares a member named Frobnicate (stdlib 2.15, spec 8.1), so the
//!   26.5 search finds nothing and the call is an error. Guards the over-reach of #9782's admission of
//!   Equals and GetHashCode: it must not admit any other name.
module Conf;

import System.Serialization;

public class Program
  public static method Main()
    using var d := new BinarySerializer();
    d.Frobnicate();
  end Main;
end Program;
