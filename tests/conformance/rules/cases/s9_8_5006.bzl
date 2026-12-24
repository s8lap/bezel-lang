//! case: s9_8_5006
//! doc: spec
//! section: 9.8
//! title: a serialized clause on a choice that declares no conformance is rejected
//! rule: A `serialized` clause on a member of a type that declares no
//!   serialization conformance, or on a member of a type whose serialization is
//!   hand-written (synthesis suppressed — see below), is a compile error: the
//!   clause only has meaning as an input to synthesis, and silently ignoring
//!   it would be the kind of inert-looking-but-load-bearing annotation [§18]
//!   warns against.
//! cites: 9.8, 35.7
//! expect: reject
//! diagnostic: inert
//! notes: the choice site of the rule s9_8_0031 pins for a record.
module Conf;
public choice Tag
  One(v: int serialized "q"), None;
end Tag;
