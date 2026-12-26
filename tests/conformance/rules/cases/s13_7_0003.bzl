//! case: s13_7_0003
//! doc: spec
//! section: 13.7
//! title: a protected member with an internal-typed parameter is rejected
//! rule: Every type appearing in a member's signature must be at least as visible as the
//!   member. ... A type is at least as visible as a member when all code that can see the
//!   member can see the type
//! cites: 13.7, 13.1, C.2
//! expect: reject
//! diagnostic: as visible
module Conf;

public class Handler
  internal class Payload
    public constructor()
    end constructor;
  end Payload;

  public constructor()
  end constructor;

  protected method Accept(p: Payload) end Accept;
end Handler;
