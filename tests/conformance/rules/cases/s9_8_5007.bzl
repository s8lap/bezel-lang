//! case: s9_8_5007
//! doc: spec
//! section: 9.8
//! title: a serialized clause on a class whose serialization is hand-written is rejected
//! rule: A `serialized` clause on a member of a type that declares no
//!   serialization conformance, or on a member of a type whose serialization is
//!   hand-written (synthesis suppressed — see below), is a compile error: the
//!   clause only has meaning as an input to synthesis, and silently ignoring
//!   it would be the kind of inert-looking-but-load-bearing annotation [§18]
//!   warns against.
//! cites: 9.8
//! expect: reject
//! diagnostic: inert
//! notes: the class site of the rule s9_8_0032 pins for a record.
module Conf;
import System;
import System.Serialization;
public class Bag: ISerializable
  public property Tag: int serialized "t";
  public constructor(tag: int) Tag := tag; end constructor;
  public method Serialize(s: ISerializer)
    s.BeginObject(1);
    s.WriteFieldName("Tag"); s.WriteInt(Tag);
    s.EndObject();
  end Serialize;
end Bag;
