//! case: s9_8_5002
//! doc: spec
//! section: 9.8
//! title: an empty serialized rename is not admitted on an enum constant
//! rule: The string must be a non-empty literal and must be unique among the
//!   serialized names of the type's components — for a choice, among the
//!   payload fields of the same case, two cases' payload fields never sharing
//!   a wire object — and, alike, unique among an enum's constants, and among a
//!   choice's cases; a member's serialized name is its rename where one is
//!   declared and its declared identifier otherwise, so a rename equal to
//!   another member's identifier collides too.
//! cites: 9.8, 10.1
//! expect: reject
//! diagnostic: non-empty
//! notes: the enum-constant site of the rule s9_8_0033 pins for a record.
module Conf;
public enum Level: ISerializable, IDeserializable
  Low serialized "", High;
end Level;
