//! case: s12_5_5713
//! doc: spec
//! section: 12.5
//! title: a concrete class in another module must override the member an imported abstract class left open
//! rule: `abstract` on a member declares it without a body; every concrete subclass must override it.
//! cites: 12.5, stdlib 7.4, 2.8
//! expect: reject
//! diagnostic: abstract member
//! notes: Harvested from the rev-mm-a review of #9336 (r45-m05-member-misc, ACCEPT-W-NOTES). Accepting
//!   twin is s12_5_5714.
module B;
import System;
import System.IO;
import A;
// trace: Base (module A) is abstract, overrides ReadLine and leaves TextReader's abstract Read (stdlib 7.4) open; Derived is concrete and overrides nothing, so 12.5 requires an override at Derived whatever module Base lives in. Accepting twin is s12_5_5714.
public class Derived : Base
end Derived;
