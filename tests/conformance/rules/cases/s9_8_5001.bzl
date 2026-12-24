//! case: s9_8_5001
//! doc: spec
//! section: 9.8
//! title: serialized optional is not admitted on an enum constant
//! rule: Not admitted on enum constants (Appendix A grammar note): an enum
//!   value is a single member, not an omittable field.
//! cites: 9.8, 10.1
//! expect: reject
//! diagnostic: enum
//! notes: the `optional` half of the rule s9_8_0037 pins for `skip`; the
//!   review's G2 programs (rv-minimax-I/g2) carry no enum-constant case.
module Conf;
public enum Level: ISerializable, IDeserializable
  Low serialized optional, High;
end Level;
