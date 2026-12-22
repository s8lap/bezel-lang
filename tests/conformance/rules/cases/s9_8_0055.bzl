//! case: s9_8_0055
//! doc: spec
//! section: 9.8
//! title: a nested collection is rejected in a borrowing collection component
//! rule: A class-typed element, a nested collection included, needs the owning family
//! cites: 9.8, 28.11
//! expect: reject
//! diagnostic: Tags
//! issue: 8510
module Conf;

public class Doc: ISerializable, IDeserializable
  public owned Tags: Array<Array<int>>;

  public constructor(owned tags: Array<Array<int>>)
    Tags := tags;
  end constructor;
end Doc;
