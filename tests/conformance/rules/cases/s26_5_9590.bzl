//! case: s26_5_9590
//! doc: spec
//! section: 26.5
//! title: a call to a name JsonDeserializer does not declare names no member
//! rule: the access names no member and is a compile error at the name, the diagnostic naming the receiver's
//!   static type
//! cites: 2.14, 2.15
//! expect: reject
//! diagnostic: no member
//! issue: 9572
//! notes: Harvested from the #9572 review (r43-rev-c211-9572, probe p_user_bezel). The surface of JsonDeserializer
//!   is the constructors and the IDeserializer members (stdlib 2.14, 2.15); it declares no member of this name, no
//!   extension supplies it, so by 26.5 the access names no member. The base accepted the call and dropped it
//!   silently. The accepting twin is l2_15_9590 (the declared members of the same receiver).
module Conf;

import System.Serialization;

public class Program
  public static method Main()
    using var d := new JsonDeserializer("1");
    d.__bezel_assert_exhausted();
  end Main;
end Program;
