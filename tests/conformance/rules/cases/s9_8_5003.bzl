//! case: s9_8_5003
//! doc: spec
//! section: 9.8
//! title: serialized skip on a non-defaultable class-typed component is rejected
//! rule: A `serialized skip` component whose type is not defaultable (§17.11)
//!   is a compile error at the conformance declaration (the synthesized
//!   `Deserialize` would have no value to construct with).
//! cites: 9.8, 17.11
//! expect: reject
//! diagnostic: defaultable
//! notes: the class arm of the rule s9_8_0030 pins for a string component; the
//!   review's G2 programs carry no defaultability case.
module Conf;
public class Cached
  public constructor()
  end constructor;
end Cached;
public record Setting(Id: int, CacheRef: Cached serialized skip): ISerializable, IDeserializable;
