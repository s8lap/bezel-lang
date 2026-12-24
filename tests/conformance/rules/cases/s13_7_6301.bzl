//! case: s13_7_6301
//! doc: spec
//! section: 13.7
//! title: a public member of a protected nested class may not name an internal type
//! rule: Every type appearing in a member's signature must be at least as visible as the member. ... The rule applies at every visibility level — a `public` member's signature types must be `public` (or more permissive); an `internal` member's signature types must be `internal` (or more); a `protected` member's must be at least `protected`; a `private` member is unconstrained (since `private` is the most restrictive level).
//! cites: 13.7, 13.1, 11.6
//! expect: reject
//! diagnostic: is less visible than
//! notes: r49-m81-11383 probes/corpus-candidates/probe_11382_v_protected_nested_internal_type.bzl.
//!   `Inner` is a `protected` nested class of a `public` class, so its effective visibility is `protected` (spec §11.6: "A nested type's effective visibility is the more restrictive of its declared visibility and its enclosing class's visibility"), and the member's effective visibility is at most `protected`; the `internal` type `Hidden` in its signature is not at least as visible.

module Conf;
class Hidden
  public constructor() end constructor;
end Hidden;
public class Outer
  protected class Inner
    public method M(x: Hidden): int => 1;
  end Inner;
end Outer;
