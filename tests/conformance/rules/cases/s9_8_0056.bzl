//! case: s9_8_0056
//! doc: spec
//! section: 9.8
//! title: a class element is rejected in a borrowing collection component
//! rule: A class-typed element, a nested collection included, needs the owning family
//! cites: 9.8, 28.11
//! expect: reject
//! diagnostic: Tags
//! issue: 8510
module Conf;

public class Node: ISerializable, IDeserializable
  public V: int;

  public constructor(v: int)
    V := v;
  end constructor;
end Node;

public class Doc: ISerializable, IDeserializable
  public owned Tags: Array<Node>;

  public constructor(owned tags: Array<Node>)
    Tags := tags;
  end constructor;
end Doc;
