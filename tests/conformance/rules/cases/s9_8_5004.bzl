//! case: s9_8_5004
//! doc: spec
//! section: 9.8
//! title: serialized optional on a non-defaultable class-typed component is rejected
//! rule: A `serialized optional` component whose type is not defaultable
//!   (§17.11) is a compile error at the conformance declaration (a missing
//!   field would have no value to supply), exactly as for `serialized skip`
//!   below; the same holds for a choice payload field marked `serialized
//!   optional`. The remedy is the nullable form.
//! cites: 9.8, 17.11
//! expect: reject
//! diagnostic: defaultable
//! notes: the class arm of the rule s9_8_0004 pins for an enum component.
module Conf;
public class Cached: ISerializable
  public constructor()
  end constructor;
end Cached;
public class Holder: ISerializable
  public property C: Cached serialized optional;
  public constructor(c: Cached) C := c; end constructor;
end Holder;
